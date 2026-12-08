// SPDX-License-Identifier: GPL-3.0-only
/* depurar_arranque.c - interruptores de /sistema/conf/acpi-depurar.conf y registro del kernel en disco durante
 * el primer minuto (D514). Ver kernel/inc/depurar_arranque.h. */
#include "depurar_arranque.h"
#include "console.h"
#include "cpu.h"
#include "disco.h"
#include "memoria.h"
#include "processo.h"
#include "rastro.h"
#include "relogio.h"
#include "texto.h"
#include "vfs.h"
#include "montagem.h"
#include "abi.h"
#include "trava.h"

#define CONF "/sistema/conf/acpi-depurar.conf"
#define SAIDA "/home/arranque-kernel.txt"
#define ANTERIOR "/home/arranque-kernel.anterior.txt"
#define CHAVES 12

static char  chave[CHAVES][16], valor[CHAVES][16];
static int   n_chaves;
static bool  lido, existe, registro;
#define BUF_TAM (64 * 1024)
static char buf[BUF_TAM];   /* el final del registro (en BSS: un kmalloc tan grande no siempre sale) */

void depurar_arranque_ler(void)
{
    if (lido) return;
    lido = true;
    uint8_t *d = NULL;
    uint32_t n = 0;
    if (vfs_ler_inteiro(CONF, &d, &n) < 0 || !d) return;
    existe = true;
    uint32_t i = 0;
    while (i < n && n_chaves < CHAVES) {
        while (i < n && (d[i] == ' ' || d[i] == '\t' || d[i] == '\r' || d[i] == '\n')) i++;
        if (i >= n) break;
        if (d[i] == '#') { while (i < n && d[i] != '\n') i++; continue; }
        int k = 0;
        while (i < n && d[i] != ' ' && d[i] != '\t' && d[i] != '=' && d[i] != '\n' && d[i] != '\r') {
            if (k < 15) chave[n_chaves][k++] = (char)d[i];
            i++;
        }
        chave[n_chaves][k] = 0;
        while (i < n && (d[i] == ' ' || d[i] == '\t' || d[i] == '=')) i++;
        k = 0;
        while (i < n && d[i] != ' ' && d[i] != '\t' && d[i] != '\n' && d[i] != '\r' && d[i] != '#') {
            if (k < 15) valor[n_chaves][k++] = (char)d[i];
            i++;
        }
        valor[n_chaves][k] = 0;
        while (i < n && d[i] != '\n') i++;
        if (chave[n_chaves][0]) n_chaves++;
    }
    kfree(d);
    registro = depurar_arranque_sim("registro", true);
    trava_conf_d614();   /* D614: d614_justo, d614_giro, d614_trozos (trava.h) */
    char linha[160];
    int p = 0;
    for (int c = 0; c < n_chaves; c++)
        p += snformatar(linha + p, sizeof linha - (uint32_t)p, " %s=%s", chave[c], valor[c]);
    klog("[DEPURAR] %s:%s (D514)\n", CONF, n_chaves ? linha : " vacio");
}

const char *depurar_arranque_valor(const char *c)
{
    for (int i = 0; i < n_chaves; i++)
        if (!txt_compara(chave[i], c)) return valor[i];
    return NULL;
}

bool depurar_arranque_sim(const char *c, bool padrao)
{
    const char *v = depurar_arranque_valor(c);
    if (!v) return padrao;
    if (!txt_compara(v, "no") || !txt_compara(v, "0")) return false;
    if (!txt_compara(v, "si") || !txt_compara(v, "1")) return true;
    return padrao;
}

/* El registro del kernel al disco: el fichero entero cada vez (como mucho 64 KB) y grabado ya. /home es casi
 * siempre un montaje (ext2, la capa de la live): se escribe por su sistema de archivos, como un open() del
 * kernel; si no lo es, en el árbol de la RAM. */
static bool avisado;
static void aviso(const char *que, int r)
{
    if (avisado) return;
    avisado = true;
    klog("[DEPURAR] %s %s (%d): el registro no se guarda en disco\n", que, SAIDA, r);
}

static void escrever_montado(montagem_t *m, const char *rel, uint32_t n)
{
    if (m->opcoes & MONTAR_SO_LEITURA) { aviso("solo lectura:", 0); return; }
    void *f = kcalloc(m->fs->tam_arq ? m->fs->tam_arq : 4);
    if (!f) { aviso("sin memoria para", 0); return; }
    uint32_t tam = 0;
    int r = m->fs->abrir(m->priv, rel, ABRIR_ESCREVER | ABRIR_CRIAR | ABRIR_TRUNCAR, f, &tam);
    if (r < 0) { kfree(f); aviso("no se puede abrir", r); return; }
    if (m->fs->truncar) m->fs->truncar(m->priv, f, 0);
    tam = 0;
    r = n ? m->fs->escrever(m->priv, f, 0, buf, n, &tam) : 0;
    if (r < 0) aviso("no se puede escribir", r);
    if (m->fs->sincronizar) m->fs->sincronizar(m->priv, f);
    m->fs->fechar(m->priv, f);
    kfree(f);
}

static void gravar(void)
{
    if (!registro) return;
    uint32_t n = console_log_copiar(buf, BUF_TAM);
    const char *rel;
    montagem_t *m = montagem_de(SAIDA, &rel);
    if (m && *rel) escrever_montado(m, rel, n);
    else {
        no_t *x = vfs_achar(SAIDA);
        int rc = 0;
        if (!x) rc = vfs_criar(SAIDA, TIPO_ARQUIVO, &x);
        if (rc < 0 || !x || x->tipo == TIPO_PASTA) { aviso("no se puede crear", rc); return; }
        vfs_truncar(x);
        int w = n ? vfs_escrever(x, 0, buf, n) : 0;
        if (w < 0) aviso("no se puede escribir", w);
    }
    disco_sincronizar(NULL);
    rastro_guardar_log();   /* y en la RAM que sobrevive a un reinicio en caliente (D493) */
}

void depurar_arranque_passo(const char *passo)
{
    klog("[DEPURAR] paso: %s (%u ms)\n", passo, relogio_tiques() * (1000 / TIQUES_POR_SEGUNDO));
    gravar();
}

static void dormir_2s(void)
{
    static const char canal = 0;
    int_desliga();
    processo_atual()->acordar_em = relogio_tiques() + 2 * TIQUES_POR_SEGUNDO;
    bloquear(&canal);
    ceder();
    processo_atual()->acordar_em = 0;
    int_liga();
}

static void tarefa(void *arg)
{
    (void)arg;
    for (int i = 0; i < 30; i++) {
        gravar();
        dormir_2s();
    }
    klog("[DEPURAR] fin del registro en disco (%s)\n", SAIDA);
    gravar();
}

void depurar_arranque_iniciar_tarefa(void)
{
    if (!registro) return;
    /* el del arranque anterior, por si era el que colgó */
    const char *rel, *rel2;
    montagem_t *m = montagem_de(SAIDA, &rel), *m2 = montagem_de(ANTERIOR, &rel2);
    if (m && m == m2 && *rel && m->fs->renomear && !(m->opcoes & MONTAR_SO_LEITURA)) {
        if (m->fs->apagar) m->fs->apagar(m->priv, rel2);
        m->fs->renomear(m->priv, rel, rel2);
    } else if (!m) {
        vfs_apagar(ANTERIOR);
        vfs_renomear(SAIDA, ANTERIOR);
    }
    klog("[DEPURAR] el registro del kernel se guarda en %s cada 2 s durante 60 s\n", SAIDA);
    tarefa_kernel("registro-disco", tarefa, NULL);
}
