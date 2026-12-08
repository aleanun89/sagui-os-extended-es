// SPDX-License-Identifier: GPL-3.0-only
/* actualizar-arranque - cambiar en remoto (por SSH) la zona de arranque del disco de arranque:
 * la cabecera, la etapa 2, el kernel y el ramdisk de una imagen nueva, sin volver a grabar el
 * pendrive (D492).
 *
 *   actualizar-arranque [opciones] FICHERO   FICHERO: un extracto (tools/extraer_arranque.py, unos MB)
 *                                            o la propia imagen .img (si mide menos de 2 GB)
 *   actualizar-arranque --comprobar FICHERO  solo comprueba y dice qué haría; no escribe nada
 *   actualizar-arranque --volver             vuelve a la zona de arranque de antes del último cambio
 *   actualizar-arranque --estado             qué hay en el disco y con qué arrancó esta vez
 *   opciones: --si (sin preguntar), --reiniciar (al acabar), --sin-ramdisk (solo el kernel),
 *             --opciones-del-disco, --tabla-distinta, --sin-comprobar-version, --copia CARPETA,
 *             --disco NOMBRE
 *
 * Cómo se hace sin riesgo de dejar el disco sin arrancar (lo mismo que «arranque», D392): las piezas
 * nuevas (etapa 2, kernel, ramdisk) se escriben en SITIO LIBRE de la partición de SaguiOS (0xDA), nunca
 * encima de lo que arranca ahora ni de las ranuras de D392; se releen y se comparan; y solo al final la
 * cabecera (LBA 1) pasa a apuntar a ellas, en UNA escritura de un sector. Un corte antes de esa escritura
 * deja el disco como estaba. La siguiente actualización usa el sitio de la anterior (A/B).
 *
 * Qué se comprueba antes: que el fichero es una zona de arranque de SaguiOS entera (cabecera SGHD, etapa
 * 2 con la marca SGE2, kernel.bin por su primera instrucción y su suma, ramdisk SGFS con su suma, y el
 * sha256 del extracto); que su tabla de particiones es la del disco (inicio, tamaño y tipo de cada
 * primaria y de cada lógica; la de SaguiOS en el mismo sitio) y que lo nuevo cabe; y que la versión del
 * kernel nuevo es la de la raíz del sistema (/sistema/raiz/versao): con otra, el kernel no montaría la
 * raíz y arrancaría en el modo rescate, sin sshd (D379).
 *
 * La cabecera nueva es la de la imagen, con lo propio de esta instalación del disco (lo que conserva el
 * instalador o cambia el propio sistema): el identificador (144-155), la resolución guardada (128-131),
 * los sectores del sistema (136), el modo de la raíz (163), lo que guarda «kconfig» (192-255) y los bits
 * smp/ioapic/uacpi de «arranque opciones». Con --opciones-del-disco, todas las opciones del disco (solo
 * cambia dónde está cada pieza). Las ranuras del kernel de prueba y del último bueno (256-511) quedan a
 * cero: con un último bueno fijado, la etapa 2 no arrancaría el kernel nuevo.
 *
 * Antes de escribir guarda una copia de la zona actual (el mismo formato que el extracto) en
 * /home/actualizar-arranque/anterior.sgza (o en SAGUI-CONF si /home no es un disco): «--volver» la
 * vuelve a poner por el mismo camino (y guarda a su vez la de ahora: dos --volver seguidos se anulan).
 *
 * Seguridad: solo root; todo por SIS_DISCO_BLOCOS con la reserva del disco de arranque
 * (DBLOCO_CONF_ARRANQUE, D179; con particiones montadas, DBLOCO_CONF_SAGUI de D392: el kernel solo deja
 * escribir dentro de la partición de SaguiOS sin montar). Nunca se escribe el MBR (LBA 0) ni fuera de
 * la partición de SaguiOS; esto también se mira aquí antes de cada escritura.
 *
 * Discos GPT (D620: instalados por UEFI en el disco entero, D266/D270): la cabecera está en el primer sector de
 * la partición de SaguiOS de la GPT (donde la busca el cargador UEFI), no en el LBA 1. La tabla del fichero
 * (una imagen MBR) no se compara con la del disco: solo cambian kernel y ramdisk dentro de esa partición y la
 * cabecera. La etapa 2 se conserva (un disco GPT no arranca por BIOS). La copia para --volver lleva el MBR
 * protector y, como «LBA 1», la cabecera de la partición: así se lee igual que un extracto. */
#include "sagui.h"
#include "particoes.h"
#include "gpt.h"
#include "sha256.h"

#define CAB_ASSIN    0x44484753u   /* 'SGHD' */
#define E2_MARCA     0x32454753u   /* 'SGE2' en el byte 2 de la etapa 2 (D392) */
#define CAB_OPCOES   6
#define CAB_E2_LBA   8
#define CAB_E2_SET   12
#define CAB_K_LBA    16
#define CAB_K_SET    20
#define CAB_K_BYTES  24
#define CAB_K_ENDER  28
#define CAB_R_LBA    32
#define CAB_R_SET    36
#define CAB_R_BYTES  40
#define CAB_R_ENDER  44
#define CAB_IMG_SET  48
#define CAB_K_ENTR   52
#define CAB_K_SOMA   56
#define CAB_R_SOMA   60
#define OPC_CD       8
#define OPC_LOCAIS   (0x0040 | 0x0080 | 0x1000)   /* smp, ioapic, uacpi: los de «arranque opciones» */
#define PR           256                          /* ranura de prueba (D392) */
#define PB           392                          /* ranura del último bueno */
#define PR_ASSIN     0x52504753u                  /* 'SGPR' */
#define R_ESTADO     4
#define R_NK         5
#define R_NR         6
#define R_ONDE       7
#define R_TRAMOS     32
#define R_SOMA       96
#define PR_FIXA      4
#define MAX_TRAMOS   4
#define KERNEL_END   0x100000u
#define E2_MAX_SET   64          /* ESTAGIO2_MAX_SET */
#define E2_LBA_MAX   16000u      /* el MBR por CHS: la etapa 2, en los primeros 8 MB (D392) */
#define MAX_USADOS   24
#define LIMITE_IMG   0x7FFFFFFFu /* posicionar() es de 32 bits con signo: una .img de hasta 2 GB */

/* El extracto (tools/extraer_arranque.py; la copia de --volver tiene el mismo formato): un sector de
 * cabecera y los sectores de cada pieza seguidos. Todo en little-endian. */
#define ZONA_MAGIA   "SGZONA1"   /* 8 bytes con el cero */
#define ZONA_VERSAO  1
#define Z_VERSAO     8           /* u32 */
#define Z_NPECAS     12          /* u32 */
#define Z_SET_IMG    16          /* u32 sectores de la imagen de la que salió (solo informa) */
#define Z_SHA        24          /* 32 bytes: sha256 de los datos (todo lo que va detrás de este sector) */
#define Z_NOTA       56          /* char[72]: versión, commit, nombre (solo informa) */
#define Z_NOTA_TAM   72
#define Z_PECAS      128         /* 32 x (u32 lba, u32 sectores) */
#define Z_MAX_PECAS  32

#define COPIA_PASTA  "actualizar-arranque"
#define COPIA_NOME   "anterior.sgza"
#define COPIA_NOME2  "anterior-2.sgza"
#define HISTORIAL    "historial.txt"

typedef struct { uint32_t lba, n; } tramo_t;

/* ------------------------------------------------------------------ utilidades */

static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static void po32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static void po16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static uint32_t setores(uint32_t bytes) { return (bytes + 511) / 512; }

static uint32_t soma(const uint8_t *p, uint32_t n)
{
    uint32_t s = 0;
    for (uint32_t i = 0; i < n; i++) s += p[i];
    return s;
}

static int erro(const char *fmt, ...)
{
    char t[400];
    va_list ap;
    va_start(ap, fmt);
    formatar_lista(t, sizeof t, fmt, ap);
    va_end(ap);
    imprimir_em(ERROS, "actualizar-arranque: %s\n", t);
    registrar("actualizar-arranque: ERROR %s", t);
    return 1;
}

static void sha256_texto(const uint8_t *p, uint32_t n, char *s)
{
    unsigned char h[SHA256_TAM];
    sha256(p, n, h);
    for (int i = 0; i < SHA256_TAM; i++) formatar_texto(s + 2 * i, 3, "%02x", h[i]);
}

/* La versión de un kernel.bin: el texto «versión vX.Y» del saludo (kernel/nucleo/principal.c, en
 * Latin-1). Vacío si no se encuentra. */
static void versao_kernel(const uint8_t *k, uint32_t n, char *v, int max)
{
    static const char pista[] = "versi\xf3" "n v";
    uint32_t np = sizeof pista - 1;
    v[0] = 0;
    for (uint32_t i = 0; i + np + 1 < n; i++) {
        if (memcmp(k + i, pista, np) != 0) continue;
        int j = 0;
        const uint8_t *s = k + i + np - 1;   /* desde la «v» */
        while (j < max - 1 && s + j < k + n && s[j] > ' ' && s[j] < 127) { v[j] = (char)s[j]; j++; }
        if (s + j < k + n && s[j] == 0 && j > 1) { v[j] = 0; return; }
        v[0] = 0;
    }
}

/* La primera línea de un fichero de texto (sin espacios al final); false si no existe. */
static bool primeira_linha(const char *caminho, char *v, int max)
{
    int fd = abrir(caminho, ABRIR_LER);
    if (fd < 0) return false;
    int r = ler(fd, v, (unsigned)max - 1);
    fechar(fd);
    if (r < 0) return false;
    v[r] = 0;
    for (int i = 0; i < r; i++) if (v[i] == '\n' || v[i] == '\r') { v[i] = 0; break; }
    for (int k = (int)tam_texto(v); k > 0 && (v[k - 1] == ' ' || v[k - 1] == '\t'); k--) v[k - 1] = 0;
    return true;
}

/* ------------------------------------------------------------------ el disco de arranque */

static struct {
    char        disco[16];
    char        part[16];          /* la partición de SaguiOS ("hda1") */
    uint32_t    p_ini, p_fim;      /* [p_ini, p_fim) absolutos */
    uint32_t    cab_lba;           /* D620: la cabecera: 1 (MBR) o el primer sector de la partición (GPT) */
    bool        gpt;
    uint8_t     mbr[512], cab[512];
    pt_tabela_t tab;
    info_arranque_t arr;
    bool        arr_ok;
    bool        reservado;
    bool        reconhecido;       /* el kernel sabe que es su disco de arranque (la cabecera en memoria es esta) */
} D;

static bool disco_por_flags(char *nome, int max, bool *real)
{
    info_disco_t d;
    char boot[16] = "";
    int nboot = 0;
    *real = false;
    for (int i = 0; listar_discos(i, &d) == 1; i++) {
        if (d.particao) continue;
        if (d.flags & DISCO_ARRANQUE_REAL) {
            info_bloco_t b;
            if (blocos_info(d.nome, &b) == 0 && b.arranque_real) { copia_texto(nome, d.nome, (size_t)max); *real = true; return true; }
        }
        if (d.flags & DISCO_BOOT) { copia_texto(boot, d.nome, sizeof boot); nboot++; }
    }
    /* Tras cambiar la cabecera el kernel ya no la reconoce hasta reiniciar: si solo hay un disco que
     * pudo serlo, ese. */
    if (nboot == 1) { copia_texto(nome, boot, (size_t)max); return true; }
    return false;
}

static bool abrir_disco(const char *pedido)
{
    memset(&D, 0, sizeof D);
    D.arr_ok = info_sistema(INFO_ARRANQUE, &D.arr, sizeof D.arr) == 0;
    bool real = false;
    if (pedido) {
        copia_texto(D.disco, pedido, sizeof D.disco);
        info_bloco_t b;
        real = blocos_info(D.disco, &b) == 0 && b.arranque_real;
    } else if (!disco_por_flags(D.disco, sizeof D.disco, &real)) {
        erro("no se sabe cuál es el disco de arranque (di cuál con --disco NOMBRE; «discos» los lista)");
        return false;
    }
    D.reconhecido = real;
    info_bloco_t b;
    if (blocos_info(D.disco, &b) < 0 || b.inicio) { erro("%s no es un disco entero", D.disco); return false; }
    if (b.bloco_fisico != 512) { erro("%s tiene bloques de %u bytes: solo discos de bloques de 512", D.disco, b.bloco_fisico); return false; }
    if (blocos_ler(D.disco, 0, 1, D.mbr) < 0) { erro("no se puede leer %s", D.disco); return false; }
    if (b.gpt) {
        /* D620: la partición de SaguiOS de la GPT, con la cabecera en su primer sector (como el cargador UEFI). */
        char por[200];
        uint32_t ini = 0, n = 0;
        int num = 0;
        if (gpt_particao_sagui(D.disco, &ini, &n, &num, por, sizeof por) < 0) { erro("%s", por); return false; }
        if (ini < 2 || ini + n < ini) { erro("la partición de SaguiOS de %s no es coherente (sector %u, %u sectores)", D.disco, ini, n); return false; }
        if (real && b.cab_lba && b.cab_lba != ini) {
            erro("el kernel arrancó con la cabecera del sector %u de %s y la GPT dice %u: no se toca nada", b.cab_lba, D.disco, ini);
            return false;
        }
        D.gpt = true;
        D.cab_lba = ini;
        D.p_ini = ini;
        D.p_fim = ini + n;
        pt_nome_particao(D.disco, num, D.part, sizeof D.part);
        if (blocos_ler(D.disco, D.cab_lba, 1, D.cab) < 0) { erro("no se puede leer %s", D.disco); return false; }
        if (le32(D.cab) != CAB_ASSIN) { erro("%s no tiene la cabecera de arranque de SaguiOS en el sector %u", D.disco, D.cab_lba); return false; }
        if (le16(D.cab + CAB_OPCOES) & OPC_CD) { erro("el disco de arranque %s es un CD (solo lectura)", D.disco); return false; }
        static const int partes_g[3] = { CAB_E2_LBA, CAB_K_LBA, CAB_R_LBA };
        for (int k = 0; k < 3; k++) {
            uint32_t pi = le32(D.cab + partes_g[k]), pn = le32(D.cab + partes_g[k] + 4);
            if (!pn || pi <= D.cab_lba || pi >= D.p_fim || pn > D.p_fim - pi) {
                erro("la cabecera de %s es incoherente (una parte fuera de %s)", D.disco, D.part);
                return false;
            }
        }
        return true;
    }
    D.cab_lba = 1;
    if (blocos_ler(D.disco, 1, 1, D.cab) < 0) { erro("no se puede leer %s", D.disco); return false; }
    if (le32(D.cab) != CAB_ASSIN) { erro("%s no tiene la cabecera de arranque de SaguiOS en el LBA 1", D.disco); return false; }
    if (D.mbr[510] != 0x55 || D.mbr[511] != 0xAA) { erro("%s no tiene tabla de particiones MBR", D.disco); return false; }
    if (le16(D.cab + CAB_OPCOES) & OPC_CD) { erro("el disco de arranque %s es un CD (solo lectura)", D.disco); return false; }
    int r = pt_ler(D.disco, &D.tab);
    if (r < 0 || D.tab.esquema != PT_MBR) { erro("no se puede leer la tabla de particiones de %s", D.disco); return false; }
    uint32_t e2 = le32(D.cab + CAB_E2_LBA);
    for (int i = 0; i < 4; i++) {
        const pt_part_t *p = &D.tab.prim[i];
        if (p->tipo == 0xDA && p->setores && e2 >= p->inicio && e2 - p->inicio < p->setores) {
            D.p_ini = p->inicio;
            D.p_fim = p->inicio + p->setores;
            pt_nome_particao(D.disco, i + 1, D.part, sizeof D.part);
        }
    }
    if (!D.p_fim) { erro("en %s no hay una partición de SaguiOS (0xDA) con la etapa 2", D.disco); return false; }
    if (D.p_ini > 1) { erro("la partición de SaguiOS de %s no empieza en el LBA 1 (la cabecera queda fuera): no se toca", D.disco); return false; }
    static const int partes[3] = { CAB_E2_LBA, CAB_K_LBA, CAB_R_LBA };
    for (int k = 0; k < 3; k++) {
        uint32_t ini = le32(D.cab + partes[k]), n = le32(D.cab + partes[k] + 4);
        if (!n || ini < 2 || ini >= D.p_fim || n > D.p_fim - ini) {
            erro("la cabecera de %s es incoherente (una parte fuera de %s)", D.disco, D.part);
            return false;
        }
    }
    return true;
}

static bool reservar(void)
{
    int r = blocos_reservar(D.disco, DBLOCO_CONF_ARRANQUE);
    if (r == ERRO_OCUPADO) r = blocos_reservar(D.disco, DBLOCO_CONF_ARRANQUE | DBLOCO_CONF_MONTADO | DBLOCO_CONF_SAGUI);
    if (r == ERRO_OCUPADO && D.gpt) {
        erro("el kernel que corre no deja escribir en %s (GPT) con particiones montadas: es de antes de D620. Hace falta "
             "arrancar una vez un kernel nuevo; sin nada montado de %s (el modo rescate: M al arrancar y «4») sí se puede",
             D.disco, D.disco);
        return false;
    }
    if (r < 0) { erro("no se puede reservar %s: %s", D.disco, nome_erro(r)); return false; }
    D.reservado = true;
    return true;
}

static void soltar(void)
{
    if (D.reservado) blocos_liberar(D.disco);
    D.reservado = false;
}

/* Escribe y relee para comparar. Solo dentro de la partición de SaguiOS (o la cabecera) y nunca el LBA 0. */
static bool escrever_conferido(uint32_t lba, uint32_t n, const uint8_t *dados)
{
    if (!n || lba < 1 || ((lba < D.p_ini || lba >= D.p_fim || n > D.p_fim - lba) && !(lba == D.cab_lba && n == 1))) {
        erro("escritura fuera de %s rechazada (sectores %u-%u)", D.part, lba, lba + n - 1);
        return false;
    }
    uint8_t *volta = aloca(DBLOCO_MAX_SETORES * 512);
    if (!volta) { erro("sin memoria"); return false; }
    for (uint32_t f = 0; f < n;) {
        uint32_t q = n - f < DBLOCO_MAX_SETORES ? n - f : DBLOCO_MAX_SETORES;
        int r = blocos_escrever(D.disco, lba + f, q, dados + f * 512);
        if (r == ERRO_OCUPADO) {
            libera(volta);
            erro("el kernel que corre no deja escribir en %s con particiones de %s montadas", D.part, D.disco);
            return false;
        }
        if (r < 0 || blocos_ler(D.disco, lba + f, q, volta) < 0 || memcmp(volta, dados + f * 512, q * 512) != 0) {
            libera(volta);
            erro("no se ha podido escribir %s en los sectores %u-%u (%s)", D.disco, lba + f, lba + f + q - 1,
                 r < 0 ? nome_erro(r) : "lo releído no es lo escrito");
            return false;
        }
        f += q;
    }
    libera(volta);
    return true;
}

/* ------------------------------------------------------------------ el fichero de origen */

static struct {
    const char *caminho;
    bool        zona;            /* extracto (SGZONA1); si no, una imagen .img */
    uint8_t    *dados;           /* extracto: los datos de las piezas */
    uint32_t    np;
    tramo_t     p[Z_MAX_PECAS];
    uint32_t    desl[Z_MAX_PECAS];   /* en sectores, dentro de dados */
    int         fd;              /* imagen */
    char        nota[Z_NOTA_TAM + 1];
    uint8_t     sha[32];
} F;

static uint8_t *ler_tudo(const char *caminho, uint32_t *n, uint32_t max)
{
    int fd = abrir(caminho, ABRIR_LER);
    if (fd < 0) { erro("no se puede abrir %s: %s", caminho, nome_erro(fd)); return NULL; }
    uint32_t cap = 1024 * 1024, k = 0;
    uint8_t *b = aloca(cap);
    for (;;) {
        if (!b) { fechar(fd); erro("sin memoria para %s", caminho); return NULL; }
        if (k == cap) {
            if (cap >= max) { fechar(fd); libera(b); erro("%s es demasiado grande (más de %u MB)", caminho, max >> 20); return NULL; }
            uint8_t *nb = aloca(cap * 2);
            if (nb) memcpy(nb, b, k);
            libera(b);
            b = nb;
            cap *= 2;
            continue;
        }
        int r = ler(fd, b + k, cap - k);
        if (r < 0) { fechar(fd); libera(b); erro("no se puede leer %s: %s", caminho, nome_erro(r)); return NULL; }
        if (!r) break;
        k += (uint32_t)r;
    }
    fechar(fd);
    *n = k;
    return b;
}

/* Abre el origen: un extracto (se lee entero y se comprueba su sha256) o una imagen (se lee a trozos). */
static bool fonte_abrir(const char *caminho)
{
    memset(&F, 0, sizeof F);
    F.caminho = caminho;
    F.fd = -1;
    uint8_t s[512];
    int fd = abrir(caminho, ABRIR_LER);
    if (fd < 0) { erro("no se puede abrir %s: %s", caminho, nome_erro(fd)); return false; }
    int r = ler(fd, s, 512);
    if (r != 512) { fechar(fd); erro("%s es demasiado corto", caminho); return false; }
    if (memcmp(s, ZONA_MAGIA, 8) != 0) {
        F.fd = fd;   /* una imagen: se lee a trozos */
        return true;
    }
    fechar(fd);
    F.zona = true;
    if (le32(s + Z_VERSAO) != ZONA_VERSAO) { erro("%s: extracto de una versión que no se entiende (%u)", caminho, le32(s + Z_VERSAO)); return false; }
    F.np = le32(s + Z_NPECAS);
    if (!F.np || F.np > Z_MAX_PECAS) { erro("%s: extracto con %u piezas", caminho, F.np); return false; }
    memcpy(F.sha, s + Z_SHA, 32);
    memcpy(F.nota, s + Z_NOTA, Z_NOTA_TAM);
    F.nota[Z_NOTA_TAM] = 0;
    uint32_t tot = 0;
    for (uint32_t i = 0; i < F.np; i++) {
        F.p[i].lba = le32(s + Z_PECAS + 8 * i);
        F.p[i].n = le32(s + Z_PECAS + 8 * i + 4);
        F.desl[i] = tot;
        if (!F.p[i].n || F.p[i].n > (512u << 20) / 512 || tot + F.p[i].n < tot) { erro("%s: pieza %u no válida", caminho, i); return false; }
        tot += F.p[i].n;
    }
    uint32_t n = 0;
    uint8_t *todo = ler_tudo(caminho, &n, 512u << 20);
    if (!todo) return false;
    if (n != 512 + tot * 512) { libera(todo); erro("%s está cortado o le sobra algo (%u bytes; tendrían que ser %u)", caminho, n, 512 + tot * 512); return false; }
    unsigned char h[32];
    sha256(todo + 512, tot * 512, h);
    if (memcmp(h, F.sha, 32) != 0) { libera(todo); erro("%s: el sha256 de los datos no es el que dice el extracto (fichero estropeado al copiarlo)", caminho); return false; }
    /* Los datos se quedan en su sitio, detrás del primer sector. */
    F.dados = todo + 512;
    return true;
}

/* Lee n sectores desde lba del origen. En el extracto, tienen que estar dentro de una pieza. */
static bool fonte_ler(uint32_t lba, uint32_t n, uint8_t *buf)
{
    if (F.zona) {
        for (uint32_t i = 0; i < F.np; i++)
            if (lba >= F.p[i].lba && lba - F.p[i].lba < F.p[i].n && n <= F.p[i].n - (lba - F.p[i].lba)) {
                memcpy(buf, F.dados + (F.desl[i] + lba - F.p[i].lba) * 512, n * 512);
                return true;
            }
        return false;
    }
    if ((uint64_t)(lba + (uint64_t)n) * 512 > LIMITE_IMG) return false;
    if (posicionar(F.fd, (int)(lba * 512), POS_INICIO) < 0) return false;
    for (uint32_t k = 0; k < n * 512;) {
        int r = ler(F.fd, buf + k, n * 512 - k > 65536 ? 65536 : n * 512 - k);
        if (r <= 0) return false;
        k += (uint32_t)r;
    }
    return true;
}

/* La tabla del origen (MBR y cadena de EBR), con el mismo esquema que pt_ler. */
typedef struct { uint8_t tipo; uint32_t ini, n; } part_t;
typedef struct { part_t prim[4]; int nlog; part_t log[PT_MAX_LOG]; uint32_t ebr[PT_MAX_LOG + 1]; int nebr; } tabela_t;

static bool tipo_ext(uint8_t t) { return t == 0x05 || t == 0x0F || t == 0x85; }

static bool fonte_tabela(const uint8_t *mbr, tabela_t *t, char *por, int max)
{
    memset(t, 0, sizeof *t);
    int x = -1;
    for (int i = 0; i < 4; i++) {
        const uint8_t *e = mbr + 446 + 16 * i;
        t->prim[i].tipo = e[4];
        t->prim[i].ini = e[4] ? le32(e + 8) : 0;
        t->prim[i].n = e[4] ? le32(e + 12) : 0;
        if (e[4] && tipo_ext(e[4])) x = i;
    }
    if (x < 0) return true;
    uint32_t ini = t->prim[x].ini, fim = ini + t->prim[x].n, rel = 0;
    uint8_t e[512];
    for (int k = 0; k <= PT_MAX_LOG; k++) {
        uint32_t ebr = ini + rel;
        if (ebr < ini || ebr >= fim) break;
        if (!fonte_ler(ebr, 1, e)) {
            formatar_texto(por, (size_t)max, F.zona ? "al extracto le falta el EBR del sector %u (¿hecho con otra herramienta?)"
                                                    : "no se puede leer el EBR del sector %u de la imagen (pasa de 2 GB: usa tools/extraer_arranque.py)", ebr);
            return false;
        }
        if (e[510] != 0x55 || e[511] != 0xAA) break;
        t->ebr[t->nebr++] = ebr;
        const uint8_t *l = e + 446, *en = e + 462;
        if (l[4] && !tipo_ext(l[4]) && t->nlog < PT_MAX_LOG) {
            part_t *p = &t->log[t->nlog++];
            p->tipo = l[4];
            p->ini = ebr + le32(l + 8);
            p->n = le32(l + 12);
        }
        if (!en[4] || !tipo_ext(en[4])) break;
        uint32_t sig = le32(en + 8);
        if (sig <= rel) break;
        rel = sig;
    }
    return true;
}

/* Compara la tabla del origen con la del disco. La de SaguiOS tiene que empezar en el mismo sitio (su
 * tamaño puede ser otro: lo que importa es que lo nuevo quepa en la del disco). */
static bool comparar_tabelas(const tabela_t *t, char *por, int max)
{
    for (int i = 0; i < 4; i++) {
        const pt_part_t *d = &D.tab.prim[i];
        const part_t *f = &t->prim[i];
        if (d->tipo != f->tipo || d->inicio != f->ini) goto distinta_p;
        if (f->tipo != 0xDA && d->setores != f->n) goto distinta_p;
        continue;
    distinta_p:
        formatar_texto(por, (size_t)max, "la partición %d es distinta: en el disco tipo 0x%02x en el sector %u con %u sectores; "
                       "en el fichero tipo 0x%02x en el %u con %u", i + 1, d->tipo, d->inicio, d->setores, f->tipo, f->ini, f->n);
        return false;
    }
    if (D.tab.nlog != t->nlog) {
        formatar_texto(por, (size_t)max, "el disco tiene %d particiones lógicas y el fichero %d", D.tab.nlog, t->nlog);
        return false;
    }
    for (int i = 0; i < t->nlog; i++) {
        const pt_part_t *d = &D.tab.log[i];
        const part_t *f = &t->log[i];
        if (d->tipo != f->tipo || d->inicio != f->ini || d->setores != f->n) {
            formatar_texto(por, (size_t)max, "la partición lógica %d es distinta: en el disco tipo 0x%02x en el sector %u con %u sectores; "
                           "en el fichero tipo 0x%02x en el %u con %u", i + 5, d->tipo, d->inicio, d->setores, f->tipo, f->ini, f->n);
            return false;
        }
    }
    return true;
}

/* ------------------------------------------------------------------ validación de las piezas */

static bool validar_kernel(const uint8_t *k, uint32_t n, uint32_t *fim_bss, char *por, int max)
{
    static const uint8_t ini[7] = { 0xFA, 0x89, 0xC6, 0x89, 0xDA, 0xFC, 0xBF };
    if (n < 64 || memcmp(k, ini, 7) != 0 || k[11] != 0xB9) {
        formatar_texto(por, (size_t)max, "el kernel no empieza como un kernel.bin de SaguiOS (kernel/arch/entrada.asm)");
        return false;
    }
    uint32_t bss = le32(k + 7), fim = le32(k + 12);
    if (bss < KERNEL_END + n || bss - (KERNEL_END + n) > 65536 || fim < bss || fim - bss > 512u * 1024 * 1024) {
        formatar_texto(por, (size_t)max, "la BSS del kernel (0x%x-0x%x) no cuadra con su tamaño (%u bytes): ¿cortado?", bss, fim, n);
        return false;
    }
    *fim_bss = fim;
    return true;
}

/* Una pieza leída del origen o del disco, con su sitio. */
typedef struct {
    uint8_t *b;        /* sectores enteros (con ceros al final) */
    uint32_t lba, set, bytes;
} peca_t;

static bool ler_peca_fonte(peca_t *p, uint32_t lba, uint32_t set, uint32_t bytes, const char *nome)
{
    p->lba = lba; p->set = set; p->bytes = bytes;
    if (!set || set > (512u << 20) / 512 || setores(bytes) > set) { erro("%s: el %s de la cabecera del fichero no es válido", F.caminho, nome); return false; }
    p->b = aloca(set * 512);
    if (!p->b) { erro("sin memoria para el %s", nome); return false; }
    if (!fonte_ler(lba, set, p->b)) { erro("%s: no se puede leer el %s (sectores %u-%u)", F.caminho, nome, lba, lba + set - 1); return false; }
    return true;
}

/* ------------------------------------------------------------------ sitio libre */

static int tramos_ranura(tramo_t *u, int n, const uint8_t *r)
{
    if (le32(r) != PR_ASSIN || r[R_ONDE] != 0 || r[R_NK] < 1 || r[R_NK] > MAX_TRAMOS || r[R_NR] > MAX_TRAMOS) return n;
    for (int i = 0; i < r[R_NK] + r[R_NR] && n < MAX_USADOS; i++) {
        const uint8_t *t = r + R_TRAMOS + 8 * (i < r[R_NK] ? i : MAX_TRAMOS + i - r[R_NK]);
        u[n++] = (tramo_t){ le32(t), le32(t + 4) };
    }
    return n;
}

/* Lo ocupado según la cabecera actual: MBR y cabecera, etapa 2, kernel y ramdisk, y las dos ranuras de
 * D392 (aunque la cabecera nueva las deja a cero, hasta escribirla siguen valiendo). */
static int usados(tramo_t *u)
{
    int n = 0;
    u[n++] = (tramo_t){ 0, 2 };
    if (D.cab_lba > 1) u[n++] = (tramo_t){ D.cab_lba, 1 };   /* D620: la cabecera, en la partición (GPT) */
    u[n++] = (tramo_t){ le32(D.cab + CAB_E2_LBA), le32(D.cab + CAB_E2_SET) };
    u[n++] = (tramo_t){ le32(D.cab + CAB_K_LBA), le32(D.cab + CAB_K_SET) };
    u[n++] = (tramo_t){ le32(D.cab + CAB_R_LBA), le32(D.cab + CAB_R_SET) };
    n = tramos_ranura(u, n, D.cab + PR);
    n = tramos_ranura(u, n, D.cab + PB);
    return n;
}

static bool livre(uint32_t ini, uint32_t n, const tramo_t *u, int nu)
{
    if (ini < D.p_ini || ini < 2 || ini >= D.p_fim || n > D.p_fim - ini) return false;
    for (int i = 0; i < nu; i++)
        if (u[i].n && ini < u[i].lba + u[i].n && u[i].lba < ini + n) return false;
    return true;
}

/* El primer hueco de n sectores (alineado a 8) fuera de lo usado y que acabe antes de «teto». */
static uint32_t achar_livre(uint32_t n, const tramo_t *u, int nu, uint32_t teto)
{
    uint32_t melhor = 0;
    for (int i = -1; i < nu; i++) {
        uint32_t c = i < 0 ? D.p_ini : u[i].lba + u[i].n;
        c = (c + 7) & ~7u;
        if (livre(c, n, u, nu) && c + n <= teto && (!melhor || c < melhor)) melhor = c;
    }
    return melhor;
}

static uint32_t maior_livre(const tramo_t *u, int nu)
{
    uint32_t mx = 0;
    for (int i = -1; i < nu; i++) {
        uint32_t c = i < 0 ? D.p_ini : u[i].lba + u[i].n;
        if (c < 2) c = 2;
        if (c >= D.p_fim) continue;
        bool dentro = false;
        uint32_t fim = D.p_fim;
        for (int k = 0; k < nu; k++) {
            if (u[k].n && c >= u[k].lba && c < u[k].lba + u[k].n) dentro = true;
            if (u[k].lba >= c && u[k].lba < fim) fim = u[k].lba;
        }
        if (!dentro && fim - c > mx) mx = fim - c;
    }
    return mx;
}

/* ------------------------------------------------------------------ la copia de la zona actual */

/* Dónde se guarda la copia: CARPETA/actualizar-arranque, con CARPETA = /home si es una partición de
 * un disco (no la RAM) montada con escritura y, si no, la de SAGUI-CONF. */
static bool montado_em_disco(const char *ponto)
{
    info_montagem_t m[24];
    int n = info_sistema(INFO_MONTAGENS, m, 24);
    bool rw = false, achou = false;
    for (int i = 0; i < n; i++)
        if (compara_texto(m[i].ponto, ponto) == 0) { achou = true; rw = !(m[i].opcoes & MONTAR_SO_LEITURA); }
    if (!achou || !rw) return false;
    info_disco_t d;
    for (int i = 0; listar_discos(i, &d) == 1; i++)
        if (d.particao && !(d.flags & DISCO_CD) && compara_texto(d.ponto, ponto) == 0) return true;
    return false;
}

/* D617: la raíz es un ext con escritura de un disco (instalado con todo en «/»): /home, sin montaje propio, está en él. */
static bool raiz_em_disco(void)
{
    info_montagem_t m[24];
    int n = info_sistema(INFO_MONTAGENS, m, 24);
    for (int i = 0; i < n; i++)
        if (compara_texto(m[i].ponto, "/") == 0)
            return comeca_com(m[i].tipo, "ext") && !(m[i].opcoes & MONTAR_SO_LEITURA) && !comeca_com(m[i].dispositivo, "ram") &&
                   !comeca_com(m[i].dispositivo, "rz") && montado_em_disco("/");
    return false;
}

static bool pasta_copia(const char *pedida, char *saida, int max, bool criar)
{
    char base[64] = "";
    if (pedida) copia_texto(base, pedida, sizeof base);
    else if (montado_em_disco("/home")) copia_texto(base, "/home", sizeof base);
    else if (raiz_em_disco()) copia_texto(base, "/home", sizeof base);   /* D617: /home dentro de la raíz */
    else {
        info_disco_t d;
        for (int i = 0; listar_discos(i, &d) == 1; i++)
            if (d.particao && compara_texto(d.rotulo, "SAGUI-CONF") == 0 && d.ponto[0] && montado_em_disco(d.ponto)) {
                copia_texto(base, d.ponto, sizeof base);
                break;
            }
    }
    if (!base[0]) return false;
    formatar_texto(saida, (size_t)max, "%s/%s", base, COPIA_PASTA);
    if (criar) {
        criar_pasta(saida);
        mudar_permisos(saida, 0700);
    }
    return true;
}

static bool gravar_arquivo(const char *caminho, const uint8_t *a, uint32_t na, const uint8_t *b, uint32_t nb)
{
    int fd = abrir(caminho, ABRIR_ESCREVER | ABRIR_CRIAR | ABRIR_TRUNCAR);
    if (fd < 0) { erro("no se puede crear %s: %s", caminho, nome_erro(fd)); return false; }
    const uint8_t *p[2] = { a, b };
    uint32_t n[2] = { na, nb };
    for (int j = 0; j < 2; j++)
        for (uint32_t k = 0; k < n[j];) {
            int r = escrever(fd, p[j] + k, n[j] - k > 65536 ? 65536 : n[j] - k);
            if (r <= 0) { fechar(fd); erro("no se puede escribir %s: %s", caminho, nome_erro(r)); return false; }
            k += (uint32_t)r;
        }
    int s = sincronizar(fd);
    fechar(fd);
    if (s < 0) { erro("no se puede grabar %s en el disco: %s", caminho, nome_erro(s)); return false; }
    return true;
}

/* La zona de arranque del disco como extracto: MBR y cabecera, etapa 2, kernel, ramdisk y los EBR.
 * Se escribe en CAMINHO.nuevo y se relee entera (sha256) antes de darla por buena. */
static bool guardar_copia(const char *pasta, char *nova, int max)
{
    tramo_t pc[Z_MAX_PECAS];
    uint32_t np = 0;
    pc[np++] = (tramo_t){ 0, 2 };
    pc[np++] = (tramo_t){ le32(D.cab + CAB_E2_LBA), le32(D.cab + CAB_E2_SET) };
    pc[np++] = (tramo_t){ le32(D.cab + CAB_K_LBA), le32(D.cab + CAB_K_SET) };
    pc[np++] = (tramo_t){ le32(D.cab + CAB_R_LBA), le32(D.cab + CAB_R_SET) };
    for (int i = 0; i < D.tab.nlog && np < Z_MAX_PECAS; i++) pc[np++] = (tramo_t){ D.tab.log[i].ebr, 1 };
    /* la extendida sin lógicas tiene su EBR igual: se guarda el primero */
    int x = pt_extendida(&D.tab);
    if (x >= 0 && !D.tab.nlog && np < Z_MAX_PECAS) pc[np++] = (tramo_t){ D.tab.prim[x].inicio, 1 };
    uint32_t tot = 0;
    for (uint32_t i = 0; i < np; i++) tot += pc[i].n;
    uint8_t *d = aloca(tot * 512);
    if (!d) { erro("sin memoria para la copia (%u KB)", tot / 2); return false; }
    uint32_t k = 0;
    for (uint32_t i = 0; i < np; i++) {
        if (blocos_ler(D.disco, pc[i].lba, pc[i].n, d + k * 512) < 0) { libera(d); erro("no se puede leer %s (sectores %u-%u) para la copia", D.disco, pc[i].lba, pc[i].lba + pc[i].n - 1); return false; }
        k += pc[i].n;
    }
    /* la cabecera y el MBR, los que se leyeron al empezar (los que se comparan antes de escribir). D620: en un disco
     * GPT la cabecera va como «LBA 1» de la copia (en el disco está en D.cab_lba; el LBA 1 es la cabecera de la GPT,
     * que no se guarda ni se escribe nunca): la copia se lee igual que un extracto de una imagen. */
    memcpy(d, D.mbr, 512);
    memcpy(d + 512, D.cab, 512);
    uint8_t s[512];
    memset(s, 0, sizeof s);
    memcpy(s, ZONA_MAGIA, 8);
    po32(s + Z_VERSAO, ZONA_VERSAO);
    po32(s + Z_NPECAS, np);
    po32(s + Z_SET_IMG, D.p_fim);
    sha256(d, tot * 512, s + Z_SHA);
    data_t dt;
    memset(&dt, 0, sizeof dt);
    ler_data(&dt);
    formatar_texto((char *)s + Z_NOTA, Z_NOTA_TAM, "copia de %s del %04u-%02u-%02u %02u:%02u", D.disco, dt.ano, dt.mes, dt.dia, dt.hora, dt.minuto);
    for (uint32_t i = 0; i < np; i++) { po32(s + Z_PECAS + 8 * i, pc[i].lba); po32(s + Z_PECAS + 8 * i + 4, pc[i].n); }
    formatar_texto(nova, (size_t)max, "%s/%s.nuevo", pasta, COPIA_NOME);
    bool ok = gravar_arquivo(nova, s, 512, d, tot * 512);
    libera(d);
    if (!ok) return false;
    /* releída entera */
    uint32_t n = 0;
    uint8_t *v = ler_tudo(nova, &n, 512u << 20);
    unsigned char h[32];
    if (v && n == 512 + tot * 512) sha256(v + 512, tot * 512, h);
    bool bem = v && n == 512 + tot * 512 && memcmp(h, s + Z_SHA, 32) == 0;
    if (v) libera(v);
    if (!bem) { apagar(nova); erro("la copia %s releída no es la que se escribió: no se toca nada", nova); return false; }
    mudar_permisos(nova, 0600);
    return true;
}

/* Tras escribir bien: la copia nueva pasa a ser «anterior» y la de antes, «anterior-2». */
static void rodar_copias(const char *pasta, const char *nova)
{
    char c1[96], c2[96];
    formatar_texto(c1, sizeof c1, "%s/%s", pasta, COPIA_NOME);
    formatar_texto(c2, sizeof c2, "%s/%s", pasta, COPIA_NOME2);
    apagar(c2);
    renomear(c1, c2);
    int r = renomear(nova, c1);
    if (r < 0) erro("no se puede renombrar %s a %s: %s (la copia de la zona de antes está en %s)", nova, c1, nome_erro(r), nova);
}

static void anotar_historial(const char *pasta, const char *linha)
{
    char c[96];
    formatar_texto(c, sizeof c, "%s/%s", pasta, HISTORIAL);
    int fd = abrir(c, ABRIR_ESCREVER | ABRIR_CRIAR | ABRIR_ACRESCENTAR);
    if (fd < 0) return;
    escrever(fd, linha, (unsigned)tam_texto(linha));
    escrever(fd, "\n", 1);
    sincronizar(fd);
    fechar(fd);
}

/* ------------------------------------------------------------------ la cabecera nueva */

enum { OPC_IMAGEM, OPC_DISCO, OPC_FICHEIRO };

/* Copia de «de» a «para» los bytes [a, b). */
static void copiar_bytes(uint8_t *para, const uint8_t *de, int a, int b) { memcpy(para + a, de + a, (size_t)(b - a)); }

/* La cabecera nueva: lo de la imagen (o del disco, o todo el fichero) salvo dónde va cada pieza. */
static void compor_cabecalho(uint8_t *n, const uint8_t *img, int modo)
{
    memset(n, 0, 512);
    if (modo == OPC_DISCO) memcpy(n, D.cab, 256);
    else memcpy(n, img, 256);
    if (modo == OPC_IMAGEM) {
        /* lo propio de esta instalación, del disco */
        copiar_bytes(n, D.cab, 128, 132);    /* CAB_RES_LARG/ALT: «pantalla --guardar» */
        copiar_bytes(n, D.cab, 136, 140);    /* CAB_SIS_SETORES: las particiones del sistema de ESTE disco */
        copiar_bytes(n, D.cab, 144, 156);    /* CAB_ID_INSTALACAO: la raíz instalada lleva el mismo (D379) */
        copiar_bytes(n, D.cab, 163, 164);    /* CAB_RAIZ_OPC: un disco instalado monta su raíz con escritura */
        copiar_bytes(n, D.cab, 192, 256);    /* CAB_KCONF: lo que guardó «kconfig» */
        uint16_t o = (uint16_t)((le16(img + CAB_OPCOES) & ~OPC_LOCAIS) | (le16(D.cab + CAB_OPCOES) & OPC_LOCAIS));
        po16(n + CAB_OPCOES, o);
    } else if (modo == OPC_FICHEIRO) {
        copiar_bytes(n, D.cab, 144, 156);    /* (ya es el mismo: se comprobó) */
    }
    po16(n + CAB_OPCOES, (uint16_t)(le16(n + CAB_OPCOES) & ~OPC_CD));
    /* la disposición la pone quien llama (CAB_E2_LBA..CAB_R_SOMA) */
}

/* ------------------------------------------------------------------ órdenes */

typedef struct {
    bool si, reiniciar, sin_ramdisk, comprobar, tabla_distinta, sin_version;
    int  modo;
    const char *copia;
} pedido_t;

static bool confirmar(void)
{
    imprimir("¿Escribir la zona de arranque nueva en %s? Escribe «si» para seguir: ", D.disco);
    char l[16];
    int r = ler_linha(ENTRADA, l, sizeof l);
    if (r < 0) { imprimir("\n"); erro("sin respuesta (para no preguntar, --si): no se ha escrito nada"); return false; }
    for (int i = 0; l[i]; i++) if (l[i] == '\n' || l[i] == '\r') l[i] = 0;
    if (compara_texto(l, "si") != 0 && compara_texto(l, "sí") != 0 && compara_texto(l, "s") != 0) {
        imprimir("No se ha escrito nada.\n");
        return false;
    }
    return true;
}

static void liberar_pecas(peca_t *p, int n) { for (int i = 0; i < n; i++) if (p[i].b) { libera(p[i].b); p[i].b = NULL; } }

/* Lee las piezas del origen según su cabecera y las comprueba. */
static bool ler_pecas(const uint8_t *ic, peca_t *e2, peca_t *k, peca_t *r, bool com_r, char *kver, int kmax)
{
    char por[200];
    if (le32(ic) != CAB_ASSIN || le16(ic + 4) != 1) return erro("%s: el LBA 1 no es una cabecera de arranque de SaguiOS", F.caminho), false;
    if (le16(ic + CAB_OPCOES) & OPC_CD) return erro("%s es una imagen de CD (OPC_CD): no vale para un disco", F.caminho), false;
    uint32_t e2s = le32(ic + CAB_E2_SET);
    if (!e2s || e2s > E2_MAX_SET) return erro("%s: la etapa 2 mide %u sectores (como mucho %u)", F.caminho, e2s, E2_MAX_SET), false;
    if (!ler_peca_fonte(e2, le32(ic + CAB_E2_LBA), e2s, e2s * 512, "etapa 2")) return false;
    if (e2->b[0] != 0xEB || le32(e2->b + 2) != E2_MARCA) return erro("%s: la etapa 2 no lleva la marca SGE2 (boot/estagio2.asm, D392)", F.caminho), false;
    if (!ler_peca_fonte(k, le32(ic + CAB_K_LBA), le32(ic + CAB_K_SET), le32(ic + CAB_K_BYTES), "kernel")) return false;
    uint32_t fim_bss = 0;
    if (!validar_kernel(k->b, k->bytes, &fim_bss, por, sizeof por)) return erro("%s: %s", F.caminho, por), false;
    if (soma(k->b, k->bytes) != le32(ic + CAB_K_SOMA)) return erro("%s: el kernel no suma lo que dice su cabecera (fichero estropeado)", F.caminho), false;
    if (le32(ic + CAB_K_ENDER) != KERNEL_END || le32(ic + CAB_K_ENTR) < KERNEL_END || le32(ic + CAB_K_ENTR) >= KERNEL_END + k->bytes)
        return erro("%s: la dirección de carga o de entrada del kernel no es la de SaguiOS", F.caminho), false;
    if (le32(ic + CAB_R_ENDER) < fim_bss) return erro("%s: el ramdisk iría encima de la BSS del kernel nuevo", F.caminho), false;
    versao_kernel(k->b, k->bytes, kver, kmax);
    if (com_r) {
        if (!ler_peca_fonte(r, le32(ic + CAB_R_LBA), le32(ic + CAB_R_SET), le32(ic + CAB_R_BYTES), "ramdisk")) return false;
        if (r->bytes < 32 || memcmp(r->b, "SGFS", 4) != 0 || le32(r->b + 20) != r->bytes)
            return erro("%s: el ramdisk no es un SGFS entero (mksgfs.py)", F.caminho), false;
        if (soma(r->b, r->bytes) != le32(ic + CAB_R_SOMA)) return erro("%s: el ramdisk no suma lo que dice su cabecera (fichero estropeado)", F.caminho), false;
    }
    return true;
}

static void mostrar_diferencias(const uint8_t *n)
{
    static const struct { int ini, fim; const char *nome; } campos[] = {
        { 6, 8, "opciones (CAB_OPCOES)" }, { 64, 128, "autoprueba o programa inicial (CAB_TESTE)" },
        { 128, 132, "resolución guardada" }, { 132, 136, "profundidad, frecuencia, motor 3D y 2D por la GPU (132-135)" },
        { 136, 140, "sectores del sistema" }, { 140, 144, "fallos simulados y opciones del disco (140-143)" },
        { 144, 156, "identificador de la instalación" }, { 156, 163, "mandos, NE2000, memoria, swap y usuarios (156-162)" },
        { 163, 164, "modo de la raíz" }, { 164, 192, "terminal, aceleración, CPU y GPU (164-191)" }, { 192, 256, "kconfig" },
        { 256, 512, "ranuras del kernel de prueba y del último bueno (D392): quedan vacías" },
    };
    for (unsigned i = 0; i < sizeof campos / sizeof campos[0]; i++)
        if (memcmp(n + campos[i].ini, D.cab + campos[i].ini, (size_t)(campos[i].fim - campos[i].ini)) != 0)
            imprimir("  cambia: %s\n", campos[i].nome);
}

static int cmd_actualizar(const char *caminho, const pedido_t *o, bool volver, const char *pasta)
{
    char por[240], kver[32] = "", rver[64] = "";
    if (!fonte_abrir(caminho)) return 1;
    uint8_t mbr[512], ic[512];
    if (!fonte_ler(0, 1, mbr) || !fonte_ler(1, 1, ic)) return erro("%s: no se pueden leer el MBR y la cabecera (LBA 0 y 1)", caminho);
    if (mbr[510] != 0x55 || mbr[511] != 0xAA) return erro("%s: no tiene tabla de particiones MBR (¿es una imagen de SaguiOS?)", caminho);
    /* 1. La tabla de particiones. */
    tabela_t t;
    if (!fonte_tabela(mbr, &t, por, sizeof por)) return erro("%s", por);
    /* D620: en un disco GPT la tabla del fichero (MBR) no tiene que ver con la del disco: no se compara (solo
     * cambia lo de dentro de la partición de SaguiOS y la cabecera). */
    bool tabla_igual = D.gpt || comparar_tabelas(&t, por, sizeof por);
    if (!tabla_igual && !o->tabla_distinta)
        return erro("la tabla de particiones del fichero no es la del disco %s: %s. No se ha escrito nada "
                    "(la zona nueva tiene que ser de una imagen con las mismas particiones; con --tabla-distinta se "
                    "acepta igual, sin tocar las demás particiones)", D.disco, por);
    if (!tabla_igual) imprimir("AVISO: %s (--tabla-distinta: se sigue; las demás particiones no se tocan)\n", por);
    if (volver && memcmp(ic + 144, D.cab + 144, 12) != 0)
        return erro("la copia %s es de otra instalación (otro identificador en la cabecera): no se usa", caminho);
    /* 2. Las piezas. */
    peca_t p[3];
    memset(p, 0, sizeof p);
    bool com_r = !o->sin_ramdisk;
    bool nova_e2 = com_r && !D.gpt;   /* D620: en GPT la etapa 2 no se usa: se conserva la del disco */
    if (!ler_pecas(ic, &p[0], &p[1], &p[2], com_r, kver, sizeof kver)) { liberar_pecas(p, 3); return 1; }
    /* 3. La versión: la raíz del sistema (live o instalada) solo la monta un kernel de su versión. */
    bool tem_raiz = primeira_linha("/sistema/raiz/versao", rver, sizeof rver);
    if (tem_raiz && !o->sin_version) {
        if (!kver[0]) { liberar_pecas(p, 3); return erro("no se encuentra la versión del kernel nuevo; la raíz es %s. Si estás seguro, --sin-comprobar-version", rver); }
        if (compara_texto(kver, rver) != 0) {
            liberar_pecas(p, 3);
            return erro("el kernel nuevo es %s y la raíz del sistema es %s: no la montaría y arrancaría en el modo rescate "
                        "(sin sshd). Graba la imagen entera, o actualiza también la raíz. No se ha escrito nada", kver, rver);
        }
    }
    /* 4. Dónde va cada pieza: en sitio libre de la partición del disco. */
    tramo_t u[MAX_USADOS + 3];
    int nu = usados(u);
    uint32_t l_e2 = le32(D.cab + CAB_E2_LBA), s_e2 = le32(D.cab + CAB_E2_SET);
    uint32_t l_r = le32(D.cab + CAB_R_LBA), s_r = le32(D.cab + CAB_R_SET);
    uint32_t l_k = 0, s_k = p[1].set;
    if (nova_e2) {
        s_e2 = p[0].set;
        l_e2 = achar_livre(s_e2, u, nu, E2_LBA_MAX);
        if (l_e2) u[nu++] = (tramo_t){ l_e2, s_e2 };
    }
    if (nova_e2 && !l_e2) {
        liberar_pecas(p, 3);
        return erro("no hay %u sectores libres seguidos para la etapa 2 en los primeros 8 MB de %s", s_e2, D.part);
    }
    l_k = achar_livre(s_k, u, nu, 0xFFFFFFFFu);
    if (l_k) u[nu++] = (tramo_t){ l_k, s_k };
    if (l_k && com_r) {
        s_r = p[2].set;
        l_r = achar_livre(s_r, u, nu, 0xFFFFFFFFu);
        if (l_r) u[nu++] = (tramo_t){ l_r, s_r };
    }
    if (!l_k || !l_r) {
        tramo_t u0[MAX_USADOS];
        int n0 = usados(u0);
        liberar_pecas(p, 3);
        return erro("%s (%u KB) no tiene sitio libre para la zona nueva sin pisar la que arranca ahora: hacen falta %u sectores "
                    "(%s) y el hueco mayor es de %u. No se ha escrito nada", D.part, (D.p_fim - D.p_ini) / 2,
                    (com_r ? (nova_e2 ? p[0].set : 0) + p[2].set : 0) + p[1].set,
                    nova_e2 ? "etapa 2, kernel y ramdisk" : com_r ? "kernel y ramdisk" : "kernel", maior_livre(u0, n0));
    }
    /* 5. La cabecera nueva. */
    uint8_t nc[512];
    compor_cabecalho(nc, ic, volver ? OPC_FICHEIRO : o->modo);
    po32(nc + CAB_E2_LBA, l_e2);
    po32(nc + CAB_E2_SET, s_e2);
    po32(nc + CAB_K_LBA, l_k);
    po32(nc + CAB_K_SET, s_k);
    po32(nc + CAB_K_BYTES, p[1].bytes);
    po32(nc + CAB_K_ENDER, KERNEL_END);
    po32(nc + CAB_K_ENTR, le32(ic + CAB_K_ENTR));
    po32(nc + CAB_K_SOMA, le32(ic + CAB_K_SOMA));
    po32(nc + CAB_R_LBA, l_r);
    po32(nc + CAB_R_SET, s_r);
    po32(nc + CAB_R_BYTES, com_r ? p[2].bytes : le32(D.cab + CAB_R_BYTES));
    po32(nc + CAB_R_ENDER, le32(ic + CAB_R_ENDER));   /* detrás de la BSS del kernel NUEVO */
    po32(nc + CAB_R_SOMA, com_r ? le32(ic + CAB_R_SOMA) : le32(D.cab + CAB_R_SOMA));
    uint32_t fim = l_e2 + s_e2;
    if (l_k + s_k > fim) fim = l_k + s_k;
    if (l_r + s_r > fim) fim = l_r + s_r;
    po32(nc + CAB_IMG_SET, fim);
    /* 6. Qué se va a hacer. */
    char hk[2 * SHA256_TAM + 1];
    sha256_texto(p[1].b, p[1].bytes, hk);
    imprimir("Disco de arranque: %s, partición de SaguiOS %s (sectores %u-%u, %u KB)%s\n", D.disco, D.part, D.p_ini, D.p_fim - 1,
             (D.p_fim - D.p_ini) / 2, D.reconhecido ? "" : " [el kernel no la reconoce: ¿cambiada sin reiniciar?]");
    imprimir("Origen: %s (%s)%s%s\n", caminho, F.zona ? "extracto" : "imagen", F.nota[0] ? ", " : "", F.nota);
    if (D.gpt)
        imprimir("Tabla de particiones: GPT (D620: cabecera en el sector %u; no se compara con la del fichero ni cambia); %s\n",
                 D.cab_lba, com_r ? "kernel y ramdisk nuevos (la etapa 2 no se usa en GPT: se conserva)" : "solo el kernel (--sin-ramdisk)");
    else
        imprimir("Tabla de particiones: %s; %s\n", tabla_igual ? "la misma" : "DISTINTA", com_r ? "etapa 2, kernel y ramdisk nuevos" : "solo el kernel (--sin-ramdisk)");
    imprimir("Kernel nuevo: %s, %u bytes, sha256 %s\n", kver[0] ? kver : "(versión desconocida)", p[1].bytes, hk);
    if (tem_raiz) imprimir("Raíz del sistema: %s%s\n", rver, o->sin_version ? " (sin comprobar: --sin-comprobar-version)" : "");
    if (nova_e2) imprimir("  etapa 2 -> LBA %u (%u sectores; ahora en el %u)\n", l_e2, s_e2, le32(D.cab + CAB_E2_LBA));
    imprimir("  kernel  -> LBA %u (%u sectores; ahora en el %u)\n", l_k, s_k, le32(D.cab + CAB_K_LBA));
    if (com_r) imprimir("  ramdisk -> LBA %u (%u sectores, %u bytes; ahora en el %u)\n", l_r, s_r, p[2].bytes, le32(D.cab + CAB_R_LBA));
    mostrar_diferencias(nc);
    if (!D.gpt && memcmp(mbr, D.mbr, 440) != 0) imprimir("AVISO: el código del MBR (etapa 1) del fichero no es el del disco; el del disco no se cambia\n");
    if (D.arr_ok && D.arr.firmware) imprimir("Este arranque es por UEFI: el cargador lee el kernel del disco cuando no es el de la ESP (D270)\n");
    if (o->comprobar) {
        liberar_pecas(p, 3);
        imprimir("Comprobación correcta: no se ha escrito nada (--comprobar).\n");
        return 0;
    }
    if (!D.reconhecido)
        imprimir("AVISO: la cabecera del disco no es con la que arrancó este sistema (¿ya se cambió sin reiniciar?): la copia "
                 "para --volver será la de ahora; la de antes sigue en %s/%s\n", pasta, COPIA_NOME2);
    if (!o->si && !confirmar()) { liberar_pecas(p, 3); return 1; }
    /* 7. La copia de la zona actual (para --volver). */
    char nova[128];
    if (!guardar_copia(pasta, nova, sizeof nova)) { liberar_pecas(p, 3); return 1; }
    imprimir("Copia de la zona de arranque actual: %s\n", nova);
    /* 8. Las piezas en su sitio libre, releídas; la cabecera la última, en un sector. */
    if (!reservar()) { apagar(nova); liberar_pecas(p, 3); return 1; }
    uint8_t agora[512];
    bool ok = (!nova_e2 || escrever_conferido(l_e2, s_e2, p[0].b)) && escrever_conferido(l_k, s_k, p[1].b) &&
              (!com_r || escrever_conferido(l_r, s_r, p[2].b));
    if (ok && (blocos_ler(D.disco, D.cab_lba, 1, agora) < 0 || memcmp(agora, D.cab, 512) != 0)) {
        erro("la cabecera de %s ha cambiado mientras tanto: no se toca (repite la orden)", D.disco);
        ok = false;
    }
    if (!ok) {
        soltar();
        apagar(nova);
        liberar_pecas(p, 3);
        return erro("no se ha cambiado la cabecera: el disco arranca como antes");
    }
    if (!escrever_conferido(D.cab_lba, 1, nc)) {
        soltar();
        liberar_pecas(p, 3);
        return erro("¡la cabecera de arranque no se ha podido escribir! NO REINICIES: vuelve a intentarlo, o "
                    "«actualizar-arranque --volver --copia %s»", pasta);
    }
    soltar();
    desmontar("*");   /* lo pendiente de la caché, a los discos (como «sync») */
    /* 9. Releído desde el disco: la cabecera y las sumas de lo que apunta. */
    uint8_t rc[512];
    bool bem = blocos_ler(D.disco, D.cab_lba, 1, rc) == 0 && memcmp(rc, nc, 512) == 0;
    static const int partes[3] = { CAB_E2_LBA, CAB_K_LBA, CAB_R_LBA };
    for (int i = 0; i < 3 && bem; i++) {
        uint32_t n = le32(rc + partes[i] + 4);
        uint8_t *v = aloca(n * 512);
        bem = v && blocos_ler(D.disco, le32(rc + partes[i]), n, v) == 0;
        if (bem && i == 1) bem = soma(v, le32(rc + CAB_K_BYTES)) == le32(rc + CAB_K_SOMA);
        if (bem && i == 2) bem = soma(v, le32(rc + CAB_R_BYTES)) == le32(rc + CAB_R_SOMA);
        if (bem && i == 0) bem = le32(v + 2) == E2_MARCA;
        if (v) libera(v);
    }
    liberar_pecas(p, 3);
    if (!bem) return erro("¡lo releído de %s no cuadra! NO REINICIES: «actualizar-arranque --volver --copia %s»", D.disco, pasta);
    rodar_copias(pasta, nova);
    data_t dt;
    memset(&dt, 0, sizeof dt);
    ler_data(&dt);
    char linha[300];
    formatar_texto(linha, sizeof linha, "%04u-%02u-%02u %02u:%02u %s %s: kernel %s sha256 %s (%s)%s", dt.ano, dt.mes, dt.dia, dt.hora,
                   dt.minuto, volver ? "volver" : "actualizar", D.disco, kver[0] ? kver : "?", hk, F.nota[0] ? F.nota : caminho,
                   com_r ? "" : " solo kernel");
    anotar_historial(pasta, linha);
    registrar("actualizar-arranque: %s", linha);
    imprimir("Hecho: la cabecera de %s apunta a la zona nueva (releída y comprobada). La de antes queda en %s/%s.\n"
             "Se usa desde el siguiente arranque; para volver: «actualizar-arranque --volver».\n", D.disco, pasta, COPIA_NOME);
    if (o->reiniciar) {
        imprimir("Reiniciando...\n");
        dormir(1500);   /* que la salida llegue por SSH antes del corte */
        reiniciar();
        dormir(60000);
    }
    return 0;
}

static int cmd_estado(const char *pasta_pedida)
{
    imprimir("Disco de arranque: %s, partición de SaguiOS %s (sectores %u-%u, %u KB)\n", D.disco, D.part, D.p_ini, D.p_fim - 1,
             (D.p_fim - D.p_ini) / 2);
    if (D.gpt) imprimir("Disco GPT (D620): la cabecera de arranque está en el sector %u (el primero de %s)\n", D.cab_lba, D.part);
    imprimir("Este arranque: %s\n", D.reconhecido ? "con la cabecera que hay ahora en el disco" :
             "con OTRA cabecera (se cambió y aún no se ha reiniciado, o no se sabe)");
    imprimir("  etapa 2 LBA %u (%u sectores), kernel LBA %u (%u sectores), ramdisk LBA %u (%u sectores)\n",
             le32(D.cab + CAB_E2_LBA), le32(D.cab + CAB_E2_SET), le32(D.cab + CAB_K_LBA), le32(D.cab + CAB_K_SET),
             le32(D.cab + CAB_R_LBA), le32(D.cab + CAB_R_SET));
    uint32_t kb = le32(D.cab + CAB_K_BYTES);
    uint8_t *k = aloca(le32(D.cab + CAB_K_SET) * 512);
    if (k && blocos_ler(D.disco, le32(D.cab + CAB_K_LBA), le32(D.cab + CAB_K_SET), k) == 0) {
        char h[2 * SHA256_TAM + 1], v[32];
        sha256_texto(k, kb, h);
        versao_kernel(k, kb, v, sizeof v);
        imprimir("Kernel del disco: %s, %u bytes, %s, sha256 %s\n", v[0] ? v : "(versión desconocida)", kb,
                 soma(k, kb) == le32(D.cab + CAB_K_SOMA) ? "suma bien" : "SUMA MAL", h);
    }
    if (k) libera(k);
    char rver[64];
    if (primeira_linha("/sistema/raiz/versao", rver, sizeof rver)) imprimir("Raíz del sistema: %s\n", rver);
    char pasta[96], c[128];
    if (pasta_copia(pasta_pedida, pasta, sizeof pasta, false)) {
        formatar_texto(c, sizeof c, "%s/%s", pasta, COPIA_NOME);
        info_arquivo_t ia;
        imprimir("Copia para --volver: %s\n", info_arquivo(c, &ia) == 0 ? c : "ninguna");
        formatar_texto(c, sizeof c, "%s/%s", pasta, HISTORIAL);
        int fd = abrir(c, ABRIR_LER);
        if (fd >= 0) {
            /* las 5 últimas líneas del historial */
            static char b[8192];
            int n = ler(fd, b, sizeof b - 1);
            fechar(fd);
            if (n > 0) {
                b[n] = 0;
                int linhas = 0, i = n - 1;
                if (b[i] == '\n') i--;
                for (; i >= 0; i--) if (b[i] == '\n' && ++linhas == 5) break;
                imprimir("Últimos cambios (%s):\n%s", c, b + i + 1);
            }
        }
    } else
        imprimir("Copia para --volver: no hay dónde guardarla (/home no es un disco y no hay SAGUI-CONF montada)\n");
    return 0;
}

static void uso(void)
{
    imprimir("uso: actualizar-arranque [opciones] FICHERO   pone la zona de arranque (cabecera, etapa 2, kernel y\n"
             "                                             ramdisk) de FICHERO en el disco de arranque\n"
             "     actualizar-arranque --comprobar FICHERO  solo comprueba y dice qué haría\n"
             "     actualizar-arranque --volver [--si] [--reiniciar]   la zona de antes del último cambio\n"
             "     actualizar-arranque --estado             qué hay en el disco y con qué arrancó\n"
             "FICHERO: el extracto de tools/extraer_arranque.py (unos MB) o la imagen .img (menos de 2 GB).\n"
             "Opciones: --si (sin preguntar, por SSH), --reiniciar (al acabar), --sin-ramdisk (solo el kernel),\n"
             "  --opciones-del-disco (conservar todas las opciones de la cabecera del disco), --tabla-distinta\n"
             "  (aceptar otra tabla de particiones), --sin-comprobar-version, --copia CARPETA (dónde guardar la\n"
             "  copia; por defecto /home/actualizar-arranque o SAGUI-CONF), --disco NOMBRE.\n"
             "Se niega si la tabla de particiones no es la del disco, si lo nuevo no cabe en sitio libre de la\n"
             "partición de SaguiOS o si el kernel no es de la versión de la raíz. Escribe lo nuevo en sitio libre y\n"
             "la cabecera la última (un sector): un corte antes deja el disco como estaba. Solo root (D492).\n");
}

int principal(int argc, char **argv)
{
    pedido_t o;
    memset(&o, 0, sizeof o);
    o.modo = OPC_IMAGEM;
    const char *disco = NULL, *arq = NULL;
    bool volver = false, estado = false;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (compara_texto(a, "--si") == 0 || compara_texto(a, "--sí") == 0) o.si = true;
        else if (compara_texto(a, "--reiniciar") == 0) o.reiniciar = true;
        else if (compara_texto(a, "--sin-ramdisk") == 0) o.sin_ramdisk = true;
        else if (compara_texto(a, "--comprobar") == 0) o.comprobar = true;
        else if (compara_texto(a, "--opciones-del-disco") == 0) o.modo = OPC_DISCO;
        else if (compara_texto(a, "--tabla-distinta") == 0) o.tabla_distinta = true;
        else if (compara_texto(a, "--sin-comprobar-version") == 0) o.sin_version = true;
        else if (compara_texto(a, "--volver") == 0) volver = true;
        else if (compara_texto(a, "--estado") == 0) estado = true;
        else if (compara_texto(a, "--copia") == 0 && i + 1 < argc) o.copia = argv[++i];
        else if (compara_texto(a, "--disco") == 0 && i + 1 < argc) disco = argv[++i];
        else if (compara_texto(a, "-h") == 0 || compara_texto(a, "--help") == 0 || compara_texto(a, "--ayuda") == 0) { uso(); return 0; }
        else if (a[0] != '-' && !arq) arq = a;
        else { uso(); return 2; }
    }
    if ((volver || estado) && arq) { uso(); return 2; }
    if (!volver && !estado && !arq) { uso(); return 2; }
    if ((usuario_op(USU_CONSULTAR, 0, 0) & 0xFFFF) != 0)
        return erro("solo root puede usarlo (escribe el disco de arranque en crudo): «su» o el diálogo de administrador");
    if (!abrir_disco(disco)) return 1;
    if (estado) return cmd_estado(o.copia);
    char pasta[96];
    if (!pasta_copia(o.copia, pasta, sizeof pasta, !o.comprobar || volver))
        return erro("no hay dónde guardar la copia de la zona actual: /home no es una partición de un disco y no hay "
                    "SAGUI-CONF montada con escritura (di dónde con --copia CARPETA)");
    if (volver) {
        char c[128];
        formatar_texto(c, sizeof c, "%s/%s", pasta, COPIA_NOME);
        info_arquivo_t ia;
        if (info_arquivo(c, &ia) < 0) return erro("no hay copia de una zona de arranque anterior en %s", c);
        o.sin_ramdisk = false;
        o.tabla_distinta = false;
        return cmd_actualizar(c, &o, true, pasta);
    }
    return cmd_actualizar(arq, &o, false, pasta);
}
