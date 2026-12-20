/* web_compat.c - o que o motor da web precisa do browser (melhoria 081).
 *
 * O motor (motor.c, js.c, ...) veio do repositorio robson-apk/sagui-os, ramo
 * "cipo-web" (ver userland/web/ORIGEM.md). Ele foi escrito contra um sagui.h
 * diferente do nosso. O que falta esta aqui:
 *
 *   - web_imagem_decodificar: decodifica PNG, JPEG, GIF ou WebP em pixels ARGB (o motor
 *     usa isso para desenhar imagens num <canvas> e no SVG). A nossa imagem.h
 *     tem imagem_decodificar, mas com outra assinatura e em 0x00RRGGBB, por
 *     isso aqui se faz a traducao.
 *   - http_preparar: guarda o metodo, os cabecalhos e o corpo do proximo
 *     pedido (o JavaScript faz fetch() e POST). O browser le com
 *     http_preparado().
 *   - cookie_guardar / cookie_texto: o pote de cookies (RFC 6265) do browser.
 *     O motor usa isto para o document.cookie.
 */
#include "js.h"

/* ---- imagens: PNG e JPEG em ARGB ---- */
bool web_imagem_decodificar(const uint8_t *d, unsigned n, uint32_t **px, int *l, int *a)
{
    imagem_t img;
    if (!px || !l || !a) return false;
    *px = NULL; *l = 0; *a = 0;
    /* D681: ARGB sin premultiplicar, como el Canvas 2D; el PNG y el WebP conservan su alfa (antes se
     * mezclaba con blanco y un logotipo transparente salía en una caja blanca sobre un fondo oscuro).
     * El búfer de la imagen pasa tal cual a quien llama: sin copia (antes la imagen ocupaba el doble
     * mientras se convertía). */
    if (imagem_decodificar_alfa(d, (int)n, &img) != 0) return false;
    *px = img.px;
    *l = img.larg;
    *a = img.alt;
    return true;
}

/* ---- o proximo pedido (fetch e POST do JavaScript) ---- */
static char   prep_metodo[16];
static char   prep_cab[1024];
static uint8_t prep_corpo[4096];
static int    prep_ncorpo = -1;   /* -1 = ainda nao foi preparado nada */

void http_preparar(const char *metodo, const char *cabecalhos, const void *corpo, int n)
{
    prep_metodo[0] = 0;
    prep_cab[0] = 0;
    prep_ncorpo = -1;
    if (metodo) copia_texto(prep_metodo, metodo, sizeof prep_metodo);
    if (cabecalhos) copia_texto(prep_cab, cabecalhos, sizeof prep_cab);
    if (corpo && n > 0) {
        int t = n;
        if (t > (int)sizeof prep_corpo) t = (int)sizeof prep_corpo;
        memcpy(prep_corpo, corpo, (size_t)t);
        prep_ncorpo = t;
    }
}

/* Le o que ficou preparado; devolve false se nao ha nada. */
bool http_preparado(char *metodo, int mmax, char *cab, int cmax, const uint8_t **corpo, int *ncorpo)
{
    if (prep_metodo[0] == 0) return false;
    if (metodo && mmax > 0) copia_texto(metodo, prep_metodo, (size_t)mmax);
    if (cab && cmax > 0) copia_texto(cab, prep_cab, (size_t)cmax);
    if (corpo) *corpo = prep_corpo;
    if (ncorpo) *ncorpo = prep_ncorpo;
    return true;
}

void http_preparar_limpar(void)
{
    prep_metodo[0] = 0;
    prep_cab[0] = 0;
    prep_ncorpo = -1;
}

/* Los cookies viven ahora en rede.c (D487). */

/* ---- descompressao para as fontes da web ----
 * A WOFF usa zlib (o fonte.c tira a cabecalha de 2 bytes antes de chamar) e a
 * WOFF2 usa Brotli (o brotli.c, tambem do mesmo repositorio). O nosso inflate
 * (imagem.c) e um deflate cru, que e o que o zlib traz dentro. */
bool inflar_zlib(const uint8_t *p, unsigned n, uint8_t *s, unsigned max)
{
    return inflar(p, (int)n, s, (int)max) > 0;
}
