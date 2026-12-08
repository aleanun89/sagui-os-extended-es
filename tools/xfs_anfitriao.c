// SPDX-License-Identifier: GPL-3.0-only
/* xfs_anfitriao.c - el driver XFS del kernel (kernel/fs/xfs.c) corriendo en el PC sobre una
 * imagen, para la prueba h446 (D446) y para depurar sin arrancar QEMU. Se compila de 32 bits
 * (como el kernel) con las cabeceras del kernel, sin las de la libc (chocan con tipos.h):
 *
 *   gcc -m32 -static -Ikernel/inc -o xfs_anfitriao tools/xfs_anfitriao.c kernel/fs/xfs*.c \
 *       kernel/lib/crc32c.c kernel/lib/formatar.c
 *
 * Uso: xfs_anfitriao IMAGEN [-s SECTOR_INICIAL] [-w] ORDEN [RUTA]
 *   -w             monta para escribir (D623: reproduce el diario en la imagen y deja escribir)
 *   ls RUTA        nombre, tipo y tamaño de cada entrada
 *   cat RUTA       el contenido, tal cual, a la salida
 *   arbol          todo el volumen: «tipo tamaño ruta» por línea (16 niveles como mucho)
 *   info RUTA      tipo y tamaño
 *   escribir RUTA  lo que devuelve abrir para escribir (tiene que ser ERRO_SO_LEITURA)
 *   montar         solo monta (y dice el código)
 *   lote           lee rutas de la entrada (una por línea) y escribe por cada una «TAMAÑO\n» y el
 *                  contenido (o «-1\n» si no se abre): para comparar muchos ficheros de una vez
 *   guion          (con -w) órdenes de la entrada, una por línea: «mkdir R», «rmdir R», «rm R»,
 *                  «mv R1 R2», «poner FICHERO_PC R [POS]» (escribe el fichero del PC en R desde POS,
 *                  creándolo si no está), «truncar R TAM», «chmod R MODO_OCTAL», «fecha R SEGUNDOS»;
 *                  las rutas sin espacios. Un error se escribe («ERR n orden: código») y se sigue
 * Sale con 0 si todo fue bien, 1 si el montaje falló y 2 si una orden falló. */
#include "xfs.h"
#include "montagem.h"
#include "console.h"
#include "memoria.h"
#include "texto.h"

/* De la libc (sin sus cabeceras). */
int printf(const char *fmt, ...);
int fprintf(void *f, const char *fmt, ...);
extern void *stderr;
void *malloc(size_t n);
void *calloc(size_t n, size_t m);
void free(void *p);
int open(const char *c, int f, ...);
ssize_t pwrite64(int fd, const void *buf, size_t n, int64_t off);
int fsync(int fd);
long time(long *t);
int close(int fd);
ssize_t pread64(int fd, void *buf, size_t n, int64_t off);
ssize_t write(int fd, const void *buf, size_t n);
ssize_t read(int fd, void *buf, size_t n);
int64_t lseek64(int fd, int64_t off, int de);
long strtol(const char *s, char **fim, int base);

static int fd_img;
static int txt_compara_anf(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return (unsigned char)*a - (unsigned char)*b; }
static uint64_t inicio;

size_t txt_tamanho(const char *s) { size_t n = 0; while (s[n]) n++; return n; }
char *txt_copia_n(char *dst, const char *src, size_t n)
{
    size_t i = 0;
    if (!n) return dst;
    for (; i + 1 < n && src[i]; i++) dst[i] = src[i];
    dst[i] = 0;
    return dst;
}
void *kmalloc(size_t n) { return malloc(n); }
void *kcalloc(size_t n) { return calloc(1, n); }
void kfree(void *p) { free(p); }

void klog(const char *fmt, ...)
{
    char t[512];
    va_list ap;
    va_start(ap, fmt);
    formatar(t, sizeof t, fmt, ap);
    va_end(ap);
    fprintf(stderr, "klog: %s", t);
}

void disco_avisar(int tipo, const char *fmt, ...)
{
    char t[512];
    va_list ap;
    (void)tipo;
    va_start(ap, fmt);
    formatar(t, sizeof t, fmt, ap);
    va_end(ap);
    fprintf(stderr, "AVISO: %s\n", t);
}

int disco_ler(disco_t *d, uint32_t lba, uint32_t n, void *buf)
{
    if (lba >= d->setores || n > d->setores - lba) return ERRO_ACESSO;
    int64_t off = (int64_t)(inicio + lba) * 512;
    return pread64(fd_img, buf, (size_t)n * 512, off) == (ssize_t)(n * 512) ? 0 : ERRO_ACESSO;
}

int disco_escrever(disco_t *d, uint32_t lba, uint32_t n, const void *buf)
{
    if (lba >= d->setores || n > d->setores - lba) return ERRO_ACESSO;
    int64_t off = (int64_t)(inicio + lba) * 512;
    return pwrite64(fd_img, buf, (size_t)n * 512, off) == (ssize_t)(n * 512) ? 0 : ERRO_ACESSO;
}

int disco_sincronizar(disco_t *d) { (void)d; return 0; }
uint32_t hora_utc(void) { return (uint32_t)time(0); }
uint32_t relogio_tiques(void) { return (uint32_t)time(0) * 100; }
void permisos_dono_novo(bool pasta, uint32_t *uid, uint32_t *gid, uint16_t *modo)
{
    *uid = 1000;
    *gid = 1000;
    *modo = pasta ? 0755 : 0644;
}

static disco_t disco;
static void *vol;
static uint8_t arq[256];

static const char *nome_tipo(unsigned t) { return t == TIPO_PASTA ? "d" : t == TIPO_PROGRAMA ? "x" : "f"; }

static int cat(const char *rel)
{
    uint32_t tam;
    int r = fs_xfs.abrir(vol, rel, ABRIR_LER, arq, &tam);
    if (r < 0) { fprintf(stderr, "cat %s: %d\n", rel, r); return 2; }
    static uint8_t buf[200000];
    uint32_t pos = 0, passo = 4096;
    while (pos < tam) {
        /* tamaños de lectura variados, como los de los programas */
        uint32_t n = passo;
        if (n > tam - pos) n = tam - pos;
        int k = fs_xfs.ler(vol, arq, pos, buf, n);
        if (k <= 0) { fprintf(stderr, "cat %s: ler(%u) = %d\n", rel, pos, k); return 2; }
        write(1, buf, (size_t)k);
        pos += (uint32_t)k;
        passo = passo == 4096 ? 100000 : passo == 100000 ? 333 : 4096;
    }
    fs_xfs.fechar(vol, arq);
    return 0;
}

/* Una línea de la entrada estándar (sin el salto). false = se acabó. */
static bool ler_linha(char *l, int max)
{
    int n = 0;
    char c;
    while (read(0, &c, 1) == 1) {
        if (c == '\n') { l[n] = 0; return true; }
        if (n < max - 1) l[n++] = c;
    }
    l[n] = 0;
    return n > 0;
}

static int lote(void)
{
    static char l[1100];
    static uint8_t buf[65536];
    char t[32];
    while (ler_linha(l, sizeof l)) {
        uint32_t tam;
        int r = fs_xfs.abrir(vol, l, ABRIR_LER, arq, &tam);
        if (r < 0) { write(1, "-1\n", 3); continue; }
        snformatar(t, sizeof t, "%u\n", tam);
        write(1, t, txt_tamanho(t));
        for (uint32_t pos = 0; pos < tam; ) {
            uint32_t n = tam - pos < sizeof buf ? tam - pos : sizeof buf;
            int k = fs_xfs.ler(vol, arq, pos, buf, n);
            if (k <= 0) { memset(buf, 0xEE, n); k = (int)n; fprintf(stderr, "lote %s: ler(%u) falló\n", l, pos); }
            write(1, buf, (size_t)k);
            pos += (uint32_t)k;
        }
        fs_xfs.fechar(vol, arq);
    }
    return 0;
}

/* Parte una línea en palabras (separadas por espacios). */
static int palavras(char *l, char **p, int max)
{
    int n = 0;
    while (*l && n < max) {
        while (*l == ' ') *l++ = 0;
        if (!*l) break;
        p[n++] = l;
        while (*l && *l != ' ') l++;
    }
    return n;
}

static int poner(const char *pc, const char *rel, uint32_t pos)
{
    int fd = open(pc, 0);
    if (fd < 0) return ERRO_NAO_EXISTE;
    static uint8_t buf[3000000];
    uint32_t t;
    int r = fs_xfs.abrir(vol, rel, ABRIR_ESCREVER | ABRIR_CRIAR, arq, &t);
    if (r < 0) { close(fd); return r; }
    /* trozos de tamaños variados, como los de los programas */
    static const uint32_t passos[] = { 4096, 100000, 333, 2500000, 65536, 1 };
    for (int k = 0; ; k = (k + 1) % 6) {
        ssize_t n = read(fd, buf, passos[k]);
        if (n <= 0) break;
        uint32_t tam;
        int w = fs_xfs.escrever(vol, arq, pos, buf, (uint32_t)n, &tam);
        if (w != (int)n) { r = w < 0 ? w : ERRO_SEM_ESPACO; break; }
        pos += (uint32_t)n;
    }
    fs_xfs.fechar(vol, arq);
    close(fd);
    return r < 0 ? r : 0;
}

static int guion(void)
{
    static char l[1100];
    int erros = 0, n = 0;
    while (ler_linha(l, sizeof l)) {
        n++;
        char *p[4];
        int np = palavras(l, p, 4);
        if (!np || p[0][0] == '#') continue;
        int r = ERRO_INVALIDO;
        if (!txt_compara_anf(p[0], "mkdir") && np == 2) r = fs_xfs.criar_pasta(vol, p[1]);
        else if (!txt_compara_anf(p[0], "rmdir") && np == 2) r = fs_xfs.remover_pasta(vol, p[1]);
        else if (!txt_compara_anf(p[0], "rm") && np == 2) r = fs_xfs.apagar(vol, p[1]);
        else if (!txt_compara_anf(p[0], "mv") && np == 3) r = fs_xfs.renomear(vol, p[1], p[2]);
        else if (!txt_compara_anf(p[0], "poner") && np >= 3) r = poner(p[1], p[2], np == 4 ? (uint32_t)strtol(p[3], NULL, 10) : 0);
        else if (!txt_compara_anf(p[0], "chmod") && np == 3) r = fs_xfs.fixar_meta(vol, p[1], -1, -1, (int32_t)strtol(p[2], NULL, 8));
        else if (!txt_compara_anf(p[0], "fecha") && np == 3) r = fs_xfs.fixar_datas(vol, p[1], (uint32_t)strtol(p[2], NULL, 10), 0);
        else if (!txt_compara_anf(p[0], "truncar") && np == 3) {
            uint32_t t;
            r = fs_xfs.abrir(vol, p[1], ABRIR_ESCREVER, arq, &t);
            if (r >= 0) { r = fs_xfs.truncar(vol, arq, (uint32_t)strtol(p[2], NULL, 10)); fs_xfs.fechar(vol, arq); }
        }
        if (r < 0) { printf("ERR %d %s: %d\n", n, p[0], r); erros++; }
    }
    printf("guion: %d órdenes, %d errores\n", n, erros);
    return erros ? 2 : 0;
}

static int arvore(char *rel, int prof)
{
    entrada_pasta_t e;
    int erros = 0;
    size_t n = txt_tamanho(rel);
    for (int i = 0; ; i++) {
        int r = fs_xfs.listar(vol, rel, i, &e);
        if (r < 0) { fprintf(stderr, "listar %s: %d\n", rel, r); return 1; }
        if (r == 0) break;
        if (n + 1 + txt_tamanho(e.nome) + 1 > 1024) continue;
        size_t k = n;
        if (k) rel[k++] = '/';
        txt_copia_n(rel + k, e.nome, 1024 - k);
        info_arquivo_t inf;
        int ri = fs_xfs.info(vol, rel, &inf);
        printf("%s %u %s\n", nome_tipo(e.tipo), e.tamanho, rel);
        if (ri < 0) { fprintf(stderr, "info %s: %d\n", rel, ri); erros++; }
        if (e.tipo == TIPO_PASTA && prof < 16) {
            erros += arvore(rel, prof + 1);
        }
        rel[n] = 0;
        /* listar(i + 1) después de recorrer una subcarpeta: el cursor ya no vale y se empieza de nuevo */
    }
    return erros;
}

int backtrace(void **b, int n);
void backtrace_symbols_fd(void *const *b, int n, int fd);
void (*signal(int s, void (*f)(int)))(int);
void _exit(int c);
static void falhou(int s)
{
    void *b[32];
    int n = backtrace(b, 32);
    backtrace_symbols_fd(b, n, 2);
    _exit(128 + s);
}

int main(int argc, char **argv)
{
    signal(11, falhou);
    if (argc < 3) { fprintf(stderr, "uso: xfs_anfitriao IMAGEN [-s SECTOR] ORDEN [RUTA]\n"); return 1; }
    int a = 2;
    if (argc > 4 && argv[2][0] == '-' && argv[2][1] == 's') { inicio = (uint64_t)strtol(argv[3], NULL, 10); a = 4; }
    bool rw = false;
    if (a < argc && argv[a][0] == '-' && argv[a][1] == 'w') { rw = true; a++; }
    fd_img = open(argv[1], rw ? 2 : 0);
    if (fd_img < 0) { fprintf(stderr, "no se abre %s\n", argv[1]); return 1; }
    int64_t tam = lseek64(fd_img, 0, 2);
    disco.presente = true;
    disco.usado = true;
    disco.tam_setor = 512;
    txt_copia_n(disco.nome, "img", sizeof disco.nome);
    disco.setores = (uint32_t)((uint64_t)tam / 512 - inicio);
    uint32_t opcoes = rw ? MONTAR_LEITURA_ESCRITA : 0;
    int r = fs_xfs.montar(&disco, &opcoes, &vol);
    const char *ordem = argv[a], *rel = a + 1 < argc ? argv[a + 1] : "";
    if (r < 0) { printf("montar: %d\n", r); return 1; }
    int res = 0;
    if (!txt_compara_anf(ordem, "montar")) printf("montar: %d, opciones %x\n", r, opcoes);
    else if (!txt_compara_anf(ordem, "ls")) {
        entrada_pasta_t e;
        for (int i = 0; ; i++) {
            int k = fs_xfs.listar(vol, rel, i, &e);
            if (k < 0) { fprintf(stderr, "ls: %d\n", k); res = 2; break; }
            if (!k) break;
            printf("%s\t%s\t%u\n", e.nome, nome_tipo(e.tipo), e.tamanho);
        }
    } else if (!txt_compara_anf(ordem, "cat")) res = cat(rel);
    else if (!txt_compara_anf(ordem, "info")) {
        info_arquivo_t inf;
        int k = fs_xfs.info(vol, rel, &inf);
        if (k < 0) { printf("info: %d\n", k); res = 2; }
        else printf("%s %u\n", nome_tipo(inf.tipo), inf.tamanho);
    } else if (!txt_compara_anf(ordem, "escribir")) {
        uint32_t t;
        printf("abrir: %d\n", fs_xfs.abrir(vol, rel, ABRIR_ESCREVER, arq, &t));
        printf("crear: %d\n", fs_xfs.abrir(vol, "nuevo-de-sagui.txt", ABRIR_ESCREVER | ABRIR_CRIAR, arq, &t));
        printf("carpeta: %d\n", fs_xfs.criar_pasta(vol, "carpeta-nueva"));
        printf("borrar: %d\n", fs_xfs.apagar(vol, rel));
    } else if (!txt_compara_anf(ordem, "lote")) res = lote();
    else if (!txt_compara_anf(ordem, "guion")) res = guion();
    else if (!txt_compara_anf(ordem, "arbol")) {
        static char c[1100];
        res = arvore(c, 0) ? 2 : 0;
    } else { fprintf(stderr, "orden desconocida: %s\n", ordem); res = 1; }
    fs_xfs.desmontar(vol, true);
    return res;
}
