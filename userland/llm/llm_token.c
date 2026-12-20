// SPDX-License-Identifier: GPL-3.0-or-later
/* llm_token.c - tokenizadores (D380, D616): BPE byte a byte («gpt2» en GGUF) y SPM («llama», Gemma).
 *
 *  1. Los tokens especiales (<|im_start|>, <think>...) se separan primero: los de
 *     control solo si se pide (el texto de la plantilla), los «definidos por el usuario»
 *     siempre, como llama.cpp.
 *  2. BPE: el resto se corta en palabras con el pretokenizador de llama3 (el que usa «lfm2»):
 *       (?i:'s|'t|'re|'ve|'m|'ll|'d) | [^\r\n\p{L}\p{N}]?\p{L}+ | \p{N}{1,3}
 *       | ?[^\s\p{L}\p{N}]+[\r\n]* | \s*[\r\n]+ | \s+(?!\S) | \s+
 *     o con el de Qwen2/Qwen3.5 (D616): los números de uno en uno (\p{N}) y, en Qwen3.5, las
 *     marcas (\p{M}) cuentan como letras ([\p{L}\p{M}]+), como unicode.cpp de llama.cpp;
 *     escritos a mano sobre los puntos de código (sin motor de expresiones regulares).
 *  3. Cada palabra pasa a la forma de gpt2 (cada byte es un carácter visible: el espacio
 *     es «Ġ», el salto de línea «Ċ»...). Si la palabra entera es un token, ya está
 *     (ignore_merges, solo llama3); si no, se parte en caracteres y se aplican las
 *     fusiones del fichero de menor a mayor rango.
 *  2'. SPM (Gemma 3, D616): el espacio pasa a «▁» y se parte en caracteres UTF-8; se juntan
 *     las parejas vecinas que son un token, la de mayor puntuación primero (a igualdad, la de
 *     más a la izquierda), como llm_tokenizer_spm de llama.cpp; lo que no es token sale byte
 *     a byte (<0xXX>).
 *  2''. BPE de Gemma 4 («gemma4», D659; llama.cpp: LLAMA_VOCAB_PRE_TYPE_GEMMA4): el espacio pasa a «▁»,
 *     el texto se corta solo en tiradas de «\n» y lo demás (una línea entera es una «palabra»); una tirada
 *     de «\n» que es un token va tal cual; si no, se parte en caracteres UTF-8 (sin la forma de gpt2) y se
 *     aplican las fusiones por rango (el menor primero; a igualdad, el de más a la izquierda) con una cola,
 *     porque una línea puede ser larga; lo que no es token sale byte a byte (<0xXX>).
 * Las tablas de letras, números y marcas salen de tools/llm_unicode.py (llm_unicode.h). */
#include "llm.h"
#include "llm_unicode.h"

/* ------------------------------------------------------------ Unicode */

static bool em_rangos(const uint32_t (*r)[2], int n, uint32_t c)
{
    int a = 0, b = n - 1;
    while (a <= b) {
        int m = (a + b) / 2;
        if (c < r[m][0]) b = m - 1;
        else if (c > r[m][1]) a = m + 1;
        else return true;
    }
    return false;
}

enum { F_LETRA = 1, F_NUMERO = 2, F_ESPACO = 4, F_OUTRO = 8, F_MARCA = 16 };

static int bandeiras(uint32_t c)
{
    if (c == 0xFFFFFFFFu) return 0;
    if (c == ' ' || (c >= 9 && c <= 13) || c == 0x85 || c == 0xA0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) ||
        c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000)
        return F_ESPACO;
    if (c < 128) {
        if ((c | 32) >= 'a' && (c | 32) <= 'z') return F_LETRA;
        if (c >= '0' && c <= '9') return F_NUMERO;
        return F_OUTRO;
    }
    if (em_rangos(uni_letras, (int)(sizeof uni_letras / sizeof uni_letras[0]), c)) return F_LETRA;
    if (em_rangos(uni_numeros, (int)(sizeof uni_numeros / sizeof uni_numeros[0]), c)) return F_NUMERO;
    if (em_rangos(uni_marcas, (int)(sizeof uni_marcas / sizeof uni_marcas[0]), c)) return F_MARCA;
    return F_OUTRO;
}

/* Un punto de código de UTF-8 (los bytes no válidos valen por sí mismos). -> bytes leídos */
static int utf8_ler(const uint8_t *s, size_t n, uint32_t *c)
{
    uint8_t b = s[0];
    int len = b < 0x80 ? 1 : (b & 0xE0) == 0xC0 ? 2 : (b & 0xF0) == 0xE0 ? 3 : (b & 0xF8) == 0xF0 ? 4 : 1;
    if ((size_t)len > n) len = 1;
    if (len == 1) { *c = b; return 1; }
    uint32_t v = b & (0x7F >> len);
    for (int i = 1; i < len; i++) {
        if ((s[i] & 0xC0) != 0x80) { *c = b; return 1; }
        v = v << 6 | (s[i] & 0x3F);
    }
    *c = v;
    return len;
}

static int utf8_escrever(uint32_t c, char *o)
{
    if (c < 0x80) { o[0] = (char)c; return 1; }
    if (c < 0x800) { o[0] = (char)(0xC0 | c >> 6); o[1] = (char)(0x80 | (c & 0x3F)); return 2; }
    if (c < 0x10000) { o[0] = (char)(0xE0 | c >> 12); o[1] = (char)(0x80 | ((c >> 6) & 0x3F)); o[2] = (char)(0x80 | (c & 0x3F)); return 3; }
    o[0] = (char)(0xF0 | c >> 18); o[1] = (char)(0x80 | ((c >> 12) & 0x3F));
    o[2] = (char)(0x80 | ((c >> 6) & 0x3F)); o[3] = (char)(0x80 | (c & 0x3F));
    return 4;
}

/* gpt2: cada byte es un carácter. Los visibles (33-126, 161-172, 174-255) son ellos
 * mismos; los demás van, en orden, a 256, 257... */
static uint16_t byte_cp[256];
static int16_t cp_byte[512];
static void mapa_bytes(void)
{
    if (byte_cp['!']) return;
    int n = 0;
    for (int i = 0; i < 512; i++) cp_byte[i] = -1;
    for (int b = 0; b < 256; b++) {
        bool vis = (b >= 33 && b <= 126) || (b >= 161 && b <= 172) || (b >= 174 && b <= 255);
        byte_cp[b] = (uint16_t)(vis ? b : 256 + n++);
        cp_byte[byte_cp[b]] = (int16_t)b;
    }
}

/* ------------------------------------------------------------ tablas */

static uint32_t hash_bytes(const char *s, size_t n)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) { h ^= (uint8_t)s[i]; h *= 16777619u; }
    return h;
}

static int buscar_tok(const llm_tokens_t *t, const char *s, size_t n)
{
    uint32_t m = t->hash_tok_n - 1, i = hash_bytes(s, n) & m;
    for (;;) {
        uint32_t v = t->hash_tok[i];
        if (!v) return -1;
        const llm_texto_t *x = &t->tok[v - 1];
        if (x->n == n && llm_memcmp(x->s, s, n) == 0) return (int)v - 1;
        i = (i + 1) & m;
    }
}

int llm_token_id(const llm_tokens_t *t, const char *s) { return buscar_tok(t, s, llm_strlen(s)); }

static uint32_t hash_par(uint64_t k) { k ^= k >> 29; k *= 0xBF58476D1CE4E5B9ull; k ^= k >> 32; return (uint32_t)k; }

/* Fusión del par (a, b): rango y token resultante; false si no hay. */
static bool buscar_par(const llm_tokens_t *t, int a, int b, uint32_t *rango, int *res)
{
    uint64_t k = (uint64_t)(uint32_t)a << 32 | (uint32_t)b;
    uint32_t m = t->hash_par_n - 1, i = hash_par(k) & m;
    for (;;) {
        if (t->hash_par[i] == ~0ull) return false;
        if (t->hash_par[i] == k) { *rango = t->hash_par_val[2 * i]; *res = (int)t->hash_par_val[2 * i + 1]; return true; }
        i = (i + 1) & m;
    }
}

/* D659: Gemma 4 guarda cada fusión en un solo entero: a (18 bits) | b (18 bits) | rango (20 bits). El
 * token que sale se busca por su texto (es la unión de los dos, seguida en el texto de la palabra). */
#define G4_VAZIO (~0ull)
static uint64_t g4_chave(int a, int b) { return (uint64_t)(uint32_t)a << 38 | (uint64_t)(uint32_t)b << 20; }
static uint32_t hash_g4(uint64_t k) { return hash_par(k >> 20); }
static bool buscar_rango_g4(const llm_tokens_t *t, int a, int b, uint32_t *rango)
{
    if (a < 0 || b < 0) return false;
    uint64_t k = g4_chave(a, b);
    uint32_t m = t->hash_par_n - 1, i = hash_g4(k) & m;
    for (;;) {
        uint64_t v = t->hash_par[i];
        if (v == G4_VAZIO) return false;
        if ((v & ~0xFFFFFull) == k) { *rango = (uint32_t)(v & 0xFFFFF); return true; }
        i = (i + 1) & m;
    }
}

static uint32_t pot2_acima(uint64_t n) { uint32_t p = 1; while (p < n && p < (1u << 30)) p <<= 1; return p; }

unsigned long long llm_tokens_memoria(const gguf_t *g)
{
    const gguf_kv_t *kt = gguf_kv(g, "tokenizer.ggml.tokens"), *km = gguf_kv(g, "tokenizer.ggml.merges");
    llm_texto_t s;
    unsigned long long n = kt ? kt->arr_n : 0, nm = km ? km->arr_n : 0, t;
    t = n * (sizeof(llm_texto_t) + 1 + 4 + 2 * sizeof(int)) + 4ull * pot2_acima(n * 2);
    bool g4 = gguf_texto(g, "tokenizer.ggml.model", &s) && s.n == 6 && !llm_memcmp(s.s, "gemma4", 6);
    if (g4) t += 8ull * pot2_acima(nm + nm / 2);
    else if (nm) t += 16ull * pot2_acima(nm * 2 + 2);
    return t;
}

#define ERRO(...) do { llm_formatar(erro, max, __VA_ARGS__); llm_tokens_libera(t); return -1; } while (0)

static bool texto_eq(llm_texto_t x, const char *s)
{
    size_t n = llm_strlen(s);
    return x.n == n && llm_memcmp(x.s, s, n) == 0;
}

/* El valor de «<0xXX>» (-1 si el texto no es eso). */
static int byte_de_token(const llm_texto_t *x)
{
    if (x->n != 6 || llm_memcmp(x->s, "<0x", 3) || x->s[5] != '>') return -1;
    int v = 0;
    for (int i = 3; i < 5; i++) {
        char c = x->s[i];
        int d = c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (d < 0) return -1;
        v = v * 16 + d;
    }
    return v;
}

int llm_tokens_criar(llm_tokens_t *t, const gguf_t *g, char *erro, size_t max)
{
    llm_memset(t, 0, sizeof *t);
    mapa_bytes();
    const uint8_t *fim_cab = g->cab + g->cab_n;   /* los textos no pasan de aquí (revisión D380) */
    llm_texto_t s;
    if (!gguf_texto(g, "tokenizer.ggml.model", &s)) ERRO("el modelo no dice su tokenizador");
    t->pre = LLM_PRE_LLAMA3;
    if (texto_eq(s, "gpt2")) t->modo = LLM_TOK_BPE;
    else if (texto_eq(s, "llama")) t->modo = LLM_TOK_SPM;
    else if (texto_eq(s, "gemma4")) { t->modo = LLM_TOK_BPE; t->pre = LLM_PRE_GEMMA4; }   /* D659 */
    else ERRO("tokenizador no admitido (este motor usa el BPE de gpt2 y de gemma4 y el SPM de llama)");
    if (t->modo == LLM_TOK_BPE && t->pre != LLM_PRE_GEMMA4 && gguf_texto(g, "tokenizer.ggml.pre", &s)) {
        if (texto_eq(s, "qwen35")) t->pre = LLM_PRE_QWEN35;
        else if (texto_eq(s, "qwen2")) t->pre = LLM_PRE_QWEN2;
    }
    const gguf_kv_t *kt = gguf_kv(g, "tokenizer.ggml.tokens");
    if (!kt || kt->tipo != GGUF_ARRAY || kt->arr_tipo != GGUF_STRING || kt->arr_n < 256 || kt->arr_n > 1000000)
        ERRO("el modelo no trae el vocabulario");
    t->n = (int)kt->arr_n;
    t->tok = llm_aloca((size_t)t->n * sizeof(llm_texto_t));
    t->tipo = llm_aloca((size_t)t->n);
    t->hash_tok_n = 1;
    while (t->hash_tok_n < (uint32_t)t->n * 2) t->hash_tok_n <<= 1;
    t->hash_tok = llm_aloca_zero(t->hash_tok_n * 4);
    if (!t->tok || !t->tipo || !t->hash_tok) ERRO("no hay memoria para el vocabulario");
    if (t->modo == LLM_TOK_SPM) {
        t->pontos = llm_aloca((size_t)t->n * sizeof(float));
        if (!t->pontos) ERRO("no hay memoria para el vocabulario");
    }
    for (int b = 0; b < 256; b++) t->byte_tok[b] = -1;
    const uint8_t *p = kt->dados;
    int n_esp = 0;
    for (int i = 0; i < t->n; i++) {
        p = gguf_arr_texto(p, fim_cab, &t->tok[i]);
        if (!p) ERRO("vocabulario del modelo cortado o no válido (token %d)", i);
        if (t->tok[i].n > 1024) ERRO("vocabulario no válido: el token %d mide %u bytes", i, t->tok[i].n);
        uint32_t tp = 1;
        gguf_arr_u32(g, "tokenizer.ggml.token_type", (uint64_t)i, &tp);
        t->tipo[i] = (uint8_t)tp;
        uint32_t mk = t->hash_tok_n - 1, h = hash_bytes(t->tok[i].s, t->tok[i].n) & mk;
        while (t->hash_tok[h]) {
            const llm_texto_t *x = &t->tok[t->hash_tok[h] - 1];
            if (x->n == t->tok[i].n && llm_memcmp(x->s, t->tok[i].s, x->n) == 0) break;   /* repetido: vale el primero */
            h = (h + 1) & mk;
        }
        if (!t->hash_tok[h]) t->hash_tok[h] = (uint32_t)i + 1;
        if ((tp == 3 || tp == 4) && t->tok[i].n) n_esp++;
        if (t->modo == LLM_TOK_SPM) {
            float sc = 0;
            gguf_arr_f32(g, "tokenizer.ggml.scores", (uint64_t)i, &sc);
            t->pontos[i] = sc;
        }
        if (t->modo == LLM_TOK_SPM || t->pre == LLM_PRE_GEMMA4) {
            int b = tp == 6 ? byte_de_token(&t->tok[i]) : -1;
            if (b >= 0 && t->byte_tok[b] < 0) t->byte_tok[b] = i;
        }
    }
    /* Los especiales (control y definidos por el usuario; Gemma 3 tiene más de 6000), del más
     * largo al más corto y, para buscarlos rápido, por su primer byte. */
    t->especiais = llm_aloca((size_t)(n_esp + 1) * sizeof(int));
    t->esp_ord = llm_aloca((size_t)(n_esp + 1) * sizeof(int));
    if (!t->especiais || !t->esp_ord) ERRO("no hay memoria para los tokens especiales");
    for (int i = 0; i < t->n; i++)
        if ((t->tipo[i] == 3 || t->tipo[i] == 4) && t->tok[i].n) t->especiais[t->n_especiais++] = i;
    {
        /* por longitud (de 1024 a 1), estable: recuento por el grupo 1024 - largo */
        int *cont = llm_aloca_zero(1026 * sizeof(int));
        if (!cont) ERRO("no hay memoria para los tokens especiales");
        for (int k = 0; k < t->n_especiais; k++) cont[1024 - t->tok[t->especiais[k]].n]++;
        for (int gr = 0, acc = 0; gr <= 1024; gr++) { int c = cont[gr]; cont[gr] = acc; acc += c; }
        for (int k = 0; k < t->n_especiais; k++) {
            int id = t->especiais[k];
            t->esp_ord[cont[1024 - t->tok[id].n]++] = id;
        }
        llm_memcpy(t->especiais, t->esp_ord, (size_t)t->n_especiais * sizeof(int));
        /* y por primer byte, manteniendo el orden por longitud */
        int nb[257] = { 0 };
        for (int k = 0; k < t->n_especiais; k++) nb[(uint8_t)t->tok[t->especiais[k]].s[0] + 1]++;
        for (int b = 0; b < 256; b++) nb[b + 1] += nb[b];
        for (int b = 0; b <= 256; b++) t->esp_ini[b] = nb[b];
        for (int k = 0; k < t->n_especiais; k++) {
            int id = t->especiais[k];
            t->esp_ord[nb[(uint8_t)t->tok[id].s[0]]++] = id;
        }
        llm_libera(cont);
    }

    if (t->pre == LLM_PRE_GEMMA4) {
        const gguf_kv_t *km = gguf_kv(g, "tokenizer.ggml.merges");
        if (!km || km->tipo != GGUF_ARRAY || km->arr_tipo != GGUF_STRING) ERRO("el modelo no trae las fusiones de BPE");
        if (t->n > (1 << 18) || km->arr_n >= (1u << 20)) ERRO("vocabulario de gemma4 demasiado grande");
        t->n_merges = (int)km->arr_n;
        t->hash_par_n = pot2_acima((uint64_t)t->n_merges + (uint64_t)t->n_merges / 2 + 2);
        t->hash_par = llm_aloca((size_t)t->hash_par_n * 8);
        if (!t->hash_par) ERRO("no hay memoria para las fusiones de BPE");
        llm_memset(t->hash_par, 0xFF, (size_t)t->hash_par_n * 8);
        p = km->dados;
        char junto[1024];
        for (int i = 0; i < t->n_merges; i++) {
            llm_texto_t mg;
            p = gguf_arr_texto(p, fim_cab, &mg);
            if (!p) ERRO("fusiones de BPE cortadas o no válidas (%d)", i);
            if (mg.n > 1024) continue;
            /* «a b»: la primera « » que deja a ambos lados un token (los textos llevan «▁», no espacios) */
            uint32_t esp = 1;   /* como load_bpe_ranks: find(' ', 1) */
            while (esp < mg.n && mg.s[esp] != ' ') esp++;
            if (esp >= mg.n - 1) continue;
            int a = buscar_tok(t, mg.s, esp), b = buscar_tok(t, mg.s + esp + 1, mg.n - esp - 1);
            llm_memcpy(junto, mg.s, esp);
            llm_memcpy(junto + esp, mg.s + esp + 1, mg.n - esp - 1);
            if (a < 0 || b < 0 || buscar_tok(t, junto, mg.n - 1) < 0) continue;
            uint64_t k = g4_chave(a, b);
            uint32_t mk = t->hash_par_n - 1, h = hash_g4(k) & mk;
            while (t->hash_par[h] != G4_VAZIO && (t->hash_par[h] & ~0xFFFFFull) != k) h = (h + 1) & mk;
            if (t->hash_par[h] != G4_VAZIO) continue;   /* repetida: vale la de menor rango */
            t->hash_par[h] = k | (uint32_t)i;
        }
    } else if (t->modo == LLM_TOK_BPE) {
        const gguf_kv_t *km = gguf_kv(g, "tokenizer.ggml.merges");
        if (!km || km->tipo != GGUF_ARRAY || km->arr_tipo != GGUF_STRING) ERRO("el modelo no trae las fusiones de BPE");
        t->n_merges = (int)km->arr_n;
        t->hash_par_n = 1;
        while (t->hash_par_n < (uint32_t)t->n_merges * 2 + 2) t->hash_par_n <<= 1;
        t->hash_par = llm_aloca((size_t)t->hash_par_n * 8);
        t->hash_par_val = llm_aloca((size_t)t->hash_par_n * 8);
        if (!t->hash_par || !t->hash_par_val) ERRO("no hay memoria para las fusiones de BPE");
        llm_memset(t->hash_par, 0xFF, (size_t)t->hash_par_n * 8);
        p = km->dados;
        char junto[512];
        for (int i = 0; i < t->n_merges; i++) {
            llm_texto_t mg;
            p = gguf_arr_texto(p, fim_cab, &mg);
            if (!p) ERRO("fusiones de BPE cortadas o no válidas (%d)", i);
            if (mg.n > 1024) continue;
            uint32_t esp = 0;
            while (esp < mg.n && mg.s[esp] != ' ') esp++;
            if (esp == 0 || esp >= mg.n - 1 || mg.n - 1 > sizeof junto) continue;
            int a = buscar_tok(t, mg.s, esp), b = buscar_tok(t, mg.s + esp + 1, mg.n - esp - 1);
            llm_memcpy(junto, mg.s, esp);
            llm_memcpy(junto + esp, mg.s + esp + 1, mg.n - esp - 1);
            int r = buscar_tok(t, junto, mg.n - 1);
            if (a < 0 || b < 0 || r < 0) continue;
            uint64_t k = (uint64_t)(uint32_t)a << 32 | (uint32_t)b;
            uint32_t mk = t->hash_par_n - 1, h = hash_par(k) & mk;
            while (t->hash_par[h] != ~0ull && t->hash_par[h] != k) h = (h + 1) & mk;
            if (t->hash_par[h] == k) continue;   /* repetida: vale la de menor rango */
            t->hash_par[h] = k;
            t->hash_par_val[2 * h] = (uint32_t)i;
            t->hash_par_val[2 * h + 1] = (uint32_t)r;
        }
    }

    uint32_t u;
    t->bos = gguf_u32(g, "tokenizer.ggml.bos_token_id", &u) ? (int)u : -1;
    t->eos = gguf_u32(g, "tokenizer.ggml.eos_token_id", &u) ? (int)u : -1;
    t->pad = gguf_u32(g, "tokenizer.ggml.padding_token_id", &u) ? (int)u : -1;
    t->add_bos = gguf_u32(g, "tokenizer.ggml.add_bos_token", &u) ? u != 0 : false;
    if (t->pre == LLM_PRE_GEMMA4) t->add_bos = true;   /* llama.cpp lo fuerza en Gemma 4 */
    /* SPM: espacio delante del texto si el modelo lo pide (Gemma 3 no; de serie, sí) */
    t->espaco_prefixo = t->modo == LLM_TOK_SPM && (gguf_u32(g, "tokenizer.ggml.add_space_prefix", &u) ? u != 0 : true);
    t->ignorar_merges = t->pre == LLM_PRE_LLAMA3 && t->modo == LLM_TOK_BPE;   /* llama3/lfm2; Qwen no */
    t->im_start = llm_token_id(t, "<|im_start|>");
    t->im_end = llm_token_id(t, "<|im_end|>");
    t->think = llm_token_id(t, "<think>");
    t->think_fim = llm_token_id(t, "</think>");
    if (t->pre == LLM_PRE_GEMMA4) {   /* D659: el «pensamiento» de Gemma 4 va entre <|channel> y <channel|> */
        t->think = llm_token_id(t, "<|channel>");
        t->think_fim = llm_token_id(t, "<channel|>");
        t->im_end = llm_token_id(t, "<turn|>");
    }
    /* ids del GGUF fuera del vocabulario: como si no estuvieran (revisión D380) */
    if (t->bos >= t->n) t->bos = -1;
    if (t->eos >= t->n) t->eos = -1;
    if (t->pad >= t->n) t->pad = -1;
    return 0;
}

void llm_tokens_libera(llm_tokens_t *t)
{
    llm_libera(t->tok); llm_libera(t->tipo); llm_libera(t->hash_tok);
    llm_libera(t->hash_par); llm_libera(t->hash_par_val);
    llm_libera(t->especiais); llm_libera(t->esp_ord); llm_libera(t->pontos);
    llm_memset(t, 0, sizeof *t);
}

/* ------------------------------------------------------------ BPE de una palabra */

static int bpe_palavra(const llm_tokens_t *t, const uint32_t *cp, int n, int *saida, int max)
{
    /* la palabra en la forma de gpt2 */
    char buf[1024];
    int lb = 0;
    char u8[4];
    for (int i = 0; i < n; i++) {
        int k = utf8_escrever(cp[i], u8);
        for (int j = 0; j < k; j++) {
            if (lb + 2 > (int)sizeof buf) break;
            lb += utf8_escrever(byte_cp[(uint8_t)u8[j]], buf + lb);
        }
    }
    int id;
    if (t->ignorar_merges && (id = buscar_tok(t, buf, (size_t)lb)) >= 0) {
        if (max <= 0) return 0;
        saida[0] = id;
        return 1;
    }
    int sim[512], ns = 0;
    for (int i = 0; i < lb && ns < 512;) {
        uint32_t c;
        int k = utf8_ler((const uint8_t *)buf + i, (size_t)(lb - i), &c);
        int v = buscar_tok(t, buf + i, (size_t)k);
        if (v >= 0) sim[ns++] = v;
        i += k;
    }
    for (;;) {
        uint32_t melhor = 0xFFFFFFFFu; int pos = -1, res = -1;
        for (int i = 0; i + 1 < ns; i++) {
            uint32_t r; int x;
            if (buscar_par(t, sim[i], sim[i + 1], &r, &x) && r < melhor) { melhor = r; pos = i; res = x; }
        }
        if (pos < 0) break;
        sim[pos] = res;
        for (int i = pos + 1; i + 1 < ns; i++) sim[i] = sim[i + 1];
        ns--;
    }
    if (ns > max) ns = max < 0 ? 0 : max;   /* nunca más de lo que cabe (revisión D380) */
    for (int i = 0; i < ns; i++) saida[i] = sim[i];
    return ns;
}

/* El pretokenizador de llama3 (nmax = 3, sin marcas) o el de Qwen2/Qwen3.5 (nmax = 1; con marcas
 * en Qwen3.5) sobre un trozo sin especiales. */
static int pretokenizar(const llm_tokens_t *t, const uint32_t *cp, int n, int *saida, int max)
{
    const int nmax = t->pre == LLM_PRE_LLAMA3 ? 3 : 1;
    const int LET = F_LETRA | (t->pre == LLM_PRE_QWEN35 ? F_MARCA : 0);   /* lo que cuenta como letra */
    int total = 0;
/* ojo: evalúan p dos veces (nada de ++ dentro) */
#define CPT(p) ((p) < n ? cp[p] : 0xFFFFFFFFu)
#define FLG(p) ((p) < n ? bandeiras(cp[p]) : 0)
#define PALAVRA(fim) do { int _f = (fim); if (_f > ini) total += bpe_palavra(t, cp + ini, _f - ini, saida + total, max - total < 0 ? 0 : max - total); ini = _f; } while (0)
    int pos = 0, ini = 0;
    while (pos < n) {
        if (total >= max) break;
        uint32_t c = cp[pos];
        int f = bandeiras(c);
        if (c == '\'' && pos + 1 < n) {
            uint32_t c1 = CPT(pos + 1) | 32;
            if (c1 == 's' || c1 == 't' || c1 == 'm' || c1 == 'd') { pos += 2; PALAVRA(pos); continue; }
            if (pos + 2 < n) {
                uint32_t c2 = CPT(pos + 2) | 32;
                if ((c1 == 'r' && c2 == 'e') || (c1 == 'v' && c2 == 'e') || (c1 == 'l' && c2 == 'l')) {
                    pos += 3; PALAVRA(pos); continue;
                }
            }
        }
        if (!(c == '\r' || c == '\n' || (f & F_NUMERO))) {
            if ((f & LET) || (FLG(pos + 1) & LET)) {
                pos++;
                while (FLG(pos) & LET) pos++;
                PALAVRA(pos);
                continue;
            }
        }
        if (f & F_NUMERO) {
            int i0 = pos;
            while (FLG(pos) & F_NUMERO) {
                if (++pos - i0 >= nmax) { PALAVRA(pos); i0 = pos; }
            }
            PALAVRA(pos);
            continue;
        }
        int f2 = c == ' ' ? FLG(pos + 1) : f;
        if (!(f2 & (F_ESPACO | LET | F_NUMERO)) && f) {
            pos += c == ' ';
            while (!(f2 & (F_ESPACO | LET | F_NUMERO)) && f2) { ++pos; f2 = FLG(pos); }
            uint32_t c2 = CPT(pos);
            while (c2 == '\r' || c2 == '\n') { ++pos; c2 = CPT(pos); }
            PALAVRA(pos);
            continue;
        }
        int nesp = 0, ult_rn = 0;
        while (FLG(pos + nesp) & F_ESPACO) {
            uint32_t c2 = CPT(pos + nesp);
            if (c2 == '\r' || c2 == '\n') ult_rn = pos + nesp + 1;
            nesp++;
        }
        if (ult_rn > 0) { pos = ult_rn; PALAVRA(pos); continue; }
        if (nesp > 1 && pos + nesp < n) { pos += nesp - 1; PALAVRA(pos); continue; }
        if (nesp > 0) { pos += nesp; PALAVRA(pos); continue; }
        PALAVRA(++pos);
    }
#undef CPT
#undef FLG
#undef PALAVRA
    return total;
}

static int trecho_bpe(const llm_tokens_t *t, const char *s, size_t n, int *saida, int max)
{
    if (!n) return 0;
    uint32_t *cp = llm_aloca(n * sizeof(uint32_t));
    if (!cp) return 0;
    int nc = 0;
    for (size_t i = 0; i < n;) {
        uint32_t c;
        i += (size_t)utf8_ler((const uint8_t *)s + i, n - i, &c);
        cp[nc++] = c;
    }
    int r = pretokenizar(t, cp, nc, saida, max);
    llm_libera(cp);
    return r;
}

/* ------------------------------------------------------------ SPM (D616) */

typedef struct { int ini, n, ant, prox; } spm_sim_t;
typedef struct { float ponto; int esq, dir, tam; } spm_par_t;

/* ¿Va a antes que b en la cola? (mayor puntuación; a igualdad, más a la izquierda) */
static bool spm_antes(const spm_par_t *a, const spm_par_t *b)
{
    return a->ponto > b->ponto || (a->ponto == b->ponto && a->esq < b->esq);
}

static void spm_subir(spm_par_t *h, int i)
{
    while (i > 0) {
        int p = (i - 1) / 2;
        if (!spm_antes(&h[i], &h[p])) break;
        spm_par_t x = h[i]; h[i] = h[p]; h[p] = x;
        i = p;
    }
}

static void spm_descer(spm_par_t *h, int n, int i)
{
    for (;;) {
        int l = 2 * i + 1, r = l + 1, m = i;
        if (l < n && spm_antes(&h[l], &h[m])) m = l;
        if (r < n && spm_antes(&h[r], &h[m])) m = r;
        if (m == i) break;
        spm_par_t x = h[i]; h[i] = h[m]; h[m] = x;
        i = m;
    }
}

typedef struct { const llm_tokens_t *t; const char *txt; spm_sim_t *s; spm_par_t *h; int nh, cap; } spm_t;

static void spm_par(spm_t *z, int esq, int dir)
{
    if (esq < 0 || dir < 0 || z->nh >= z->cap) return;
    int tam = z->s[esq].n + z->s[dir].n;
    int id = buscar_tok(z->t, z->txt + z->s[esq].ini, (size_t)tam);
    if (id < 0) return;
    spm_par_t *p = &z->h[z->nh];
    p->ponto = z->t->pontos[id]; p->esq = esq; p->dir = dir; p->tam = tam;
    spm_subir(z->h, z->nh++);
}

/* Un trozo sin especiales: «▁» por los espacios, fusiones por puntuación y bytes de reserva. */
static int trecho_spm(const llm_tokens_t *t, const char *s, size_t n, bool prefixo, int *saida, int max)
{
    if (!n && !prefixo) return 0;
    size_t nesc = (prefixo ? 3 : 0);
    for (size_t i = 0; i < n; i++) nesc += s[i] == ' ' ? 3 : 1;
    char *txt = llm_aloca(nesc + 1);
    spm_sim_t *sim = llm_aloca((nesc + 1) * sizeof(spm_sim_t));
    spm_par_t *h = llm_aloca((3 * nesc + 4) * sizeof(spm_par_t));
    if (!txt || !sim || !h) { llm_libera(txt); llm_libera(sim); llm_libera(h); return 0; }
    size_t k = 0;
    if (prefixo) { txt[k++] = (char)0xE2; txt[k++] = (char)0x96; txt[k++] = (char)0x81; }
    for (size_t i = 0; i < n; i++) {
        if (s[i] == ' ') { txt[k++] = (char)0xE2; txt[k++] = (char)0x96; txt[k++] = (char)0x81; }
        else txt[k++] = s[i];
    }
    /* los caracteres UTF-8 (como unicode_len_utf8: por el primer byte, sin pasar del final) */
    int ns = 0;
    for (size_t i = 0; i < k;) {
        uint8_t b = (uint8_t)txt[i];
        size_t l = b < 0x80 ? 1 : (b & 0xE0) == 0xC0 ? 2 : (b & 0xF0) == 0xE0 ? 3 : (b & 0xF8) == 0xF0 ? 4 : 1;
        if (l > k - i) l = k - i;
        sim[ns].ini = (int)i; sim[ns].n = (int)l; sim[ns].ant = ns - 1;
        i += l;
        sim[ns].prox = i == k ? -1 : ns + 1;
        ns++;
    }
    spm_t z = { t, txt, sim, h, 0, (int)(3 * nesc + 4) };
    for (int i = 1; i < ns; i++) spm_par(&z, i - 1, i);
    while (z.nh > 0) {
        spm_par_t p = h[0];
        h[0] = h[--z.nh];
        spm_descer(h, z.nh, 0);
        spm_sim_t *e = &sim[p.esq], *d = &sim[p.dir];
        if (!e->n || !d->n || e->n + d->n != p.tam) continue;
        e->n += d->n;
        d->n = 0;
        e->prox = d->prox;
        if (d->prox >= 0) sim[d->prox].ant = p.esq;
        spm_par(&z, e->ant, p.esq);
        spm_par(&z, p.esq, e->prox);
    }
    int total = 0;
    for (int i = ns ? 0 : -1; i != -1 && total < max; i = sim[i].prox) {
        int id = buscar_tok(t, txt + sim[i].ini, (size_t)sim[i].n);
        if (id >= 0) { saida[total++] = id; continue; }
        for (int j = 0; j < sim[i].n && total < max; j++) {
            int b = t->byte_tok[(uint8_t)txt[sim[i].ini + j]];
            if (b >= 0) saida[total++] = b;
        }
    }
    llm_libera(txt); llm_libera(sim); llm_libera(h);
    return total;
}

/* ------------------------------------------------------------ BPE de Gemma 4 (D659) */

typedef struct { uint32_t rango; int esq, dir, tam; } g4_par_t;

static bool g4_antes(const g4_par_t *a, const g4_par_t *b)
{
    return a->rango < b->rango || (a->rango == b->rango && a->esq < b->esq);
}

static void g4_subir(g4_par_t *h, int i)
{
    while (i > 0) {
        int p = (i - 1) / 2;
        if (!g4_antes(&h[i], &h[p])) break;
        g4_par_t x = h[i]; h[i] = h[p]; h[p] = x;
        i = p;
    }
}

static void g4_descer(g4_par_t *h, int n, int i)
{
    for (;;) {
        int l = 2 * i + 1, r = l + 1, m = i;
        if (l < n && g4_antes(&h[l], &h[m])) m = l;
        if (r < n && g4_antes(&h[r], &h[m])) m = r;
        if (m == i) break;
        g4_par_t x = h[i]; h[i] = h[m]; h[m] = x;
        i = m;
    }
}

typedef struct { int ini, n, ant, prox, id; } g4_sim_t;
typedef struct { const llm_tokens_t *t; const char *txt; g4_sim_t *s; g4_par_t *h; int nh, cap; } g4_t;

static void g4_par(g4_t *z, int esq, int dir)
{
    if (esq < 0 || dir < 0 || z->nh >= z->cap) return;
    uint32_t r;
    if (!buscar_rango_g4(z->t, z->s[esq].id, z->s[dir].id, &r)) return;
    g4_par_t *p = &z->h[z->nh];
    p->rango = r; p->esq = esq; p->dir = dir; p->tam = z->s[esq].n + z->s[dir].n;
    g4_subir(z->h, z->nh++);
}

/* Una «palabra» (una línea sin «\n», ya con «▁», o una tirada de «\n»). */
static int g4_palavra(const llm_tokens_t *t, const char *txt, size_t k, int *saida, int max)
{
    if (!k || max <= 0) return 0;
    if (txt[0] == '\n') {   /* una tirada de saltos que es un token va entera (llama.cpp, PR 21343) */
        int id = buscar_tok(t, txt, k);
        if (id >= 0) { saida[0] = id; return 1; }
    }
    g4_sim_t *sim = llm_aloca((k + 1) * sizeof(g4_sim_t));
    g4_par_t *h = llm_aloca((3 * k + 4) * sizeof(g4_par_t));
    if (!sim || !h) { llm_libera(sim); llm_libera(h); return 0; }
    int ns = 0;
    for (size_t i = 0; i < k;) {   /* caracteres UTF-8 como unicode_len_utf8 (por el primer byte) */
        uint8_t b = (uint8_t)txt[i];
        size_t l = b < 0x80 ? 1 : (b & 0xE0) == 0xC0 ? 2 : (b & 0xF0) == 0xE0 ? 3 : (b & 0xF8) == 0xF0 ? 4 : 1;
        if (l > k - i) l = k - i;
        sim[ns].ini = (int)i; sim[ns].n = (int)l; sim[ns].ant = ns - 1;
        sim[ns].id = buscar_tok(t, txt + i, l);
        i += l;
        sim[ns].prox = i == k ? -1 : ns + 1;
        ns++;
    }
    g4_t z = { t, txt, sim, h, 0, (int)(3 * k + 4) };
    for (int i = 1; i < ns; i++) g4_par(&z, i - 1, i);
    while (z.nh > 0) {
        g4_par_t p = h[0];
        h[0] = h[--z.nh];
        g4_descer(h, z.nh, 0);
        g4_sim_t *e = &sim[p.esq], *d = &sim[p.dir];
        if (!e->n || !d->n || e->n + d->n != p.tam) continue;
        e->n += d->n;
        e->id = buscar_tok(t, txt + e->ini, (size_t)e->n);
        d->n = 0;
        e->prox = d->prox;
        if (d->prox >= 0) sim[d->prox].ant = p.esq;
        g4_par(&z, e->ant, p.esq);
        g4_par(&z, p.esq, e->prox);
    }
    int total = 0;
    for (int i = ns ? 0 : -1; i != -1 && total < max; i = sim[i].prox) {
        if (sim[i].id >= 0) { saida[total++] = sim[i].id; continue; }
        for (int j = 0; j < sim[i].n && total < max; j++) {
            int b = t->byte_tok[(uint8_t)txt[sim[i].ini + j]];
            if (b >= 0) saida[total++] = b;
        }
    }
    llm_libera(sim); llm_libera(h);
    return total;
}

/* Un trozo sin especiales: los espacios a «▁» y las tiradas de «\n» aparte. */
static int trecho_g4(const llm_tokens_t *t, const char *s, size_t n, int *saida, int max)
{
    if (!n) return 0;
    size_t nesc = 0;
    for (size_t i = 0; i < n; i++) nesc += s[i] == ' ' ? 3 : 1;
    char *txt = llm_aloca(nesc + 1);
    if (!txt) return 0;
    size_t k = 0;
    for (size_t i = 0; i < n; i++) {
        if (s[i] == ' ') { txt[k++] = (char)0xE2; txt[k++] = (char)0x96; txt[k++] = (char)0x81; }
        else txt[k++] = s[i];
    }
    int total = 0;
    for (size_t i = 0; i < k && total < max;) {
        size_t j = i;
        bool nl = txt[i] == '\n';
        while (j < k && (txt[j] == '\n') == nl) j++;
        total += g4_palavra(t, txt + i, j - i, saida + total, max - total);
        i = j;
    }
    llm_libera(txt);
    return total;
}

/* ------------------------------------------------------------ entrada */

int llm_tokenizar(const llm_tokens_t *t, const char *s, size_t n, bool especiais, int *saida, int max)
{
    int total = 0;
    size_t ini = 0;
    bool ant_especial = true;   /* SPM: el espacio de delante va al principio y después de un especial */
#define TRECHO(a, b) (t->modo == LLM_TOK_SPM ? trecho_spm(t, s + (a), (b) - (a), t->espaco_prefixo && ant_especial, saida + total, max - total) \
                      : t->pre == LLM_PRE_GEMMA4 ? trecho_g4(t, s + (a), (b) - (a), saida + total, max - total) \
                                             : trecho_bpe(t, s + (a), (b) - (a), saida + total, max - total))
    for (size_t i = 0; i < n;) {
        int achado = -1;
        uint8_t c0 = (uint8_t)s[i];
        for (int k = t->esp_ini[c0]; k < t->esp_ini[c0 + 1]; k++) {   /* del más largo al más corto */
            int id = t->esp_ord[k];
            if (t->tipo[id] == 3 && !especiais) continue;
            const llm_texto_t *x = &t->tok[id];
            if (x->n <= n - i && llm_memcmp(s + i, x->s, x->n) == 0) { achado = id; break; }
        }
        if (achado < 0) { i++; continue; }
        if (i > ini) { total += TRECHO(ini, i); ant_especial = false; }
        if (total < max) saida[total++] = achado;
        ant_especial = true;
        i += t->tok[achado].n;
        ini = i;
        if (total >= max) return max;
    }
    if (n > ini) total += TRECHO(ini, n);
#undef TRECHO
    return total > max ? max : total;
}

int llm_token_bytes(const llm_tokens_t *t, int id, char *buf, int max)
{
    if (id < 0 || id >= t->n) return 0;
    const llm_texto_t *x = &t->tok[id];
    int n = 0;
    if (t->tipo[id] == 3 || t->tipo[id] == 4) {
        for (uint32_t i = 0; i < x->n && n < max; i++) buf[n++] = x->s[i];
        return n;
    }
    if (t->modo == LLM_TOK_SPM || t->pre == LLM_PRE_GEMMA4) {
        int b = t->tipo[id] == 6 ? byte_de_token(x) : -1;
        if (b >= 0) { if (max > 0) buf[n++] = (char)b; return n; }
        for (uint32_t i = 0; i < x->n && n < max;) {   /* «▁» -> espacio */
            if (i + 3 <= x->n && (uint8_t)x->s[i] == 0xE2 && (uint8_t)x->s[i + 1] == 0x96 && (uint8_t)x->s[i + 2] == 0x81) {
                buf[n++] = ' ';
                i += 3;
            } else buf[n++] = x->s[i++];
        }
        return n;
    }
    for (uint32_t i = 0; i < x->n && n < max;) {
        uint32_t c;
        i += (uint32_t)utf8_ler((const uint8_t *)x->s + i, x->n - i, &c);
        int b = c < 512 ? cp_byte[c] : -1;
        if (b >= 0) buf[n++] = (char)b;
        else { char u8[4]; int k = utf8_escrever(c, u8); for (int j = 0; j < k && n < max; j++) buf[n++] = u8[j]; }
    }
    return n;
}
