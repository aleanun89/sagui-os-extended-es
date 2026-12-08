// SPDX-License-Identifier: GPL-3.0-or-later
/* llm_modelo.c - las redes (D380, D616): carga, caché K/V en Q8_0 y paso hacia delante.
 *
 * Tres arquitecturas; la referencia de cada una es llama.cpp (src/models/lfm3.cpp y
 * lfm-base.cpp, gemma3.cpp, qwen35.cpp y delta-net-base.cpp, b12088 o posterior).
 *
 * LFM3 (Liquid AI):
 *   h = norma(x)                                  (RMS, «operator_norm»)
 *   si la capa es de convolución corta:
 *       b, c, x' = in_proj(h)                     (tres trozos de n_embd)
 *       y = c * conv1d_causal(b * x')             (núcleo de l_conv = 7 por canal)
 *       h = out_proj(y)
 *   si es de atención (GQA, 16 cabezas de 128, 4 de K/V):
 *       q, k, v = wq h, wk h, wv h;  q y k con norma RMS por cabeza;  RoPE NEOX
 *       (base 1e6 con los factores de rope_freqs en las capas completas, 1e4 en las de
 *       ventana de 256 posiciones);  o = atención(q, k, v);
 *       o *= sigmoide(wgate h) por cabeza;  h = wo o
 *   h = norma(h)  (post_attention_norm, si está)
 *   x = x + h
 *   h = ffn_down(silu(ffn_gate(norma(x))) * ffn_up(norma(x)));  h = norma(h) (post_ffw_norm)
 *   x = x + h
 * y al final logits = salida(norma(x)), con la salida atada al embedding si no hay otra.
 *
 * Gemma 3 (Google): el mismo esqueleto con todas las capas de atención (sin compuerta),
 *   cinco de cada seis con ventana (512 en el 270M; RoPE 1e4) y la sexta completa (RoPE
 *   1e6), normas anteriores y posteriores en los dos medios bloques, FFN con GELU (tanh,
 *   redondeada a f16 como la tabla de ggml) y el embedding multiplicado por raíz de n_embd.
 *
 * Qwen3.5 (Alibaba, D616): tres de cada cuatro capas son de atención lineal Gated DeltaNet
 * y la cuarta de atención completa:
 *   h = norma(x)
 *   DeltaNet:  qkv = attn_qkv h; z = attn_gate h; beta = sigmoide(ssm_beta h);
 *       g = softplus(ssm_alpha h + ssm_dt) * ssm_a;  qkv = silu(conv1d_causal(qkv))  (núcleo 4);
 *       q, k: norma L2 por cabeza;  por cabeza, la matriz de estado S (dv x dk):
 *           S = S * exp(g);  d = (v - S k) * beta;  S = S + d k^T;  o = S q / raíz(dv)
 *       o = norma_RMS(o) * silu(z) por cabeza;  h = ssm_out o
 *   atención: attn_q da q y una compuerta por dimensión; q y k con norma RMS por cabeza;
 *       RoPE NEOX parcial (64 de 256 dimensiones, base 1e7);  o = atención * sigmoide(compuerta);  h = wo o
 *   x = x + h;  x = x + ffn(norma_post_atención(x))      (SwiGLU; sin normas posteriores)
 *
 * Los tokens se pasan por lotes (LLM_LOTE): cada fila de pesos se lee una vez por lote
 * y se multiplica por todas las entradas, que es lo que más acelera la lectura del texto
 * en las CPU con poca caché. La atención, la convolución y DeltaNet van token a token
 * dentro del lote, en orden (son causales). */
#include "llm.h"

#define ERRO(...) do { llm_formatar(erro, max, __VA_ARGS__); return -1; } while (0)

static bool tipo_matriz(uint32_t t)
{
    return t == T_F32 || t == T_F16 || t == T_Q8_0 || t == T_Q4_0 || t == T_Q4_K || t == T_Q6_K;
}

static const gguf_tensor_t *tensor_camada(const gguf_t *g, int il, const char *nome)
{
    char n[96];
    llm_formatar(n, sizeof n, "blk.%d.%s.weight", il, nome);
    return gguf_tensor(g, n);
}

/* Lo mismo, con el nombre completo (ssm_a y ssm_dt.bias no acaban en «.weight»). */
static const gguf_tensor_t *tensor_camada_tal(const gguf_t *g, int il, const char *nome)
{
    char n[96];
    llm_formatar(n, sizeof n, "blk.%d.%s", il, nome);
    return gguf_tensor(g, n);
}

/* Comprueba un tensor: que exista (si hace falta), sus dimensiones y su tipo. */
static int conferir(const gguf_tensor_t *t, const char *nome, int il, uint64_t ne0, uint64_t ne1, bool matriz,
                    char *erro, size_t max)
{
    if (!t) ERRO("falta el tensor blk.%d.%s", il, nome);
    if (t->ne[2] != 1 || t->ne[3] != 1) ERRO("tensor blk.%d.%s: más de dos dimensiones", il, nome);
    if (t->ne[0] != ne0 || t->ne[1] != ne1)
        ERRO("tensor blk.%d.%s: %ux%u, se esperaba %ux%u", il, nome, (unsigned)t->ne[0], (unsigned)t->ne[1],
             (unsigned)ne0, (unsigned)ne1);
    if (matriz ? !tipo_matriz(t->tipo) : t->tipo != T_F32)
        ERRO("tensor blk.%d.%s: tipo %s no admitido", il, nome, gguf_nome_tipo(t->tipo));
    if ((ne0 % (t->tipo == T_Q4_K || t->tipo == T_Q6_K ? QK_K : QK8_0)) && t->tipo != T_F32 && t->tipo != T_F16)
        ERRO("tensor blk.%d.%s: filas que no son múltiplo del bloque", il, nome);
    return 0;
}

static bool chave(const gguf_t *g, const char *arq, const char *nome, uint32_t *v)
{
    char n[96];
    llm_formatar(n, sizeof n, "%s.%s", arq, nome);
    return gguf_u32(g, n, v);
}

static bool chave_f(const gguf_t *g, const char *arq, const char *nome, float *v)
{
    char n[96];
    llm_formatar(n, sizeof n, "%s.%s", arq, nome);
    return gguf_f32(g, n, v);
}

static const gguf_kv_t *chave_kv(const gguf_t *g, const char *arq, const char *nome)
{
    char n[96];
    llm_formatar(n, sizeof n, "%s.%s", arq, nome);
    return gguf_kv(g, n);
}

/* Un valor por capa: un vector o un número para todas. */
static bool por_camada(const gguf_t *g, const char *arq, const char *nome, int il, uint32_t *v)
{
    char n[96];
    llm_formatar(n, sizeof n, "%s.%s", arq, nome);
    const gguf_kv_t *kv = gguf_kv(g, n);
    if (!kv) return false;
    if (kv->tipo == GGUF_ARRAY) return gguf_arr_u32(g, n, (uint64_t)il, v);
    return gguf_u32(g, n, v);
}

/* Los tensores de un medio bloque de atención (las tres arquitecturas). */
static int abrir_atencao(llm_modelo_t *m, llm_camada_t *c, int il, char *erro, size_t max)
{
    const gguf_t *g = &m->g;
    const int E = m->n_embd, D = m->dim_cab, Q = m->n_cab * D, KV = c->n_kv * D;
    c->wq = tensor_camada(g, il, "attn_q"); c->wk = tensor_camada(g, il, "attn_k");
    c->wv = tensor_camada(g, il, "attn_v"); c->wo = tensor_camada(g, il, "attn_output");
    c->q_norma = tensor_camada(g, il, "attn_q_norm"); c->k_norma = tensor_camada(g, il, "attn_k_norm");
    if (!c->wq && tensor_camada(g, il, "attn_qkv")) ERRO("capa %d: Q/K/V juntos (attn_qkv) aún no admitidos", il);
    if (conferir(c->wq, "attn_q", il, E, m->porta_q ? 2ull * Q : (uint64_t)Q, true, erro, max)) return -1;
    if (conferir(c->wk, "attn_k", il, E, KV, true, erro, max)) return -1;
    if (conferir(c->wv, "attn_v", il, E, KV, true, erro, max)) return -1;
    if (conferir(c->wo, "attn_output", il, Q, E, true, erro, max)) return -1;
    if (m->arq == LLM_ARQ_LFM3) {
        c->wgate = tensor_camada(g, il, "attn_gate");
        if (conferir(c->wgate, "attn_gate", il, E, m->n_cab, true, erro, max)) return -1;
    }
    if (conferir(c->q_norma, "attn_q_norm", il, D, 1, false, erro, max)) return -1;
    if (conferir(c->k_norma, "attn_k_norm", il, D, 1, false, erro, max)) return -1;
    c->idx_cache = m->n_atencao++;
    if (c->janela) m->n_janelas++; else m->n_completas++;
    return 0;
}

/* Una capa de DeltaNet (Qwen3.5). */
static int abrir_delta(llm_modelo_t *m, llm_camada_t *c, int il, char *erro, size_t max)
{
    const gguf_t *g = &m->g;
    const int E = m->n_embd, VD = m->dn_hv * m->dn_dv;
    if (tensor_camada(g, il, "attn_qkv_gate") || tensor_camada(g, il, "ssm_beta_alpha"))
        ERRO("capa %d: proyecciones de DeltaNet juntas aún no admitidas", il);
    c->dn_qkv = tensor_camada(g, il, "attn_qkv");
    c->dn_z = tensor_camada(g, il, "attn_gate");
    c->dn_beta = tensor_camada(g, il, "ssm_beta");
    c->dn_alfa = tensor_camada(g, il, "ssm_alpha");
    c->dn_conv = tensor_camada(g, il, "ssm_conv1d");
    c->dn_a = tensor_camada_tal(g, il, "ssm_a");
    c->dn_dt = tensor_camada_tal(g, il, "ssm_dt.bias");
    c->dn_norma = tensor_camada(g, il, "ssm_norm");
    c->dn_saida = tensor_camada(g, il, "ssm_out");
    if (conferir(c->dn_qkv, "attn_qkv", il, E, m->dn_canais, true, erro, max)) return -1;
    if (conferir(c->dn_z, "attn_gate", il, E, VD, true, erro, max)) return -1;
    if (conferir(c->dn_beta, "ssm_beta", il, E, m->dn_hv, true, erro, max)) return -1;
    if (conferir(c->dn_alfa, "ssm_alpha", il, E, m->dn_hv, true, erro, max)) return -1;
    if (conferir(c->dn_conv, "ssm_conv1d", il, m->dn_lconv, m->dn_canais, false, erro, max)) return -1;
    if (conferir(c->dn_a, "ssm_a", il, m->dn_hv, 1, false, erro, max)) return -1;
    if (conferir(c->dn_dt, "ssm_dt.bias", il, m->dn_hv, 1, false, erro, max)) return -1;
    if (conferir(c->dn_norma, "ssm_norm", il, m->dn_dv, 1, false, erro, max)) return -1;
    if (conferir(c->dn_saida, "ssm_out", il, VD, E, true, erro, max)) return -1;
    c->idx_delta = m->n_delta++;
    return 0;
}

int llm_modelo_abrir(llm_modelo_t *m, const char *caminho, char *erro, size_t max)
{
    llm_memset(m, 0, sizeof *m);
    gguf_t *g = &m->g;
    if (gguf_abrir(g, caminho)) {
        llm_formatar(erro, max, "%s", g->erro);
        return -1;
    }
    llm_texto_t t;
    if (!gguf_texto(g, "general.architecture", &t) || t.n >= sizeof m->arquitetura) ERRO("el modelo no dice su arquitectura");
    llm_memcpy(m->arquitetura, t.s, t.n);
    if (gguf_texto(g, "general.name", &t)) {
        unsigned n = t.n < sizeof m->nome - 1 ? t.n : sizeof m->nome - 1;
        llm_memcpy(m->nome, t.s, n);
        for (unsigned i = 0; i < n; i++)   /* el nombre sale en el terminal: sin caracteres de control */
            if ((uint8_t)m->nome[i] < 0x20 || ((uint8_t)m->nome[i] >= 0x7F && (uint8_t)m->nome[i] < 0xA0)) m->nome[i] = '?';
    }
    gguf_u32(g, "general.file_type", &m->tipo_ficheiro);
    if (!llm_strcmp(m->arquitetura, "lfm3")) m->arq = LLM_ARQ_LFM3;
    else if (!llm_strcmp(m->arquitetura, "gemma3")) m->arq = LLM_ARQ_GEMMA3;
    else if (!llm_strcmp(m->arquitetura, "qwen35")) m->arq = LLM_ARQ_QWEN35;
    else ERRO("arquitectura «%s» no admitida (este motor ejecuta lfm3, gemma3 y qwen35)", m->arquitetura);
    const char *a = m->arquitetura;
    uint32_t u;
    if (!chave(g, a, "block_count", &u) || u < 1 || u > LLM_MAX_CAMADAS) ERRO("block_count no válido");
    m->n_camadas = (int)u;
    if (chave(g, a, "nextn_predict_layers", &u) && u) {   /* capas de predicción múltiple (MTP): no se usan */
        if (u >= (uint32_t)m->n_camadas) ERRO("nextn_predict_layers no válido");
        m->n_camadas -= (int)u;
    }
    if (!chave(g, a, "embedding_length", &u) || u < 32 || u > 16384) ERRO("embedding_length no válido");
    m->n_embd = (int)u;
    if (!chave(g, a, "feed_forward_length", &u) || u < 32 || u > 65536) ERRO("feed_forward_length no válido");
    m->n_ff = (int)u;
    if (!chave(g, a, "attention.head_count", &u) || u < 1 || u > 256) ERRO("attention.head_count no válido");
    m->n_cab = (int)u;
    if (!chave(g, a, "attention.key_length", &u)) u = (uint32_t)(m->n_embd / m->n_cab);
    if (u < 32 || u > 512 || u % 32) ERRO("key_length no válido (%u)", u);
    m->dim_cab = (int)u;
    uint32_t vl;
    if (chave(g, a, "attention.value_length", &vl) && vl != u) ERRO("value_length distinto de key_length");
    m->n_rot = m->dim_cab;
    if (chave(g, a, "rope.dimension_count", &vl)) {
        if (m->arq == LLM_ARQ_LFM3 && (int)vl != m->dim_cab) ERRO("RoPE parcial no admitido en lfm3");
        if (vl < 2 || vl % 2 || (int)vl > m->dim_cab) ERRO("rope.dimension_count no válido (%u)", vl);
        m->n_rot = (int)vl;
    }
    if (!chave(g, a, "context_length", &u)) u = 4096;
    if (u < 1 || u > (1u << 20)) ERRO("context_length no válido (%u)", u);
    m->ctx_treino = (int)u;
    if (!chave_f(g, a, "attention.layer_norm_rms_epsilon", &m->eps)) m->eps = 1e-5f;
    if (!(m->eps > 0 && m->eps < 1)) ERRO("layer_norm_rms_epsilon no válido");
    if (!chave_f(g, a, "rope.freq_base", &m->rope_base)) m->rope_base = 10000.0f;
    /* sin la clave, Gemma 3 usa 1e4 en las capas de ventana (llama-hparams.h); LFM3, la misma base */
    if (!chave_f(g, a, "rope.freq_base_swa", &m->rope_base_janela))
        m->rope_base_janela = m->arq == LLM_ARQ_GEMMA3 ? 10000.0f : m->rope_base;
    if (!(m->rope_base > 1) || !(m->rope_base_janela > 1)) ERRO("rope.freq_base no válido");
    if (!chave(g, a, "attention.sliding_window", &u)) u = 0;
    if (u > (1u << 20)) ERRO("sliding_window no válido (%u)", u);
    m->n_janela = (int)u;
    if (chave_f(g, a, "final_logit_softcapping", &m->softcap) && !(m->softcap >= 0 && m->softcap < 1e6f))
        ERRO("final_logit_softcapping no válido");
    if (m->arq == LLM_ARQ_LFM3) {
        if (!chave(g, a, "shortconv.l_cache", &u) || u < 2 || u > 16) ERRO("shortconv.l_cache no válido");
        m->l_conv = (int)u;
    }
    if (m->arq == LLM_ARQ_GEMMA3) {
        m->esc_emb = llm_sqrtf((float)m->n_embd);
        m->gelu = true;
    }
    if (m->arq == LLM_ARQ_QWEN35) {
        m->porta_q = true;
        uint32_t dc, di, ds, dr, gr;
        if (!chave(g, a, "ssm.conv_kernel", &dc) || dc < 2 || dc > 16) ERRO("ssm.conv_kernel no válido");
        if (!chave(g, a, "ssm.inner_size", &di) || !chave(g, a, "ssm.state_size", &ds) ||
            !chave(g, a, "ssm.time_step_rank", &dr) || !chave(g, a, "ssm.group_count", &gr))
            ERRO("faltan los hiperparámetros de DeltaNet (ssm.*)");
        if (ds < 32 || ds > 256 || ds % 32) ERRO("ssm.state_size no válido (%u)", ds);
        if (dr < 1 || dr > 128 || gr < 1 || gr > 128 || dr % gr) ERRO("cabezas de DeltaNet no válidas (%u, %u)", dr, gr);
        if (di != dr * ds) ERRO("ssm.inner_size (%u) no es cabezas x estado (%u x %u)", di, dr, ds);
        m->dn_lconv = (int)dc;
        m->dn_dk = (int)ds;
        m->dn_hk = (int)gr;
        m->dn_hv = (int)dr;
        m->dn_dv = (int)(di / dr);
        m->dn_canais = 2 * m->dn_hk * m->dn_dk + m->dn_hv * m->dn_dv;
    }

    m->emb = gguf_tensor(g, "token_embd.weight");
    if (!m->emb || m->emb->ne[0] != (uint64_t)m->n_embd || !tipo_matriz(m->emb->tipo)) ERRO("token_embd no válido");
    if (m->emb->ne[1] < 1 || m->emb->ne[1] > (1u << 21)) ERRO("vocabulario del embedding no válido");
    if (m->emb->ne[2] != 1 || m->emb->ne[3] != 1) ERRO("token_embd con más de dos dimensiones");
    m->n_vocab = (int)m->emb->ne[1];
    m->saida = gguf_tensor(g, "output.weight");
    if (!m->saida) m->saida = m->emb;
    if (m->saida->ne[0] != (uint64_t)m->n_embd || m->saida->ne[1] != (uint64_t)m->n_vocab || !tipo_matriz(m->saida->tipo))
        ERRO("output no válido");
    m->norma_saida = gguf_tensor(g, "output_norm.weight");
    if (!m->norma_saida || m->norma_saida->ne[0] != (uint64_t)m->n_embd || m->norma_saida->tipo != T_F32)
        ERRO("output_norm no válido");
    m->rope_freqs = gguf_tensor(g, "rope_freqs.weight");
    if (m->rope_freqs && (m->rope_freqs->ne[0] != (uint64_t)(m->n_rot / 2) || m->rope_freqs->tipo != T_F32))
        ERRO("rope_freqs no válido");

    /* Gemma 3: ventana en las capas il % P < P-1 (P = 6 si el GGUF no dice otra cosa, load_swa_pattern) */
    uint32_t padrao_gemma = 6;
    const gguf_kv_t *kvp = chave_kv(g, a, "attention.sliding_window_pattern");
    if (m->arq == LLM_ARQ_GEMMA3 && kvp && kvp->tipo != GGUF_ARRAY && !chave(g, a, "attention.sliding_window_pattern", &padrao_gemma))
        ERRO("sliding_window_pattern no válido");
    /* Qwen3.5: atención completa una capa de cada «full_attention_interval» (4); las demás, DeltaNet */
    uint32_t intervalo = 4;
    if (m->arq == LLM_ARQ_QWEN35) {
        chave(g, a, "full_attention_interval", &intervalo);
        if (intervalo < 1 || intervalo > 64) ERRO("full_attention_interval no válido");
    }

    const int E = m->n_embd, F = m->n_ff;
    bool algum_janela = false;
    for (int il = 0; il < m->n_camadas; il++) {
        llm_camada_t *c = &m->c[il];
        uint32_t nkv = 0, jan = 0;
        if (!por_camada(g, a, "attention.head_count_kv", il, &nkv)) ERRO("falta attention.head_count_kv");
        if (nkv > (uint32_t)m->n_cab) ERRO("capa %d: %u cabezas K/V (más que las %d de Q)", il, nkv, m->n_cab);
        if (m->arq == LLM_ARQ_LFM3) {
            por_camada(g, a, "attention.sliding_window_pattern", il, &jan);
            c->atencao = nkv > 0;
        } else if (m->arq == LLM_ARQ_GEMMA3) {
            if (kvp && kvp->tipo == GGUF_ARRAY) por_camada(g, a, "attention.sliding_window_pattern", il, &jan);
            else jan = padrao_gemma == 0 || (uint32_t)il % padrao_gemma < padrao_gemma - 1;
            if (m->n_janela < 1) jan = 0;   /* sin ventana: todas completas */
            c->atencao = 1;
        } else {
            uint32_t rec;
            if (por_camada(g, a, "attention.recurrent_layers", il, &rec)) c->delta = rec != 0;
            else c->delta = ((uint32_t)il + 1) % intervalo != 0;
            c->atencao = !c->delta;
        }
        c->n_kv = (int)nkv;
        c->janela = c->atencao && jan;
        if (c->janela) algum_janela = true;
        if (c->atencao && c->n_kv < 1) ERRO("capa %d: atención sin cabezas K/V", il);
        if (c->atencao && (m->n_cab % c->n_kv)) ERRO("capa %d: %d cabezas K/V no dividen %d", il, c->n_kv, m->n_cab);
        c->norma_op = tensor_camada(g, il, "attn_norm");
        if (conferir(c->norma_op, "attn_norm", il, E, 1, false, erro, max)) return -1;
        if (m->arq == LLM_ARQ_QWEN35) {
            /* la «post_attention_norm» de Qwen3.5 es la norma de antes de la FFN */
            c->norma_ffn = tensor_camada(g, il, "post_attention_norm");
            if (conferir(c->norma_ffn, "post_attention_norm", il, E, 1, false, erro, max)) return -1;
        } else {
            c->norma_ffn = tensor_camada(g, il, "ffn_norm");
            c->norma_op_pos = tensor_camada(g, il, "post_attention_norm");
            c->norma_ffn_pos = tensor_camada(g, il, "post_ffw_norm");
            if (conferir(c->norma_ffn, "ffn_norm", il, E, 1, false, erro, max)) return -1;
            if ((c->norma_op_pos == NULL) != (c->norma_ffn_pos == NULL)) ERRO("capa %d: falta una de las normas posteriores", il);
            if (m->arq == LLM_ARQ_GEMMA3 && !c->norma_op_pos) ERRO("capa %d: faltan las normas posteriores de Gemma 3", il);
            if (c->norma_op_pos && conferir(c->norma_op_pos, "post_attention_norm", il, E, 1, false, erro, max)) return -1;
            if (c->norma_ffn_pos && conferir(c->norma_ffn_pos, "post_ffw_norm", il, E, 1, false, erro, max)) return -1;
        }
        c->ffn_gate = tensor_camada(g, il, "ffn_gate");
        c->ffn_up = tensor_camada(g, il, "ffn_up");
        c->ffn_down = tensor_camada(g, il, "ffn_down");
        if (conferir(c->ffn_gate, "ffn_gate", il, E, F, true, erro, max)) return -1;
        if (conferir(c->ffn_up, "ffn_up", il, E, F, true, erro, max)) return -1;
        if (conferir(c->ffn_down, "ffn_down", il, F, E, true, erro, max)) return -1;
        if (c->atencao) {
            if (abrir_atencao(m, c, il, erro, max)) return -1;
        } else if (c->delta) {
            if (abrir_delta(m, c, il, erro, max)) return -1;
        } else {
            c->conv = tensor_camada(g, il, "shortconv.conv");
            c->conv_in = tensor_camada(g, il, "shortconv.in_proj");
            c->conv_out = tensor_camada(g, il, "shortconv.out_proj");
            if (conferir(c->conv, "shortconv.conv", il, (uint64_t)m->l_conv, E, false, erro, max)) return -1;
            if (conferir(c->conv_in, "shortconv.in_proj", il, E, 3ull * E, true, erro, max)) return -1;
            if (conferir(c->conv_out, "shortconv.out_proj", il, E, E, true, erro, max)) return -1;
            c->idx_conv = m->n_conv++;
        }
    }
    if (m->arq == LLM_ARQ_LFM3 && !algum_janela) ERRO("LFM3 necesita capas de ventana deslizante");
    if (m->n_janelas && m->n_janela < 1) ERRO("falta attention.sliding_window");
    if (m->arq == LLM_ARQ_QWEN35 && !m->n_atencao) ERRO("Qwen3.5 sin capas de atención completa");
    return 0;
}

int llm_modelo_carregar(llm_modelo_t *m, void (*progresso)(unsigned pct))
{
    return gguf_carregar(&m->g, progresso);
}

void llm_modelo_fechar(llm_modelo_t *m) { gguf_fechar(&m->g); }

/* ------------------------------------------------------------ memoria */

static size_t bytes_kv_posicao(const llm_modelo_t *m, int n_kv) { return (size_t)n_kv * m->dim_cab / QK8_0 * sizeof(bloco_q8_0); }

/* El estado fijo de una capa de DeltaNet: la convolución y la matriz de cada cabeza. */
static size_t bytes_delta_conv(const llm_modelo_t *m) { return (size_t)(m->dn_lconv - 1) * m->dn_canais * 4; }
static size_t bytes_delta_s(const llm_modelo_t *m) { return (size_t)m->dn_hv * m->dn_dv * m->dn_dk * 4; }

unsigned long long llm_memoria_pesos(const llm_modelo_t *m) { return m->g.dados_n + m->g.cab_n; }

unsigned long long llm_memoria_cache(const llm_modelo_t *m, int ctx)
{
    unsigned long long t = 0;
    for (int il = 0; il < m->n_camadas; il++) {
        const llm_camada_t *c = &m->c[il];
        if (c->delta) { t += bytes_delta_conv(m) + bytes_delta_s(m); continue; }
        if (!c->atencao) { t += (unsigned long long)(m->l_conv - 1) * m->n_embd * 4; continue; }
        int pos = c->janela ? m->n_janela + LLM_LOTE : ctx;
        if (pos > ctx) pos = ctx;
        t += 2ull * (unsigned long long)pos * bytes_kv_posicao(m, c->n_kv);
    }
    return t;
}

/* Lo que sale de attn_q por token: Q, o Q y la compuerta (Qwen3.5). */
static size_t q_saida(const llm_modelo_t *m) { return (size_t)m->n_cab * m->dim_cab * (m->porta_q ? 2 : 1); }

/* La entrada cuantizada de una multiplicación: la mayor entrada (E, F, Q = n_cab * dim_cab o la de ssm_out),
 * redondeada a bloques de 256 y en el peor formato (Q8_K: 292 bytes por 256, más que Q8_0), por cada token. */
static size_t xq_maior(const llm_modelo_t *m)
{
    size_t n = (size_t)m->n_embd;
    if ((size_t)m->n_ff > n) n = (size_t)m->n_ff;
    if ((size_t)m->n_cab * (size_t)m->dim_cab > n) n = (size_t)m->n_cab * (size_t)m->dim_cab;
    if ((size_t)m->dn_hv * (size_t)m->dn_dv > n) n = (size_t)m->dn_hv * (size_t)m->dn_dv;
    return (n + QK_K - 1) / QK_K * QK_K;
}
static size_t xq_bytes(const llm_modelo_t *m) { return (size_t)LLM_LOTE * xq_maior(m) / QK_K * sizeof(bloco_q8_K); }

/* Trabajo: los vectores del lote y los logits, la puntuación de la atención (hasta ctx). Las mismas
 * cuentas que llm_estado_criar. */
static unsigned long long trabalho(const llm_modelo_t *m, int ctx)
{
    const unsigned long long B = LLM_LOTE, E = (unsigned)m->n_embd, F = (unsigned)m->n_ff;
    const unsigned long long Q = (unsigned long long)m->n_cab * m->dim_cab, D = (unsigned)m->dim_cab;
    unsigned long long t = B * (3 * E + 2 * F + 3 * E + q_saida(m) + 4 * Q) * 4;
    if (m->n_delta)
        t += B * ((unsigned long long)m->dn_canais + 2ull * m->dn_hv * m->dn_dv + 2ull * m->dn_hv) * 4;
    t += (unsigned long long)m->n_vocab * 4 + (unsigned long long)m->n_cab * (ctx + 16) * 4;
    t += xq_bytes(m);
    t += D / QK8_0 * sizeof(bloco_q8_0) * (unsigned)m->n_cab;
    t += B * D * 4 * 2 + D * 4 * 2;
    return t;
}

unsigned long long llm_memoria_trabalho(const llm_modelo_t *m, int ctx) { return trabalho(m, ctx); }

/* ------------------------------------------------------------ estado */

int llm_estado_criar(llm_estado_t *e, llm_modelo_t *m, int ctx)
{
    llm_memset(e, 0, sizeof *e);
    e->m = m;
    e->lote_max = LLM_LOTE;
    llm_cache_t *kv = &e->kv;
    kv->ctx = ctx;
    kv->mem_n = (size_t)llm_memoria_cache(m, ctx);
    if (!kv->mem_n) kv->mem_n = 4096;
    kv->mem = llm_mapa(kv->mem_n);
    kv->k = llm_aloca_zero(sizeof(void *) * (size_t)(m->n_atencao + 1));
    kv->v = llm_aloca_zero(sizeof(void *) * (size_t)(m->n_atencao + 1));
    kv->posicoes = llm_aloca_zero(sizeof(int) * (size_t)(m->n_atencao + 1));
    if (!kv->mem || !kv->k || !kv->v || !kv->posicoes) { llm_estado_libera(e); return -1; }
    uint8_t *p = kv->mem;
    for (int il = 0; il < m->n_camadas; il++) {
        const llm_camada_t *c = &m->c[il];
        if (!c->atencao) continue;
        int pos = c->janela ? m->n_janela + LLM_LOTE : ctx;
        if (pos > ctx) pos = ctx;
        size_t n = (size_t)pos * bytes_kv_posicao(m, c->n_kv);
        kv->posicoes[c->idx_cache] = pos;
        kv->k[c->idx_cache] = (bloco_q8_0 *)p; p += n;
        kv->v[c->idx_cache] = (bloco_q8_0 *)p; p += n;
        if (c->n_kv > kv->n_kv_max) kv->n_kv_max = c->n_kv;
    }
    kv->conv_estado = (float *)p;
    p += (size_t)m->n_conv * (size_t)(m->l_conv > 0 ? m->l_conv - 1 : 0) * m->n_embd * 4;
    kv->dn_conv = (float *)p;
    p += (size_t)m->n_delta * bytes_delta_conv(m);
    kv->dn_s = (float *)p;

    const int B = LLM_LOTE, E = m->n_embd, F = m->n_ff, Q = m->n_cab * m->dim_cab, D = m->dim_cab;
    e->x = llm_aloca((size_t)B * E * 4);
    e->xb = llm_aloca((size_t)B * E * 4);
    e->xb2 = llm_aloca((size_t)B * E * 4);
    e->hb = llm_aloca((size_t)B * F * 4);
    e->hb2 = llm_aloca((size_t)B * F * 4);
    e->bcx = llm_aloca((size_t)B * 3 * E * 4);
    e->q = llm_aloca((size_t)B * q_saida(m) * 4);
    e->k = llm_aloca((size_t)B * Q * 4);
    e->v = llm_aloca((size_t)B * Q * 4);
    e->att = llm_aloca((size_t)B * Q * 4);
    e->gate = llm_aloca((size_t)B * Q * 4);   /* LFM3: una por cabeza; Qwen3.5: una por dimensión */
    e->logits = llm_aloca((size_t)m->n_vocab * 4);
    e->pont = llm_aloca((size_t)m->n_cab * (ctx + 16) * 4);
    e->xq = llm_aloca(xq_bytes(m));
    e->qq = llm_aloca((size_t)D / QK8_0 * sizeof(bloco_q8_0) * (size_t)m->n_cab);
    e->rope_cos = llm_aloca((size_t)B * D * 4);   /* [b][completa: n_rot/2 | ventana: n_rot/2] */
    e->rope_sin = llm_aloca((size_t)B * D * 4);
    e->inv_freq_comp = llm_aloca((size_t)D * 4);
    e->inv_freq_jan = llm_aloca((size_t)D * 4);
    bool dn_ok = true;
    if (m->n_delta) {
        const size_t VD = (size_t)m->dn_hv * m->dn_dv;
        e->dn_qkv = llm_aloca((size_t)B * m->dn_canais * 4);
        e->dn_z = llm_aloca((size_t)B * VD * 4);
        e->dn_o = llm_aloca((size_t)B * VD * 4);
        e->dn_beta = llm_aloca((size_t)B * m->dn_hv * 4);
        e->dn_alfa = llm_aloca((size_t)B * m->dn_hv * 4);
        dn_ok = e->dn_qkv && e->dn_z && e->dn_o && e->dn_beta && e->dn_alfa;
    }
    if (!e->x || !e->xb || !e->xb2 || !e->hb || !e->hb2 || !e->bcx || !e->q || !e->k || !e->v || !e->att || !e->gate ||
        !e->logits || !e->pont || !e->xq || !e->qq || !e->rope_cos || !e->rope_sin || !e->inv_freq_comp ||
        !e->inv_freq_jan || !dn_ok) {
        llm_estado_libera(e);
        return -1;
    }
    e->bytes = kv->mem_n + trabalho(m, ctx);
    llm_estado_reiniciar(e);
    return 0;
}

void llm_estado_libera(llm_estado_t *e)
{
    if (e->kv.mem) llm_mapa_libera(e->kv.mem, e->kv.mem_n);
    llm_libera(e->kv.k); llm_libera(e->kv.v); llm_libera(e->kv.posicoes);
    void *v[] = { e->x, e->xb, e->xb2, e->hb, e->hb2, e->bcx, e->q, e->k, e->v, e->att, e->gate, e->logits,
                  e->pont, e->xq, e->qq, e->rope_cos, e->rope_sin, e->inv_freq_comp, e->inv_freq_jan,
                  e->dn_qkv, e->dn_z, e->dn_o, e->dn_beta, e->dn_alfa };
    for (unsigned i = 0; i < sizeof v / sizeof v[0]; i++) llm_libera(v[i]);
    llm_memset(e, 0, sizeof *e);
}

void llm_estado_reiniciar(llm_estado_t *e)
{
    const llm_modelo_t *m = e->m;
    e->kv.pos = 0;
    if (m->n_conv) llm_memset(e->kv.conv_estado, 0, (size_t)m->n_conv * (m->l_conv - 1) * m->n_embd * 4);
    if (m->n_delta) llm_memset(e->kv.dn_conv, 0, (size_t)m->n_delta * (bytes_delta_conv(m) + bytes_delta_s(m)));
}

/* ------------------------------------------------------------ operaciones */

static void rmsnorm(float *o, const float *x, const float *w, int n, float eps)
{
    double ss = 0;
    for (int i = 0; i < n; i++) ss += (double)x[i] * x[i];
    float esc = 1.0f / llm_sqrtf((float)(ss / n) + eps);
    for (int i = 0; i < n; i++) o[i] = x[i] * esc * w[i];
}

static inline float silu(float x) { return x / (1.0f + llm_expf(-x)); }
static inline float sigmoide(float x) { return 1.0f / (1.0f + llm_expf(-x)); }

/* tanh por la exponencial, sin desbordar */
static float tanh_f(float u)
{
    if (u > 20.0f) return 1.0f;
    if (u < -20.0f) return -1.0f;
    return 1.0f - 2.0f / (llm_expf(2.0f * u) + 1.0f);
}

/* GELU de Gemma: la aproximación con tanh, por la tabla f16 -> f16 de ggml (GGML_GELU_FP16): la entrada
 * y la salida se redondean a f16, como en llama.cpp. La tabla (128 KB) se rellena la primera vez. */
static uint16_t gelu_tab[65536];
static bool gelu_pronta;

static float gelu_f32(float x)
{
    const float a = 0.044715f, k = 0.79788456080286535587989211986876f;
    return 0.5f * x * (1.0f + tanh_f(k * x * (1.0f + a * x * x)));
}

static void gelu_preparar(void)
{
    if (gelu_pronta) return;
    for (uint32_t i = 0; i < 65536; i++) gelu_tab[i] = llm_f32_f16(gelu_f32(llm_f16_f32((uint16_t)i)));
    gelu_pronta = true;
}

static inline float gelu(float x)
{
    if (x <= -10.0f) return 0.0f;
    if (x >= 10.0f) return x;
    return llm_f16_f32(gelu_tab[llm_f32_f16(x)]);
}

typedef struct {
    const uint8_t *w;
    size_t linha;          /* bytes por fila */
    uint32_t tipo;
    int n_in, n_out, B;
    const void *xq; size_t xq_passo;   /* entrada cuantizada de cada token */
    const float *xf;                    /* entrada en float (pesos F32/F16) */
    float *y;
} matmul_t;

static float dot_f32(const float *a, const float *b, int n)
{
    float s = 0;
    for (int i = 0; i < n; i++) s += a[i] * b[i];
    return s;
}

static void matmul_trozo(void *ctx, int ini, int fim)
{
    const matmul_t *t = ctx;
    llm_dot_t dot = t->tipo == T_Q4_K ? llm_dot_q4_K : t->tipo == T_Q6_K ? llm_dot_q6_K :
                    t->tipo == T_Q8_0 ? llm_dot_q8_0 : t->tipo == T_Q4_0 ? llm_dot_q4_0 : NULL;
    float linha_f[t->tipo == T_F16 ? t->n_in : 1];
    for (int r = ini; r < fim; r++) {
        const uint8_t *w = t->w + (size_t)r * t->linha;
        if (dot) {
            for (int b = 0; b < t->B; b++)
                t->y[(size_t)b * t->n_out + r] = dot(w, (const uint8_t *)t->xq + (size_t)b * t->xq_passo, t->n_in);
        } else {
            const float *wf = (const float *)w;
            if (t->tipo == T_F16) { llm_decuant_linha(T_F16, w, linha_f, t->n_in); wf = linha_f; }
            for (int b = 0; b < t->B; b++)
                t->y[(size_t)b * t->n_out + r] = dot_f32(wf, t->xf + (size_t)b * t->n_in, t->n_in);
        }
    }
}

/* y[B][n_out] = W x[B][n_in] */
static void matmul(llm_estado_t *e, const gguf_tensor_t *W, const float *x, float *y, int B)
{
    matmul_t t;
    t.w = W->dados; t.tipo = W->tipo; t.n_in = (int)W->ne[0]; t.n_out = (int)W->ne[1]; t.B = B;
    t.linha = gguf_tamanho_linha(W->tipo, W->ne[0]);
    t.xf = x; t.y = y; t.xq = e->xq; t.xq_passo = 0;
    /* La entrada cuantizada cabe en e->xq (revisión D380): llm_modelo_abrir ya comprobó las dimensiones. */
    if ((size_t)t.n_in > xq_maior(e->m) || B > LLM_LOTE) { llm_eprintf("llm: matmul fuera de los límites\n"); return; }
    if (W->tipo == T_Q4_K || W->tipo == T_Q6_K) {
        t.xq_passo = (size_t)t.n_in / QK_K * sizeof(bloco_q8_K);
        for (int b = 0; b < B; b++) llm_quant_q8_K(x + (size_t)b * t.n_in, (bloco_q8_K *)((uint8_t *)e->xq + b * t.xq_passo), t.n_in);
    } else if (W->tipo == T_Q8_0 || W->tipo == T_Q4_0) {
        t.xq_passo = (size_t)t.n_in / QK8_0 * sizeof(bloco_q8_0);
        for (int b = 0; b < B; b++) llm_quant_q8_0(x + (size_t)b * t.n_in, (bloco_q8_0 *)((uint8_t *)e->xq + b * t.xq_passo), t.n_in);
    }
    llm_hilos_repartir(matmul_trozo, &t, t.n_out);
}

/* Tablas de RoPE del lote: ángulo = pos * base^(-2i/n_rot) / factor_i, en float y por
 * multiplicaciones sucesivas, como ggml (así los ángulos grandes redondean igual). */
static void rope_tabelas(llm_estado_t *e, int pos0, int n)
{
    const llm_modelo_t *m = e->m;
    const int D = m->dim_cab, R = m->n_rot, H = R / 2;
    const float *ff = m->rope_freqs ? (const float *)m->rope_freqs->dados : NULL;
    const float esc_c = llm_powf(m->rope_base, -2.0f / R), esc_j = llm_powf(m->rope_base_janela, -2.0f / R);
    for (int b = 0; b < n; b++) {
        float tc = (float)(pos0 + b), tj = tc;
        float *cc = e->rope_cos + (size_t)b * D, *sc = e->rope_sin + (size_t)b * D;
        for (int i = 0; i < H; i++) {
            llm_sincosf(ff ? tc / ff[i] : tc, &sc[i], &cc[i]);
            llm_sincosf(tj, &sc[H + i], &cc[H + i]);
            tc *= esc_c; tj *= esc_j;
        }
    }
}

/* NEOX sobre las R primeras dimensiones (pares i, i + R/2); el resto queda igual. */
static void rope(float *v, const float *c, const float *s, int R)
{
    const int H = R / 2;
    for (int i = 0; i < H; i++) {
        float x0 = v[i], x1 = v[i + H];
        v[i] = x0 * c[i] - x1 * s[i];
        v[i + H] = x0 * s[i] + x1 * c[i];
    }
}

static void bloco_conv(llm_estado_t *e, const llm_camada_t *c, int n)
{
    const llm_modelo_t *m = e->m;
    const int E = m->n_embd, L = m->l_conv, Lm = L - 1;
    matmul(e, c->conv_in, e->xb, e->bcx, n);
    float *est = e->kv.conv_estado + (size_t)c->idx_conv * Lm * E;   /* [canal][Lm], el más viejo primero */
    const float *w = c->conv->dados;
    for (int b = 0; b < n; b++) {
        const float *B_ = e->bcx + (size_t)b * 3 * E, *C_ = B_ + E, *X_ = C_ + E;
        float *y = e->xb2 + (size_t)b * E;
        for (int ch = 0; ch < E; ch++) {
            float *s = est + (size_t)ch * Lm;
            const float *wc = w + (size_t)ch * L;
            float bx = B_[ch] * X_[ch], soma = 0;
            for (int k = 0; k < Lm; k++) soma += s[k] * wc[k];
            soma += bx * wc[Lm];
            for (int k = 0; k + 1 < Lm; k++) s[k] = s[k + 1];
            s[Lm - 1] = bx;
            y[ch] = C_[ch] * soma;
        }
    }
    matmul(e, c->conv_out, e->xb2, e->xb, n);
}

/* ------------------------------------------------------------ DeltaNet (Qwen3.5) */

typedef struct { llm_estado_t *e; const llm_camada_t *c; int b; } delta_t;

/* Norma L2 de una cabeza como build_gdn_l2_norm: rms_norm(x, eps/n) / raíz(n). */
static void norma_l2(float *x, int n, float eps)
{
    double ss = 0;
    for (int i = 0; i < n; i++) ss += (double)x[i] * x[i];
    float esc = 1.0f / llm_sqrtf((float)(ss / n) + eps / (float)n);
    float r = 1.0f / llm_sqrtf((float)n);
    for (int i = 0; i < n; i++) x[i] = x[i] * esc * r;
}

/* Las filas de S de una cabeza: se decaen, se corrigen con la regla delta y se multiplican por q.
 * Cuatro sumas parciales (Dk es múltiplo de 32: lo comprueba la carga): la x87 no espera a que
 * acabe cada suma para empezar la siguiente. El orden es fijo: lo mismo en todas las rutas. */
static void delta_linhas(float *S, const float *k, const float *q, const float *v, float *o,
                         float dec, float beta, float esc, int Dk, int Dv)
{
    for (int j = 0; j < Dv; j++) {
        float *Sj = S + (size_t)j * Dk;
        float s0 = 0, s1 = 0, s2 = 0, s3 = 0;
        for (int i = 0; i < Dk; i += 4) {
            Sj[i] *= dec; Sj[i + 1] *= dec; Sj[i + 2] *= dec; Sj[i + 3] *= dec;
            s0 += Sj[i] * k[i]; s1 += Sj[i + 1] * k[i + 1]; s2 += Sj[i + 2] * k[i + 2]; s3 += Sj[i + 3] * k[i + 3];
        }
        float d = (v[j] - ((s0 + s1) + (s2 + s3))) * beta;
        s0 = s1 = s2 = s3 = 0;
        for (int i = 0; i < Dk; i += 4) {
            Sj[i] += d * k[i]; Sj[i + 1] += d * k[i + 1]; Sj[i + 2] += d * k[i + 2]; Sj[i + 3] += d * k[i + 3];
            s0 += Sj[i] * q[i]; s1 += Sj[i + 1] * q[i + 1]; s2 += Sj[i + 2] * q[i + 2]; s3 += Sj[i + 3] * q[i + 3];
        }
        o[j] = ((s0 + s1) + (s2 + s3)) * esc;
    }
}

/* Para la estimación de --info: elementos del estado por segundo (un hilo), con cabezas de Dk x Dk. */
unsigned long long llm_medir_delta(int Dk, unsigned ms)
{
    static float S[256 * 256], vk[256], vq[256], vv[256], vo[256];
    if (Dk < 4 || Dk > 256) return 0;
    for (int i = 0; i < Dk; i++) { vk[i] = 0.01f * (float)(i % 7); vq[i] = 0.02f * (float)(i % 5); vv[i] = 0.5f; }
    unsigned t0 = llm_ms(), feitos = 0;
    while (llm_ms() - t0 < ms) { delta_linhas(S, vk, vq, vv, vo, 0.9f, 0.5f, 0.1f, Dk, Dk); feitos++; }
    unsigned d = llm_ms() - t0;
    return d ? (unsigned long long)feitos * Dk * Dk * 1000 / d : 0;
}

/* Para la estimación de --info: elementos por segundo (un hilo) del producto de un tipo de pesos. */
unsigned long long llm_medir_dot(uint32_t tipo, unsigned ms)
{
    enum { N = 8 * QK_K, FILAS = 8 };
    static uint8_t w[FILAS * N * 2];             /* de sobra para cualquier tipo */
    static bloco_q8_K xk[N / QK_K];
    static bloco_q8_0 x0[N / QK8_0];
    static float xf[N];
    llm_dot_t f = tipo == T_Q4_K ? llm_dot_q4_K : tipo == T_Q6_K ? llm_dot_q6_K : tipo == T_Q8_0 ? llm_dot_q8_0 :
                  tipo == T_Q4_0 ? llm_dot_q4_0 : NULL;
    if (!f) return 0;
    for (int i = 0; i < N; i++) xf[i] = (float)((i * 37) % 17) - 8.0f;
    for (unsigned i = 0; i < sizeof w; i++) w[i] = (uint8_t)(i * 151 + 7);
    size_t fila = gguf_tamanho_linha(tipo, N);
    const void *x = (tipo == T_Q4_K || tipo == T_Q6_K) ? (const void *)xk : (const void *)x0;
    if (tipo == T_Q4_K || tipo == T_Q6_K) llm_quant_q8_K(xf, xk, N);
    else llm_quant_q8_0(xf, x0, N);
    unsigned t0 = llm_ms(), feitos = 0;
    volatile float acum = 0;
    while (llm_ms() - t0 < ms) {
        for (int r = 0; r < FILAS; r++) acum += f(w + (size_t)r * fila, x, N);
        feitos += FILAS;
    }
    unsigned d = llm_ms() - t0;
    return d ? (unsigned long long)feitos * N * 1000 / d : 0;
}

/* Las cabezas [ini, fim) de V de un token: la regla delta con compuerta (ggml_gated_delta_net)
 * y la norma con compuerta de la salida. La fila j de S solo depende de sí misma: se decae,
 * se corrige y se multiplica por q de una vez (ggml lo hace en tres pasadas; da lo mismo). */
static void delta_cabecas(void *ctx, int ini, int fim)
{
    const delta_t *a = ctx;
    llm_estado_t *e = a->e;
    const llm_modelo_t *m = e->m;
    const llm_camada_t *c = a->c;
    const int Dk = m->dn_dk, Dv = m->dn_dv, Hk = m->dn_hk, Hv = m->dn_hv, C = m->dn_canais;
    const float *qkv = e->dn_qkv + (size_t)a->b * C;
    const float *ga = c->dn_a->dados, *dt = c->dn_dt->dados, *nw = c->dn_norma->dados;
    const float esc = 1.0f / llm_sqrtf((float)Dv);
    for (int h = ini; h < fim; h++) {
        const int hk = h % Hk;   /* como ggml: iq1 = iv1 % neq1 */
        const float *q = qkv + (size_t)hk * Dk, *k = qkv + (size_t)(Hk + hk) * Dk;
        const float *v = qkv + 2 * (size_t)Hk * Dk + (size_t)h * Dv;
        float beta = sigmoide(e->dn_beta[(size_t)a->b * Hv + h]);
        float al = e->dn_alfa[(size_t)a->b * Hv + h] + dt[h];
        float sp = al > 20.0f ? al : llm_logf(1.0f + llm_expf(al));   /* softplus */
        float dec = llm_expf(sp * ga[h]);
        float *S = e->kv.dn_s + ((size_t)c->idx_delta * Hv + h) * (size_t)Dv * Dk;   /* [j][i] = S[i][j] */
        float *o = e->dn_o + (size_t)a->b * Hv * Dv + (size_t)h * Dv;
        delta_linhas(S, k, q, v, o, dec, beta, esc, Dk, Dv);
        /* norma RMS de la cabeza por silu(z) */
        const float *z = e->dn_z + (size_t)a->b * Hv * Dv + (size_t)h * Dv;
        rmsnorm(o, o, nw, Dv, m->eps);
        for (int j = 0; j < Dv; j++) o[j] *= silu(z[j]);
    }
}

static void bloco_delta(llm_estado_t *e, const llm_camada_t *c, int n)
{
    const llm_modelo_t *m = e->m;
    const int C = m->dn_canais, L = m->dn_lconv, Lm = L - 1, Hk = m->dn_hk, Dk = m->dn_dk;
    matmul(e, c->dn_qkv, e->xb, e->dn_qkv, n);
    matmul(e, c->dn_z, e->xb, e->dn_z, n);
    matmul(e, c->dn_beta, e->xb, e->dn_beta, n);
    matmul(e, c->dn_alfa, e->xb, e->dn_alfa, n);
    float *est = e->kv.dn_conv + (size_t)c->idx_delta * Lm * C;   /* [canal][Lm], el más viejo primero */
    const float *w = c->dn_conv->dados;
    for (int b = 0; b < n; b++) {
        /* convolución causal por canal (ggml_ssm_conv) y silu */
        float *x = e->dn_qkv + (size_t)b * C;
        for (int ch = 0; ch < C; ch++) {
            float *s = est + (size_t)ch * Lm;
            const float *wc = w + (size_t)ch * L;
            float xi = x[ch], soma = 0;
            for (int k = 0; k < Lm; k++) soma += s[k] * wc[k];
            soma += xi * wc[Lm];
            for (int k = 0; k + 1 < Lm; k++) s[k] = s[k + 1];
            s[Lm - 1] = xi;
            x[ch] = silu(soma);
        }
        for (int h = 0; h < 2 * Hk; h++) norma_l2(x + (size_t)h * Dk, Dk, m->eps);   /* q y k */
        delta_t a = { e, c, b };
        llm_hilos_repartir(delta_cabecas, &a, m->dn_hv);
    }
    matmul(e, c->dn_saida, e->dn_o, e->xb, n);
}

/* ------------------------------------------------------------ atención */

typedef struct { llm_estado_t *e; const llm_camada_t *c; int b, pos; } atencao_t;

/* Las cabezas [ini, fim) de un token. */
static void atencao_cabecas(void *ctx, int ini, int fim)
{
    const atencao_t *a = ctx;
    llm_estado_t *e = a->e;
    const llm_modelo_t *m = e->m;
    const llm_camada_t *c = a->c;
    const int D = m->dim_cab, Q = m->n_cab * D, grupo = m->n_cab / c->n_kv, nb = D / QK8_0, nbkv = c->n_kv * nb;
    const int slots = e->kv.posicoes[c->idx_cache];
    const int ini_t = c->janela && a->pos - m->n_janela + 1 > 0 ? a->pos - m->n_janela + 1 : 0;
    const int nt = a->pos - ini_t + 1;
    const bloco_q8_0 *K = e->kv.k[c->idx_cache], *V = e->kv.v[c->idx_cache];
    const float esc = 1.0f / llm_sqrtf((float)D);
    for (int h = ini; h < fim; h++) {
        float *pont = e->pont + (size_t)h * (e->kv.ctx + 16);   /* una tira por cabeza: se reparten entre hilos */
        const int kh = h / grupo;
        bloco_q8_0 *qq = e->qq + (size_t)h * nb;
        llm_quant_q8_0(e->q + (size_t)a->b * Q + (size_t)h * D, qq, D);
        float maxp = -3.4e38f;
        for (int t = 0; t < nt; t++) {
            int slot = (ini_t + t) % slots;
            float p = llm_dot_q8_0(K + (size_t)slot * nbkv + (size_t)kh * nb, qq, D) * esc;
            pont[t] = p;
            if (p > maxp) maxp = p;
        }
        float soma = 0;
        for (int t = 0; t < nt; t++) { pont[t] = llm_expf(pont[t] - maxp); soma += pont[t]; }
        float *o = e->att + (size_t)a->b * Q + (size_t)h * D;
        llm_memset(o, 0, (size_t)D * 4);
        for (int t = 0; t < nt; t++) {
            int slot = (ini_t + t) % slots;
            const bloco_q8_0 *vb = V + (size_t)slot * nbkv + (size_t)kh * nb;
            float p = pont[t] / soma;
            for (int j = 0; j < nb; j++) {
                float d = llm_f16_f32(vb[j].d) * p;
                float *oj = o + j * QK8_0;
                for (int i = 0; i < QK8_0; i++) oj[i] += d * vb[j].qs[i];
            }
        }
        if (c->wgate) {                 /* LFM3: una compuerta por cabeza */
            float gt = sigmoide(e->gate[(size_t)a->b * m->n_cab + h]);
            for (int i = 0; i < D; i++) o[i] *= gt;
        } else if (m->porta_q) {        /* Qwen3.5: una por dimensión */
            const float *gt = e->gate + (size_t)a->b * Q + (size_t)h * D;
            for (int i = 0; i < D; i++) o[i] *= sigmoide(gt[i]);
        }
    }
}

static void bloco_atencao(llm_estado_t *e, const llm_camada_t *c, int pos0, int n)
{
    const llm_modelo_t *m = e->m;
    const int D = m->dim_cab, Q = m->n_cab * D, KV = c->n_kv * D, nb = D / QK8_0, R = m->n_rot;
    matmul(e, c->wq, e->xb, e->q, n);
    matmul(e, c->wk, e->xb, e->k, n);
    matmul(e, c->wv, e->xb, e->v, n);
    if (c->wgate) matmul(e, c->wgate, e->xb, e->gate, n);
    if (m->porta_q) {
        /* attn_q da, por cabeza, [q (D) | compuerta (D)]: primero se copian todas las compuertas y
         * luego se juntan las q (la de la cabeza h pasa de h*2D a h*D: hacia atrás, sin pisar nada que falte) */
        for (int b = 0; b < n; b++) {
            const float *qf = e->q + (size_t)b * 2 * Q;
            float *gt = e->gate + (size_t)b * Q;
            for (int h = 0; h < m->n_cab; h++) llm_memcpy(gt + (size_t)h * D, qf + (size_t)h * 2 * D + D, (size_t)D * 4);
        }
        for (int b = 0; b < n; b++) {
            const float *qf = e->q + (size_t)b * 2 * Q;
            float *qd = e->q + (size_t)b * Q;
            for (int h = 0; h < m->n_cab; h++)
                for (int i = 0; i < D; i++) qd[(size_t)h * D + i] = qf[(size_t)h * 2 * D + i];
        }
    }
    const float *qn = c->q_norma->dados, *kn = c->k_norma->dados;
    const int off = c->janela ? R / 2 : 0;
    const int slots = e->kv.posicoes[c->idx_cache];
    for (int b = 0; b < n; b++) {
        const float *cc = e->rope_cos + (size_t)b * D, *ss = e->rope_sin + (size_t)b * D;
        float tmp_c[256], tmp_s[256];
        for (int i = 0; i < R / 2; i++) { tmp_c[i] = cc[off + i]; tmp_s[i] = ss[off + i]; }
        for (int h = 0; h < m->n_cab; h++) {
            float *q = e->q + (size_t)b * Q + (size_t)h * D;
            rmsnorm(q, q, qn, D, m->eps);
            rope(q, tmp_c, tmp_s, R);
        }
        for (int h = 0; h < c->n_kv; h++) {
            float *k = e->k + (size_t)b * KV + (size_t)h * D;
            rmsnorm(k, k, kn, D, m->eps);
            rope(k, tmp_c, tmp_s, R);
        }
        int slot = (pos0 + b) % slots;
        llm_quant_q8_0(e->k + (size_t)b * KV, e->kv.k[c->idx_cache] + (size_t)slot * c->n_kv * nb, KV);
        llm_quant_q8_0(e->v + (size_t)b * KV, e->kv.v[c->idx_cache] + (size_t)slot * c->n_kv * nb, KV);
    }
    for (int b = 0; b < n; b++) {
        atencao_t a = { e, c, b, pos0 + b };
        llm_hilos_repartir(atencao_cabecas, &a, m->n_cab);
    }
    matmul(e, c->wo, e->att, e->xb, n);
}

static void somar_norma(llm_estado_t *e, const gguf_tensor_t *pos_norma, int n)
{
    const llm_modelo_t *m = e->m;
    const int E = m->n_embd;
    for (int b = 0; b < n; b++) {
        float *h = e->xb + (size_t)b * E, *x = e->x + (size_t)b * E;
        if (pos_norma) rmsnorm(h, h, pos_norma->dados, E, m->eps);
        for (int i = 0; i < E; i++) x[i] += h[i];
    }
}

/* toks o, si es NULL, emb: los vectores de entrada ya hechos ([n][n_embd], las imágenes, fase 2). */
static int avaliar_lote(llm_estado_t *e, const int *toks, const float *emb, int n, float *logits_todos)
{
    llm_modelo_t *m = e->m;
    const int E = m->n_embd, F = m->n_ff, pos0 = e->kv.pos;
    if (pos0 + n > e->kv.ctx) return -1;
    const size_t linha_emb = gguf_tamanho_linha(m->emb->tipo, (uint64_t)E);
    if (!toks) llm_memcpy(e->x, emb, (size_t)n * E * 4);   /* los vectores de imagen no se escalan (gemma3.cpp) */
    else for (int b = 0; b < n; b++) {
        int t = toks[b];
        if (t < 0 || t >= m->n_vocab) t = 0;
        float *x = e->x + (size_t)b * E;
        llm_decuant_linha(m->emb->tipo, (const uint8_t *)m->emb->dados + (size_t)t * linha_emb, x, E);
        if (m->esc_emb) for (int i = 0; i < E; i++) x[i] *= m->esc_emb;
    }
    if (m->gelu) gelu_preparar();
    rope_tabelas(e, pos0, n);
    for (int il = 0; il < m->n_camadas; il++) {
        const llm_camada_t *c = &m->c[il];
        for (int b = 0; b < n; b++)
            rmsnorm(e->xb + (size_t)b * E, e->x + (size_t)b * E, c->norma_op->dados, E, m->eps);
        if (c->atencao) bloco_atencao(e, c, pos0, n);
        else if (c->delta) bloco_delta(e, c, n);
        else bloco_conv(e, c, n);
        somar_norma(e, c->norma_op_pos, n);
        for (int b = 0; b < n; b++)
            rmsnorm(e->xb + (size_t)b * E, e->x + (size_t)b * E, c->norma_ffn->dados, E, m->eps);
        matmul(e, c->ffn_gate, e->xb, e->hb, n);
        matmul(e, c->ffn_up, e->xb, e->hb2, n);
        if (m->gelu) for (size_t i = 0; i < (size_t)n * F; i++) e->hb[i] = gelu(e->hb[i]) * e->hb2[i];
        else for (size_t i = 0; i < (size_t)n * F; i++) e->hb[i] = silu(e->hb[i]) * e->hb2[i];
        matmul(e, c->ffn_down, e->hb, e->xb, n);
        somar_norma(e, c->norma_ffn_pos, n);
    }
    e->kv.pos += n;
    /* Logits: del último token (o de todos, para comparar). */
    int b0 = logits_todos ? 0 : n - 1;
    for (int b = b0; b < n; b++) {
        rmsnorm(e->xb, e->x + (size_t)b * E, m->norma_saida->dados, E, m->eps);
        matmul(e, m->saida, e->xb, e->logits, 1);
        if (m->softcap > 0)
            for (int i = 0; i < m->n_vocab; i++) e->logits[i] = tanh_f(e->logits[i] / m->softcap) * m->softcap;
        if (logits_todos) llm_memcpy(logits_todos + (size_t)b * m->n_vocab, e->logits, (size_t)m->n_vocab * 4);
    }
    return 0;
}

int llm_avaliar(llm_estado_t *e, const int *toks, int n, float *logits_todos)
{
    const int V = e->m->n_vocab;
    while (n > 0) {
        int k = n > e->lote_max ? e->lote_max : n;
        if (avaliar_lote(e, toks, NULL, k, logits_todos)) return -1;
        toks += k; n -= k;
        if (logits_todos) logits_todos += (size_t)k * V;
    }
    return 0;
}

int llm_avaliar_emb(llm_estado_t *e, const float *emb, int n)
{
    const int E = e->m->n_embd;
    while (n > 0) {
        int k = n > e->lote_max ? e->lote_max : n;
        if (avaliar_lote(e, NULL, emb, k, NULL)) return -1;
        emb += (size_t)k * E; n -= k;
    }
    return 0;
}
