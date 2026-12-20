/* mapa.c
 *
 * Micropolis para SaguiOS (D660) -- el mapa en pantalla (lo compone vista.c y aquí se sube a una textura), la
 * silueta de la herramienta bajo el ratón y el minimapa con capas.
 */

#include "ui.h"
#include "mp_idioma.h"
#include "mp_tool.h"
#include "mp_ext.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

int mapa_lado(const App *a)
{
    return arte_base[a->zoom];      /* lado lógico; el real (arte_lado) depende de la escala de la interfaz (D674c) */
}

void mapa_origen(const App *a, SDL_Rect v, int *ox, int *oy)
{
    int s = mapa_lado(a);
    *ox = (int)floorf(a->cam_x * s - v.w / 2.0f);
    *oy = (int)floorf(a->cam_y * s - v.h / 2.0f);
}

void mapa_a_pantalla(const App *a, SDL_Rect v, int tx, int ty, int *px, int *py)
{
    int ox, oy, s = mapa_lado(a);
    mapa_origen(a, v, &ox, &oy);
    *px = v.x + tx * s - ox;
    *py = v.y + ty * s - oy;
}

void mapa_de_pantalla(const App *a, SDL_Rect v, int px, int py, int *tx, int *ty)
{
    int ox, oy, s = mapa_lado(a);
    mapa_origen(a, v, &ox, &oy);
    *tx = (int)floorf((float)(px - v.x + ox) / s);
    *ty = (int)floorf((float)(py - v.y + oy) / s);
}

/* D674c: el búfer del mapa va en píxeles reales (nítido a cualquier escala de la interfaz). */
int mapa_preparar(App *a, SDL_Rect v)
{
    int pw = ui_fx(a, v.x + v.w) - ui_fx(a, v.x), ph = ui_fy(a, v.y + v.h) - ui_fy(a, v.y);

    if (pw < 1) pw = 1;
    if (ph < 1) ph = 1;
    if (a->tex_vista != NULL && a->vw == pw && a->vh == ph) {
        return 0;
    }
    if (a->tex_vista != NULL) {
        SDL_DestroyTexture(a->tex_vista);
        vista_liberar(&a->vista);
    }
    a->tex_vista = SDL_CreateTexture(a->ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, pw, ph);
    if (a->tex_vista == NULL || vista_crear(&a->vista, pw, ph) != 0) {
        return -1;
    }
    a->vw = pw;
    a->vh = ph;
    return 0;
}

void mapa_dibujar(App *a, SDL_Rect v)
{
    int ox, oy, s = mapa_lado(a);

    if (mapa_preparar(a, v) != 0) {
        ui_rect(a, v, C_FONDO);
        return;
    }
    mapa_origen(a, v, &ox, &oy);
    {   /* origen en píxeles reales: el de la vista lógica por la escala de la casilla (arte_lado / arte_base) */
        int sp = arte_lado[a->zoom];
        int oxp = sp == s ? ox : (int)floorf((float)ox * sp / s), oyp = sp == s ? oy : (int)floorf((float)oy * sp / s);
        FisEstado fe;
        vista_pintar(&a->vista, a->sim, a->zoom, oxp, oyp);
        SDL_UpdateTexture(a->tex_vista, NULL, a->vista.px, a->vw * 4);
        if (ui_fis_ini(a, &fe)) {
            SDL_Rect d = { ui_fx(a, v.x), ui_fy(a, v.y), a->vw, a->vh };
            SDL_RenderCopy(a->ren, a->tex_vista, NULL, &d);
            ui_fis_fin(a, &fe);
        } else {
            SDL_RenderCopy(a->ren, a->tex_vista, NULL, &v);
        }
    }
    mod_dibujar(a, v);              /* módulos de ampliación (D664): superficie o subsuelo */

    SDL_RenderSetClipRect(a->ren, &v);
    /* casilla consultada */
    if (a->consulta_x >= 0) {
        int px, py;
        mapa_a_pantalla(a, v, a->consulta_x, a->consulta_y, &px, &py);
        ui_marco_a(a, (SDL_Rect){ px - 2, py - 2, s + 4, s + 4 }, 0xffffffu, 220);
        ui_marco_a(a, (SDL_Rect){ px - 1, py - 1, s + 2, s + 2 }, C_AZUL, 255);
    }
    /* silueta de la herramienta bajo el ratón */
    if (!a->bloquea && ui_dentro(v, a->mx, a->my) && a->arrastra != 2 && a->arrastra != 3) {
        int tx, ty, lado, alto, px, py, coste = herr_coste(a->tool);
        Uint32 col = a->tool == MP_TOOL_BULLDOZER ? C_MALO : (a->tool == MP_TOOL_QUERY ? C_AZUL : C_ACENTO2);
        SDL_Rect r;
        herr_medida(a->tool, &lado, &alto);     /* D674: los edificios de la educación, rectangulares */
        mapa_de_pantalla(a, v, a->mx, a->my, &tx, &ty);
        if (lado > 1 || alto > 1) {          /* las zonas se colocan con el clic en el centro */
            tx -= (lado - 1) / 2;
            ty -= (alto - 1) / 2;
        }
        mapa_a_pantalla(a, v, tx, ty, &px, &py);
        r = (SDL_Rect){ px, py, lado * s, alto * s };
        if (coste > a->sim->total_funds) col = C_MALO;
        ui_rect_a(a, r, col, 60);
        ui_marco_a(a, r, col, 255);
        ui_marco_a(a, (SDL_Rect){ r.x + 1, r.y + 1, r.w - 2, r.h - 2 }, col, 110);
        if (coste > 0) {
            char b[24], b2[24];
            int w;
            snprintf(b, sizeof(b), "$%s", ui_num(b2, coste));
            w = ui_ancho(a, a->f_b, b) + 14;
            r = (SDL_Rect){ px + (lado * s - w) / 2, py + alto * s + 4, w, 20 };
            ui_redondo(a, r, 6, 0x0b0e12u, 210);
            ui_texto_c(a, a->f_b, b, r, coste > a->sim->total_funds ? C_MALO : C_AVISO);
        }
    }
    SDL_RenderSetClipRect(a->ren, NULL);
}

/* ------------------------------------------------------------------ */
/* Minimapa                                                             */
/* ------------------------------------------------------------------ */

static Uint32 mezcla(Uint32 c0, Uint32 c1, int t)   /* t 0..255 */
{
    return 0xff000000u | ui_mezcla(c0, c1, t < 0 ? 0 : (t > 255 ? 255 : t));
}

static Uint32 tenue(Uint32 c)
{
    return mezcla(c, 0x11151au, 175);
}

static const struct { Uint32 c0, c1, c2; const char *bajo, *alto; } k_rampas[CAPA_N] = {
    { 0, 0, 0, NULL, NULL },
    { 0, 0, 0, NULL, NULL }, { 0, 0, 0, NULL, NULL }, { 0, 0, 0, NULL, NULL }, { 0, 0, 0, NULL, NULL },
    { 0x2b6f4au, 0xe8c13bu, 0xe5342bu, N_("fluido"), N_("atasco") },
    { 0x3d6b45u, 0xb3a33au, 0xa64fd8u, N_("limpio"), N_("contaminado") },
    { 0x2e5e8au, 0x8a5acdu, 0xe5342bu, N_("seguro"), N_("peligroso") },
    { 0x3a4f66u, 0x3a9d6cu, 0xf2d04eu, N_("barato"), N_("caro") },
    { 0x2a4a63u, 0x3c9fb8u, 0xeafcffu, N_("vacío"), N_("denso") },
};

int capas_total(const App *a)
{
    int n = 0;
    while (mp_ext_capa(a->sim, n) != NULL) n++;
    return CAPA_N + n;
}

const char *capa_nombre(const App *a, int c)
{
    const MpxCapa *k = c >= CAPA_N ? mp_ext_capa(a->sim, c - CAPA_N) : NULL;
    return k ? TR(k->nombre) : es_capa(c);
}

void mini_leyenda_app(const App *a, Uint32 *c0, Uint32 *c1, Uint32 *c2, const char **bajo, const char **alto)
{
    const MpxCapa *k = a->capa >= CAPA_N ? mp_ext_capa(a->sim, a->capa - CAPA_N) : NULL;
    if (k != NULL) {
        *c0 = k->c0; *c1 = k->c1; *c2 = k->c2;
        *bajo = TR(k->bajo); *alto = TR(k->alto);
        return;
    }
    mini_leyenda(a->capa, c0, c1, c2, bajo, alto);
}

void mini_leyenda(int capa, Uint32 *c0, Uint32 *c1, Uint32 *c2, const char **bajo, const char **alto)
{
    if (capa < 0 || capa >= CAPA_N) capa = 0;
    *c0 = k_rampas[capa].c0; *c1 = k_rampas[capa].c1; *c2 = k_rampas[capa].c2;
    *bajo = TR(k_rampas[capa].bajo); *alto = TR(k_rampas[capa].alto);
}

/* Valor de un mapa de datos en (fx, fy) casillas, interpolado entre los centros de sus bloques. */
static int muestra(const MpMap *m, float fx, float fy)
{
    float bx = fx / m->block - 0.5f, by = fy / m->block - 0.5f;
    int ix = (int)floorf(bx), iy = (int)floorf(by);
    float tx = bx - ix, ty = by - iy;
    int cx0 = ix < 0 ? 0 : (ix >= m->w ? m->w - 1 : ix), cx1 = ix + 1 >= m->w ? m->w - 1 : (ix + 1 < 0 ? 0 : ix + 1);
    int cy0 = iy < 0 ? 0 : (iy >= m->h ? m->h - 1 : iy), cy1 = iy + 1 >= m->h ? m->h - 1 : (iy + 1 < 0 ? 0 : iy + 1);
    float a = mp_map_get(m, cx0, cy0), b = mp_map_get(m, cx1, cy0), c = mp_map_get(m, cx0, cy1), d = mp_map_get(m, cx1, cy1);
    return (int)((a + (b - a) * tx) * (1 - ty) + (c + (d - c) * tx) * ty);
}

static Uint32 rampa(int v, Uint32 base, int capa)
{
    Uint32 c;
    if (v > 255) v = 255;
    if (v < 0) v = 0;
    c = v < 128 ? mezcla(k_rampas[capa].c0, k_rampas[capa].c1, v * 2) : mezcla(k_rampas[capa].c1, k_rampas[capa].c2, (v - 128) * 2);
    return mezcla(base, c, 60 + v * 3 / 4);
}

void mini_actualizar(App *a)
{
    static Uint32 px[MINI_W * MINI_H];
    MpSim *sim = a->sim;
    int i, j;

    const MpxCapa *ext;

    if (a->capa >= capas_total(a)) a->capa = 0;          /* la ciudad ya no tiene ese módulo */
    ext = a->capa >= CAPA_N ? mp_ext_capa(sim, a->capa - CAPA_N) : NULL;
    if (a->mini == NULL) {
        a->mini = SDL_CreateTexture(a->ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, MINI_W, MINI_H);
        if (a->mini == NULL) return;
    }
    for (j = 0; j < MINI_H; j++) {
        float fy = (j + 0.5f) * MP_WORLD_H / MINI_H;
        int y = (int)fy;
        for (i = 0; i < MINI_W; i++) {
            float fx = (i + 0.5f) * MP_WORLD_W / MINI_W;
            int x = (int)fx;
            int v = sim->map[x][y];
            int t = v & MP_LOMASK;
            Uint32 c = arte_color_medio(t);

            /* D669: las casillas de los módulos (el atlas las pinta como tierra) */
            if (t == MPX_T_AGUA) c = 0xff3c7fb8u;
            else if (t == MPX_T_METRO) c = 0xff2d5bc0u;
            else if (t == MPX_T_SOLAR) c = 0xff1f4f8au;
            else if (t == MPX_T_EDIF) c = 0xffc9a36au;      /* D674: educación y aparcamientos */

            switch (a->capa) {
                case CAPA_RES: c = (t >= MP_RESBASE && t < MP_HOSPITALBASE) ? mezcla(C_ZONA_R, 0xffffffu, 40) : tenue(c); break;
                case CAPA_COM: c = (t >= MP_COMBASE && t < MP_INDBASE) ? mezcla(C_ZONA_C, 0xffffffu, 40) : tenue(c); break;
                case CAPA_IND: c = (t >= MP_INDBASE && t < MP_PORTBASE) ? mezcla(C_ZONA_I, 0xffffffu, 40) : tenue(c); break;
                case CAPA_ENERGIA:
                    if ((t >= MP_HPOWER && t <= MP_LVPOWER10) || t == MP_HROADPOWER || t == MP_VROADPOWER ||
                        t == MP_RAILHPOWERV || t == MP_RAILVPOWERH) c = 0xfff2c14eu;
                    else if (t >= MP_COALBASE && t <= 760) c = 0xffffffffu;
                    else if (t >= MP_NUCLEARBASE && t <= MP_LASTZONE) c = 0xffffffffu;
                    else if (t == MPX_T_SOLAR) c = 0xffffffffu;                  /* D669: central solar */
                    else if (t >= MP_RESBASE && (v & MP_CONDBIT)) c = (v & MP_PWRBIT) ? 0xff3fd08cu : 0xffe85d55u;
                    else c = tenue(c);
                    break;
                case CAPA_TRAFICO: c = rampa(muestra(&sim->traffic_density_map, fx, fy) * 2, tenue(c), a->capa); break;
                case CAPA_CONTAM: c = rampa(muestra(&sim->pollution_density_map, fx, fy) * 2, tenue(c), a->capa); break;
                case CAPA_CRIMEN: c = rampa(muestra(&sim->crime_rate_map, fx, fy) * 2, tenue(c), a->capa); break;
                case CAPA_SUELO: c = rampa(muestra(&sim->land_value_map, fx, fy) * 2, tenue(c), a->capa); break;
                case CAPA_POBL: c = rampa(muestra(&sim->population_density_map, fx, fy) * 2, tenue(c), a->capa); break;
                default:
                    if (ext != NULL) {           /* capa de un módulo: -1 deja la ciudad atenuada */
                        int val = ext->valor(sim, x, y);
                        if (val < 0) c = tenue(c);
                        else c = val < 128 ? mezcla(ext->c0, ext->c1, val * 2) : mezcla(ext->c1, ext->c2, (val - 128) * 2);
                    }
                    break;
            }
            px[j * MINI_W + i] = c | 0xff000000u;
        }
    }
    SDL_UpdateTexture(a->mini, NULL, px, MINI_W * 4);
    a->ultimo_mini = SDL_GetTicks();
}

/* D666: el minimapa conserva la proporción del mundo (que ya no es siempre 120 x 100) dentro de su hueco. */
static SDL_Rect mini_ajuste(SDL_Rect r)
{
    int w = r.w, h = r.w * MP_WORLD_H / MP_WORLD_W;
    if (h > r.h) { h = r.h; w = r.h * MP_WORLD_W / MP_WORLD_H; }
    return (SDL_Rect){ r.x + (r.w - w) / 2, r.y + (r.h - h) / 2, w, h };
}

void mini_dibujar(App *a, SDL_Rect r, SDL_Rect vista)
{
    SDL_Rect v;
    float sx = (float)r.w / MP_WORLD_W, sy = (float)r.h / MP_WORLD_H;
    int s = mapa_lado(a), ox, oy;
    float x0, y0, x1, y1;

    ui_redondo(a, (SDL_Rect){ r.x - 3, r.y - 3, r.w + 6, r.h + 6 }, 6, 0x0b0e12u, 255);
    r = mini_ajuste(r);
    sx = (float)r.w / MP_WORLD_W;
    sy = (float)r.h / MP_WORLD_H;
    if (a->mini != NULL) {
        SDL_RenderCopy(a->ren, a->mini, NULL, &r);
    }
    mapa_origen(a, vista, &ox, &oy);
    x0 = (float)ox / s; y0 = (float)oy / s;
    x1 = x0 + (float)vista.w / s; y1 = y0 + (float)vista.h / s;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > MP_WORLD_W) x1 = MP_WORLD_W;
    if (y1 > MP_WORLD_H) y1 = MP_WORLD_H;
    v.x = r.x + (int)(x0 * sx);
    v.y = r.y + (int)(y0 * sy);
    v.w = (int)((x1 - x0) * sx);
    v.h = (int)((y1 - y0) * sy);
    SDL_RenderSetClipRect(a->ren, &r);
    ui_rect_a(a, v, 0xffffffu, 28);
    ui_marco_a(a, (SDL_Rect){ v.x - 1, v.y - 1, v.w + 2, v.h + 2 }, 0x000000u, 90);
    ui_marco_a(a, v, 0xffffffu, 230);
    SDL_RenderSetClipRect(a->ren, NULL);
}

void mini_clic(App *a, SDL_Rect r, int px, int py)
{
    r = mini_ajuste(r);
    float tx = (px - r.x) * (float)MP_WORLD_W / r.w;
    float ty = (py - r.y) * (float)MP_WORLD_H / r.h;

    if (tx < 0) tx = 0;
    if (ty < 0) ty = 0;
    if (tx > MP_WORLD_W) tx = (float)MP_WORLD_W;
    if (ty > MP_WORLD_H) ty = (float)MP_WORLD_H;
    a->cam_x = a->tgt_x = tx;
    a->cam_y = a->tgt_y = ty;
    a->tgt_on = 0;
}
