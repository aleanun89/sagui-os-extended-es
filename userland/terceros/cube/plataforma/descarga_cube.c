// SPDX-License-Identifier: zlib
/* descarga_cube.c - baja los datos originales de Cube de la web original y los instala (D543, ampliación).
 *
 * Los datos del juego (mapas, texturas, modelos, sonidos y música) son de sus autores, con condiciones
 * propias, y no se distribuyen con SaguiOS: esta ventana los baja, a petición de la persona y para su uso
 * propio, del paquete de agosto de 2005 del proyecto «cube» de SourceForge (la misma URL y suma que
 * tools/cube_datos.sh). Pasos:
 *   1. wget (HTTPS con la TLS del sistema, sigue las redirecciones de SourceForge) a un archivo temporal
 *      en la partición de juegos; la barra sale del tamaño que va teniendo el archivo;
 *   2. SHA-256 del archivo: si no coincide no se instala nada;
 *   3. se descomprime el tar.gz en una carpeta temporal (solo data, packages, docs, demos, readme.html y
 *      autoexec.cfg, rutas confinadas) y, entera, se renombra a /jogos/Cube.
 * En cualquier fallo o al cancelar se borran el temporal y la carpeta a medias: nunca queda nada a medias. */
#include "sagui.h"
#include "gui.h"
#include "compressao.h"
#include "sha256.h"

#include <string.h>
#include <stdio.h>

#include "descarga_cube.h"

#define PATH_C 200

enum { P_INFO, P_BAIXANDO, P_VERIFICANDO, P_INSTALANDO, P_OK, P_ERRO };

typedef struct {
    int  fase;
    int  pid;                 /* wget */
    int  fd;                  /* lectura del archivo para la suma */
    sha256_t hash;
    unsigned lidos;
    uint8_t *tar;             /* el tar descomprimido */
    int  tar_n, tar_pos;
    char tmp_arq[PATH_C], tmp_dir[PATH_C], destino[PATH_C];
    char estado[160], detalhe[200];
    const descarga_cfg_t *cfg;
    const char *url, *sha, *cacert;
    unsigned tam;
} dl_t;

static dl_t D;
static uint8_t bloco[65536];

/* ---------------------------------------------------------------- utilidades de archivos */

static int existe_ruta(const char *c)
{
    info_arquivo_t i;
    return info_arquivo(c, &i) >= 0;
}

/* Borra una carpeta y todo lo que tiene (el temporal de la instalación). */
static void apagar_arvore(const char *pasta, int fundo)
{
    entrada_pasta_t *v = NULL;
    int n = fundo < 16 ? listar_tudo(pasta, &v) : 0;
    for (int i = 0; i < n; i++) {
        char c[PATH_C];
        if (v[i].nome[0] == '.' && (!v[i].nome[1] || (v[i].nome[1] == '.' && !v[i].nome[2]))) continue;
        caminho_juntar(c, sizeof c, pasta, v[i].nome);
        if (v[i].tipo == TIPO_PASTA) apagar_arvore(c, fundo + 1);
        else apagar(c);
    }
    if (v) libera(v);
    remover_pasta(pasta);
}

static void limpar(void)
{
    if (D.pid > 0) { matar(D.pid); int st; esperar_pid(D.pid, &st, 0); D.pid = 0; }
    if (D.fd > 0) { fechar(D.fd); D.fd = 0; }
    if (D.tar) { libera(D.tar); D.tar = NULL; }
    if (existe_ruta(D.tmp_arq)) apagar(D.tmp_arq);
    if (existe_ruta(D.tmp_dir)) apagar_arvore(D.tmp_dir, 0);
}

static void falhar(const char *msg)
{
    limpar();
    copia_texto(D.estado, msg, sizeof D.estado);
    D.detalhe[0] = 0;
    D.fase = P_ERRO;
    registrar("[CUBE-DESCARGA] error: %s", msg);
}

static void hex_de(const unsigned char *h, char *s)
{
    static const char x[] = "0123456789abcdef";
    for (int i = 0; i < SHA256_TAM; i++) { s[2 * i] = x[h[i] >> 4]; s[2 * i + 1] = x[h[i] & 15]; }
    s[64] = 0;
}

/* ---------------------------------------------------------------- pasos */

static void comecar(void)
{
    if (existe_ruta(D.destino)) {
        char m[160];
        formatar_texto(m, sizeof m, _("Ya existe %s: muévala o bórrela y vuelva a intentarlo."), D.destino);
        falhar(m);
        return;
    }
    limpar();   /* restos de un intento anterior */
    D.estado[0] = D.detalhe[0] = 0;
    char *av[10];
    int n = 0;
    av[n++] = (char *)"wget"; av[n++] = (char *)"-q";
    if (D.cacert && D.cacert[0]) { av[n++] = (char *)"--cacert"; av[n++] = (char *)D.cacert; }
    av[n++] = (char *)"-O"; av[n++] = D.tmp_arq; av[n++] = (char *)D.url; av[n] = NULL;
    D.pid = executar("/bin/wget", av);
    if (D.pid <= 0) { D.pid = 0; falhar(_("No se pudo ejecutar wget.")); return; }
    D.fase = P_BAIXANDO;
    copia_texto(D.estado, _("Descargando..."), sizeof D.estado);
    registrar("[CUBE-DESCARGA] bajando %s", D.url);
}

static unsigned tam_atual(void)
{
    info_arquivo_t i;
    return info_arquivo(D.tmp_arq, &i) >= 0 ? i.tamanho : 0;
}

static void mb(char *s, int max, unsigned v)
{
    formatar_texto(s, (size_t)max, "%u,%u MB", v / 1048576u, (v % 1048576u) * 10u / 1048576u);
}

static void passo_baixando(void)
{
    char a[24], b[24];
    unsigned t = tam_atual();
    mb(a, sizeof a, t);
    mb(b, sizeof b, D.tam);
    formatar_texto(D.detalhe, sizeof D.detalhe, "%s / %s", a, b);
    int st = 0;
    if (esperar_pid(D.pid, &st, 1) <= 0) return;   /* sigue bajando */
    D.pid = 0;
    int cod = (st & 0x7f) ? 255 : (st >> 8) & 0xff;
    if (cod != 0) {
        const char *m;
        switch (cod) {
        case 4:  m = t ? _("La descarga se cortó a medias (¿disco lleno o red caída?).")
                       : _("No se pudo descargar: no hay conexión con el servidor (¿hay red?)."); break;
        case 5:  m = _("La conexión segura (HTTPS) con el servidor falló: certificado no válido."); break;
        case 8:  m = _("El servidor respondió con un error o una redirección no válida."); break;
        case 3:  m = _("No se pudo escribir el archivo temporal (¿disco lleno?)."); break;
        default: m = _("La descarga se interrumpió."); break;
        }
        falhar(m);
        return;
    }
    if (t == 0) { falhar(_("La descarga llegó vacía.")); return; }
    D.fd = abrir(D.tmp_arq, ABRIR_LER);
    if (D.fd < 0) { D.fd = 0; falhar(_("No se pudo leer el archivo descargado.")); return; }
    sha256_iniciar(&D.hash);
    D.lidos = 0;
    D.fase = P_VERIFICANDO;
    copia_texto(D.estado, _("Comprobando la suma SHA-256..."), sizeof D.estado);
    registrar("[CUBE-DESCARGA] descargado (%u bytes), comprobando la suma", t);
}

static void passo_verificando(void)
{
    int n = ler(D.fd, bloco, sizeof bloco);
    if (n > 0) { sha256_somar(&D.hash, bloco, (unsigned)n); D.lidos += (unsigned)n; return; }
    fechar(D.fd);
    D.fd = 0;
    unsigned char h[SHA256_TAM];
    char hx[65];
    sha256_fim(&D.hash, h);
    hex_de(h, hx);
    if (n < 0 || strcmp(hx, D.sha) != 0) {
        registrar("[CUBE-DESCARGA] suma distinta: %s", hx);
        falhar(_("La suma SHA-256 no coincide: el archivo no es el esperado. No se ha instalado nada."));
        return;
    }
    registrar("[CUBE-DESCARGA] suma SHA-256 correcta");
    int len = 0;
    uint8_t *gz = carregar_arquivo(D.tmp_arq, &len);
    if (!gz) { falhar(_("No hay memoria para abrir el paquete.")); return; }
    int r = gzip_descomprimir(gz, len, &D.tar, &D.tar_n, NULL, 0);
    libera(gz);
    apagar(D.tmp_arq);   /* ya no hace falta: libera sitio antes de escribir los datos */
    if (r < 0) { D.tar = NULL; falhar(_("El paquete no se pudo descomprimir (¿falta memoria?).")); return; }
    D.tar_pos = 0;
    if (criar_pasta_p(D.tmp_dir) < 0) { falhar(_("No se pudo crear la carpeta de instalación en la partición de juegos.")); return; }
    D.fase = P_INSTALANDO;
    copia_texto(D.estado, _("Instalando los datos del juego..."), sizeof D.estado);
}

/* "cube/data/x.png" -> "data/x.png" si está permitido; rechaza «..», rutas absolutas y lo que no es del juego. */
static bool ruta_permitida(const char *nome, char *saida, int max)
{
    while (nome[0] == '.' && nome[1] == '/') nome += 2;
    while (*nome == '/') nome++;
    const char *p = strchr(nome, '/');
    if (!p) return false;   /* un archivo suelto en la raíz del tar */
    p++;
    for (const char *q = nome; *q; q++)
        if (q[0] == '.' && q[1] == '.' && (q == nome || q[-1] == '/') && (q[2] == '/' || !q[2])) return false;
    static const char *const ok[] = { "data", "packages", "docs", "demos", NULL };
    bool val = false;
    for (int i = 0; ok[i]; i++) {
        size_t l = strlen(ok[i]);
        if (strncmp(p, ok[i], l) == 0 && (p[l] == '/' || !p[l])) val = true;
    }
    if (strcmp(p, "readme.html") == 0 || strcmp(p, "autoexec.cfg") == 0) val = true;
    if (!val || (int)strlen(p) >= max) return false;
    copia_texto(saida, p, (size_t)max);
    int l = (int)strlen(saida);
    while (l > 0 && saida[l - 1] == '/') saida[--l] = 0;
    return l > 0;
}

static void passo_instalando(void)
{
    static tar_entrada_t e;
    unsigned feito = 0;
    for (int k = 0; k < 40 && feito < (1u << 20); k++) {
        int r = tar_proximo(D.tar, D.tar_n, &D.tar_pos, &e);
        if (r < 0) { falhar(_("El paquete está corrupto.")); return; }
        if (r == 0) {
            libera(D.tar);
            D.tar = NULL;
            char c[PATH_C];
            caminho_juntar(c, sizeof c, D.tmp_dir, "data/newchars.png");
            if (!existe_ruta(c)) { falhar(_("El paquete no trae los datos del juego (falta data/newchars.png).")); return; }
            criar_pasta_p(D.tmp_dir);
            char pasta_s[PATH_C];
            caminho_juntar(pasta_s, sizeof pasta_s, D.tmp_dir, "savegames");
            criar_pasta_p(pasta_s);
            caminho_juntar(pasta_s, sizeof pasta_s, D.tmp_dir, "screenshots");
            criar_pasta_p(pasta_s);
            if (renomear(D.tmp_dir, D.destino) < 0) { falhar(_("No se pudo colocar la carpeta del juego en su sitio.")); return; }
            D.fase = P_OK;
            formatar_texto(D.estado, sizeof D.estado, _("Listo: datos instalados en %s."), D.destino);
            D.detalhe[0] = 0;
            registrar("[CUBE-DESCARGA] instalado en %s", D.destino);
            return;
        }
        char rel[PATH_C], dst[PATH_C * 2];
        if (e.tipo != '0' && e.tipo != '5') continue;
        if (!ruta_permitida(e.nome, rel, sizeof rel)) continue;
        caminho_juntar(dst, sizeof dst, D.tmp_dir, rel);
        if (e.tipo == '5') { criar_pasta_p(dst); continue; }
        char *b = acha_ultimo_char(dst, '/');
        if (b) { *b = 0; criar_pasta_p(dst); *b = '/'; }
        if (salvar_arquivo(dst, e.dados, (int)e.tamanho) < 0) {
            falhar(_("No se pudo escribir en la partición de juegos (¿disco lleno o solo lectura?)."));
            return;
        }
        feito += e.tamanho;
    }
    formatar_texto(D.detalhe, sizeof D.detalhe, "%u %%", D.tar_n ? (unsigned)((unsigned long long)D.tar_pos * 100 / (unsigned)D.tar_n) : 0u);
}

static int percentagem(void)
{
    unsigned long long p = 0;
    switch (D.fase) {
    case P_BAIXANDO:    p = D.tam ? (unsigned long long)tam_atual() * 100 / D.tam : 0; if (p > 99) p = 99; break;
    case P_VERIFICANDO: p = D.tam ? (unsigned long long)D.lidos * 100 / D.tam : 100; if (p > 100) p = 100; break;
    case P_INSTALANDO:  p = D.tar_n ? (unsigned long long)D.tar_pos * 100 / (unsigned)D.tar_n : 0; break;
    case P_OK:          p = 100; break;
    default: break;
    }
    return (int)p;
}

/* ---------------------------------------------------------------- ventana */

static int escrever_ruptura(jan_t *j, int x, int y, const char *t, int por_linha, uint32_t cor)
{
    int l = (int)strlen(t), n = 0;
    for (int i = 0; i < l; i += por_linha, n++) {
        int c = l - i < por_linha ? l - i : por_linha;
        g_texto_n(j, x, y + n * 18, t + i, c, cor);
    }
    return n;
}

int descarga_cube(const descarga_cfg_t *cfg)
{
    memset(&D, 0, sizeof D);
    D.cfg = cfg;
    D.url = cfg && cfg->url ? cfg->url : CUBE_DATOS_URL;
    D.sha = cfg && cfg->sha256 ? cfg->sha256 : CUBE_DATOS_SHA256;
    D.tam = cfg && cfg->tam ? cfg->tam : CUBE_DATOS_TAM;
    D.cacert = cfg ? cfg->cacert : NULL;
    copia_texto(D.destino, cfg && cfg->destino ? cfg->destino : CUBE_DATOS_DEST, sizeof D.destino);
    {   /* el temporal y la carpeta a medias, al lado del destino (misma partición: renomear es instantáneo) */
        char pai[PATH_C];
        copia_texto(pai, D.destino, sizeof pai);
        char *b = acha_ultimo_char(pai, '/');
        if (b && b != pai) *b = 0; else copia_texto(pai, "/jogos", sizeof pai);
        caminho_juntar(D.tmp_arq, sizeof D.tmp_arq, pai, ".Cube-descarga.tar.gz");
        caminho_juntar(D.tmp_dir, sizeof D.tmp_dir, pai, ".Cube-descarga");
    }
    char tammb[24], tamtxt[80], aviso_tam[120];
    mb(tammb, sizeof tammb, D.tam);
    formatar_texto(tamtxt, sizeof tamtxt, "%s", tammb);
    formatar_texto(aviso_tam, sizeof aviso_tam, _("Tamaño: %s (%u bytes). Se instalará en %s."), tamtxt, D.tam, D.destino);

    const int L = 760, A = 380;
    jan_t *j = jan_abrir(_("Cube: descargar los datos originales"), L, A);
    if (!j) return 0;
    progresso_t *pb = progresso_criar(16, 288, L - 32, 18, false);
    progresso_texto(pb, true);
    botao_t b1 = { 230, A - 50, 150, 28, "", false };
    botao_t b2 = { 400, A - 50, 130, 28, "", false };
    int jogar = 0, sair_ja = 0;
    if (cfg && cfg->auto_iniciar) comecar();
    unsigned ultimo = 0;
    bool redesenhar = true;
    registrar("[CUBE-DESCARGA] ventana abierta");
    while (!sair_ja) {
        if (redesenhar) {
        redesenhar = false;
        g_retangulo(j, 0, 0, L, A, COR_FUNDO);
        int y = 14;
        rotulo(j, 16, y, _("Los datos originales de Cube son de sus autores"), COR_DESTAQUE); y += 18;
        const char *const txt[] = {
            N_("Los mapas, modelos, texturas, sonidos y música originales de Cube son obra de"),
            N_("muchos autores y tienen condiciones propias (muchos solo permiten el uso no"),
            N_("comercial). No se distribuyen con SaguiOS: se bajan de la web original, para su"),
            N_("uso propio, y solo si usted lo pide."),
        };
        for (int i = 0; i < 4; i++) { rotulo(j, 16, y, _(txt[i]), COR_TEXTO); y += 18; }
        y += 8;
        rotulo(j, 16, y, _("Origen (SourceForge, proyecto «cube», paquete de agosto de 2005):"), COR_TEXTO); y += 18;
        y += 18 * escrever_ruptura(j, 32, y, D.url, 72, COR_TEXTO_FRACO);
        char web[120];
        formatar_texto(web, sizeof web, _("Web del juego: %s"), CUBE_DATOS_WEB);
        rotulo(j, 16, y, web, COR_TEXTO); y += 18;
        rotulo(j, 16, y, aviso_tam, COR_TEXTO); y += 18;
        rotulo(j, 16, y, _("Suma SHA-256 que se exige antes de instalar:"), COR_TEXTO); y += 18;
        g_texto_n(j, 32, y, D.sha, (int)strlen(D.sha), COR_TEXTO_FRACO); y += 18;
        if (D.estado[0]) rotulo(j, 16, 262, D.estado, D.fase == P_ERRO ? 0xd04040 : D.fase == P_OK ? 0x3a9a3a : COR_DESTAQUE);
        if (D.fase == P_ERRO || D.fase == P_OK) {
            /* sin barra: el resultado ya se lee arriba */
        } else if (D.fase != P_INFO) {
            progresso_definir(pb, percentagem());
            progresso_desenhar(j, pb);
            if (D.detalhe[0]) rotulo(j, 16, 312, D.detalhe, COR_TEXTO_FRACO);
        } else {
            rotulo(j, 16, 262, _("Pulse «Descargar» para empezar."), COR_TEXTO_FRACO);
        }
        switch (D.fase) {
        case P_INFO:  b1.texto = _("Descargar"); b2.texto = _("Cerrar"); break;
        case P_ERRO:  b1.texto = _("Reintentar"); b2.texto = _("Cerrar"); break;
        case P_OK:    b1.texto = _("Jugar"); b2.texto = _("Cerrar"); break;
        default:      b1.texto = _("Cancelar"); b2.texto = ""; break;
        }
        b1.x = b2.texto[0] ? 230 : 305;
        botao_desenhar(j, &b1);
        if (b2.texto[0]) botao_desenhar(j, &b2);
        jan_mostrar(j);
        }
        if (sair_ja) break;
        bool activo = D.fase == P_BAIXANDO || D.fase == P_VERIFICANDO || D.fase == P_INSTALANDO;
        evento_t e;
        int tem = proximo_evento(j->id, &e, !activo);
        if (tem == 1) {
            bool clique1 = false, clique2 = false, esc = false;
            if (e.tipo == EV_FECHAR) esc = true;
            else if (e.tipo == EV_TECLA && e.tecla == TECLA_ESC) esc = true;
            else {
                if (b1.texto[0] && botao_tratar(j, &b1, &e)) clique1 = true;
                else if (e.tipo == EV_TECLA && e.tecla == 10 && b1.texto[0]) clique1 = true;
                if (b2.texto[0] && botao_tratar(j, &b2, &e)) clique2 = true;
            }
            redesenhar = true;
            switch (D.fase) {
            case P_INFO: case P_ERRO:
                if (clique1) { D.fase = P_INFO; comecar(); }
                else if (clique2 || esc) sair_ja = 1;
                break;
            case P_OK:
                if (clique1) { jogar = 1; sair_ja = 1; }
                else if (clique2 || esc) sair_ja = 1;
                break;
            default:   /* bajando, comprobando o instalando: Cancelar */
                if (clique1 || esc) {
                    limpar();
                    D.fase = P_ERRO;
                    copia_texto(D.estado, _("Descarga cancelada. No se ha instalado nada."), sizeof D.estado);
                    D.detalhe[0] = 0;
                    registrar("[CUBE-DESCARGA] cancelada");
                }
                break;
            }
            continue;
        }
        if (activo) {
            if (D.fase == P_BAIXANDO) passo_baixando();
            else if (D.fase == P_VERIFICANDO) passo_verificando();
            else if (D.fase == P_INSTALANDO) passo_instalando();
            unsigned agora = tempo_ms();
            if (agora - ultimo >= 100 || D.fase != P_BAIXANDO) {
                redesenhar = true;
                ultimo = agora;
            }
            if (D.fase == P_BAIXANDO) dormir(40);
        }
    }
    limpar();
    progresso_liberar(pb);
    jan_fechar(j);
    return jogar;
}
