// SPDX-License-Identifier: GPL-3.0-or-later
/* galeria_cli.c - herramienta del anfitrión para probar la galería de formas e iconos (D538, tests/h538_galeria.py).
 *
 *   galeria_cli --carpeta DIR --info
 *   galeria_cli --carpeta DIR --buscar "casa" [--bib tabler]
 *   galeria_cli --carpeta DIR --png ID LADO SALIDA.png [--relleno rrggbb] [--linea rrggbb] [--grosor N]
 *   galeria_cli --carpeta DIR --svg ID L A SALIDA.svg [--relleno rrggbb] [--linea rrggbb]
 *   galeria_cli --carpeta DIR --mini ID LADO SALIDA.png     (por la caché de miniaturas)
 *   galeria_cli --carpeta DIR --hoja BIB COLUMNAS CELDA SALIDA.png [--desde N] [--max M]   (hoja de contacto de una biblioteca)
 * Compila con la capa portable (userland/portable/Makefile, objetivo galeria_cli). */
#include "sagui.h"
#include "galeria.h"
#include "imagem.h"

static void salida(const char *s) { escrever_texto(SAIDA, s); }

static bool escribir(const char *c, const void *d, int n)
{
    int fd = abrir(c, ABRIR_ESCREVER | ABRIR_CRIAR | ABRIR_TRUNCAR);
    if (fd < 0) return false;
    int r = escrever_tudo(fd, d, (unsigned)n);
    fechar(fd);
    return r == n;
}
static uint32_t hexa(const char *s, uint32_t def)
{
    if (!s) return def;
    uint32_t v = 0;
    for (; *s; s++) v = v * 16 + (uint32_t)(*s <= '9' ? *s - '0' : (*s | 32) - 'a' + 10);
    return 0xFF000000u | v;
}

/* El pincel de SVG: un <path d="..."> por cada trazado. */
typedef struct { char *p; int n, cap; } cad_t;
static void cad(cad_t *c, const char *fmt, ...)
{
    char t[256];
    va_list ap;
    va_start(ap, fmt);
    int n = formatar_lista(t, sizeof t, fmt, ap);
    va_end(ap);
    if (c->n + n + 1 > c->cap) { c->cap = (c->n + n + 1) * 2; c->p = realoca(c->p, (size_t)c->cap); }
    memcpy(c->p + c->n, t, (size_t)n);
    c->n += n; c->p[c->n] = 0;
}
static cad_t dd;
static void sv_m(void *c, int x, int y) { cad(&dd, "M%d %d", x, y); }
static void sv_l(void *c, int x, int y) { cad(&dd, "L%d %d", x, y); }
static void sv_c(void *c, int a, int b, int d, int e, int x, int y) { cad(&dd, "C%d %d %d %d %d %d", a, b, d, e, x, y); }
static void sv_z(void *c) { cad(&dd, "Z"); }
static void sv_p(void *c, uint32_t rel, uint32_t lin, int g, bool eo)
{
    cad_t *o = c;
    cad(o, "<path d=\"%s\" fill=\"", dd.p ? dd.p : "");
    if (rel >> 24) cad(o, "#%06x", rel & 0xFFFFFF); else cad(o, "none");
    cad(o, "\"%s", eo ? " fill-rule=\"evenodd\"" : "");
    if ((lin >> 24) && g) cad(o, " stroke=\"#%06x\" stroke-width=\"%d\" stroke-linecap=\"round\" stroke-linejoin=\"round\"", lin & 0xFFFFFF, g);
    cad(o, "/>\n");
    dd.n = 0; if (dd.p) dd.p[0] = 0;
}

int principal(int argc, char **argv)
{
    const char *carpeta = GAL_CARPETA, *bibid = NULL, *rel_s = NULL, *lin_s = NULL;
    const char *modo = NULL, *a1 = NULL, *a2 = NULL, *a3 = NULL, *a4 = NULL;
    int desde = 0, maximo = 1 << 30, grosor = 2;
    for (int i = 1; i < argc; i++) {
        if (compara_texto(argv[i], "--carpeta") == 0 && i + 1 < argc) carpeta = argv[++i];
        else if (compara_texto(argv[i], "--bib") == 0 && i + 1 < argc) bibid = argv[++i];
        else if (compara_texto(argv[i], "--relleno") == 0 && i + 1 < argc) rel_s = argv[++i];
        else if (compara_texto(argv[i], "--linea") == 0 && i + 1 < argc) lin_s = argv[++i];
        else if (compara_texto(argv[i], "--grosor") == 0 && i + 1 < argc) grosor = texto_para_int(argv[++i]);
        else if (compara_texto(argv[i], "--desde") == 0 && i + 1 < argc) desde = texto_para_int(argv[++i]);
        else if (compara_texto(argv[i], "--max") == 0 && i + 1 < argc) maximo = texto_para_int(argv[++i]);
        else if (argv[i][0] == '-' && argv[i][1] == '-' && !modo) {
            modo = argv[i] + 2;
            a1 = i + 1 < argc ? argv[i + 1] : NULL; a2 = i + 2 < argc ? argv[i + 2] : NULL;
            a3 = i + 3 < argc ? argv[i + 3] : NULL; a4 = i + 4 < argc ? argv[i + 4] : NULL;
            if (compara_texto(modo, "info") == 0) {} else if (compara_texto(modo, "buscar") == 0) i += 1;
            else if (compara_texto(modo, "png") == 0 || compara_texto(modo, "mini") == 0) i += 3;
            else if (compara_texto(modo, "svg") == 0 || compara_texto(modo, "hoja") == 0) i += 4;
        }
    }
    int nb = gal_cargar(carpeta);
    char t[400];
    if (!modo) { salida("uso: galeria_cli --carpeta DIR --info | --buscar Q | --png ID LADO SALIDA | --svg ID L A SALIDA | --mini ID LADO SALIDA\n"); return 2; }
    if (compara_texto(modo, "info") == 0) {
        formatar_texto(t, sizeof t, "galeria: %d bibliotecas\n", nb); salida(t);
        for (int i = 0; i < nb; i++) {
            const gal_bib_t *b = gal_biblioteca(i);
            formatar_texto(t, sizeof t, "galeria: biblioteca %s \"%s\" %d elementos licencia \"%s\"\n", b->id, b->nombre, b->n, b->licencia); salida(t);
        }
        return nb ? 0 : 1;
    }
    uint32_t rel = hexa(rel_s, 0xFFDCEBFA), lin = hexa(lin_s, 0xFF2F5F8F);
    if (compara_texto(modo, "buscar") == 0 && a1) {
        static gal_ref_t r[30000];
        int n = gal_buscar(a1, bibid ? gal_biblioteca_por_id(bibid) : -1, r, 30000);
        formatar_texto(t, sizeof t, "galeria: %d resultados\n", n); salida(t);
        for (int i = 0; i < n && i < 20; i++) {
            const gal_item_t *it = gal_item_de(&r[i]);
            char id[80];
            gal_id_texto(it, id, sizeof id);
            formatar_texto(t, sizeof t, "galeria: resultado %s \"%s\" [%s]\n", id, it->nombre, it->cat); salida(t);
        }
        return 0;
    }
    if (compara_texto(modo, "hoja") == 0 && a1 && a2 && a3 && a4) {
        int bi = gal_biblioteca_por_id(a1), cols = texto_para_int(a2), celda = texto_para_int(a3);
        const gal_bib_t *b = gal_biblioteca(bi);
        if (!b || cols < 1) return 1;
        int n = b->n - desde < maximo ? b->n - desde : maximo;
        int filas = (n + cols - 1) / cols;
        imagem_t img;
        if (n < 1 || !imagem_criar(&img, cols * celda, filas * celda, 0xFFFFFF)) return 1;
        for (int k = 0; k < n; k++) {
            const gal_item_t *x = &b->items[desde + k];
            int l, a;
            gal_ajustar(x, celda - 8, celda - 8, &l, &a);
            int cx = (k % cols) * celda, cy = (k / cols) * celda;
            gal_pintar(x, img.px + cy * img.larg + cx, img.larg, celda, celda, (celda - l) / 2, (celda - a) / 2, l, a, rel, lin, grosor, false);
        }
        uint8_t *d; int nn;
        if (imagem_codificar_png(&img, &d, &nn) < 0 || !escribir(a4, d, nn)) return 1;
        formatar_texto(t, sizeof t, "galeria: hoja %s %d elementos\n", a4, n); salida(t);
        return 0;
    }
    const gal_item_t *it = a1 ? gal_por_id(a1) : NULL;
    if (!it) { salida("galeria: elemento no encontrado\n"); return 1; }
    if (compara_texto(modo, "png") == 0 && a2 && a3) {
        int lado = (int)texto_para_int(a2);
        imagem_t img;
        if (!imagem_criar(&img, lado, lado, 0xFFFFFF)) return 1;
        int l, a;
        gal_ajustar(it, lado, lado, &l, &a);
        gal_pintar(it, img.px, img.larg, img.larg, img.alt, (lado - l) / 2, (lado - a) / 2, l, a, rel, lin, grosor, false);
        uint8_t *d; int n;
        if (imagem_codificar_png(&img, &d, &n) < 0 || !escribir(a3, d, n)) return 1;
        formatar_texto(t, sizeof t, "galeria: png %s %dx%d\n", a3, lado, lado); salida(t);
        return 0;
    }
    if (compara_texto(modo, "mini") == 0 && a2 && a3) {
        int lado = (int)texto_para_int(a2);
        imagem_t img;
        if (!imagem_criar(&img, lado, lado, 0xFFFFFF)) return 1;
        const uint32_t *m = gal_miniatura(it, lado, rel, lin), *m2 = gal_miniatura(it, lado, rel, lin);
        if (!m || m != m2) { salida("galeria: la miniatura no se cacheo\n"); return 1; }
        gal_mezclar(img.px, img.larg, lado, lado, 0, 0, m, lado, lado);
        uint8_t *d; int n;
        if (imagem_codificar_png(&img, &d, &n) < 0 || !escribir(a3, d, n)) return 1;
        formatar_texto(t, sizeof t, "galeria: mini %s %dx%d\n", a3, lado, lado); salida(t);
        return 0;
    }
    if (compara_texto(modo, "svg") == 0 && a2 && a3 && a4) {
        int l = (int)texto_para_int(a2), a = (int)texto_para_int(a3);
        cad_t o = { 0 };
        cad(&o, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%d\" height=\"%d\" viewBox=\"0 0 %d %d\">\n", l, a, l, a);
        gal_pincel_t p = { sv_m, sv_l, sv_c, sv_z, sv_p };
        gal_ruta(it, 0, 0, l, a, rel, lin, grosor, 0, &p, &o);
        cad(&o, "</svg>\n");
        if (!escribir(a4, o.p, o.n)) return 1;
        formatar_texto(t, sizeof t, "galeria: svg %s %d bytes\n", a4, o.n); salida(t);
        return 0;
    }
    return 2;
}
