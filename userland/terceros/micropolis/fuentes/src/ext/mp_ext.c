/* SPDX-License-Identifier: GPL-3.0-only */
/* mp_ext.c
 *
 * Micropolis para SaguiOS (D664) -- módulos de ampliación: registro de módulos, ciclo de vida, fichero por
 * secciones, herramientas, vecinos por borde y los ganchos generales del motor.
 *
 * Cada módulo vive en su fichero (mp_ext_vias.c: carreteras y control; mp_ext_agua.c; mp_ext_transporte.c) y se
 * registra en `mp_ext_tabla`. El núcleo (este fichero) es la entrada 0: siempre está y guarda las capas comunes.
 *
 * Nada de esto se ejecuta en el modo clásico: cada gancho del motor está detrás de `if (sim->ext)`.
 */

#include "mp_ext.h"
#include "mp_idioma.h"
#include "mp_budget.h"
#include "mp_tool.h"
#include "mp_zone.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define IDX(x, y) ((x) * MP_WORLD_H + (y))

/* ------------------------------------------------------------------ */
/* Registro                                                             */
/* ------------------------------------------------------------------ */

/* El orden importa: es el orden en que corren las fases (el núcleo primero: limpia la superficie y cuenta los
 * vecinos antes de que el agua y el transporte calculen sus redes). Un módulo nuevo se añade al final. */
const MpxModulo *const mp_ext_tabla[] = {
    &mpx_mod_nucleo,
    &mpx_mod_carreteras,
    &mpx_mod_control,
    &mpx_mod_agua,
    &mpx_mod_transporte,
    &mpx_mod_impuestos,     /* D666 */
    &mpx_mod_turismo,       /* D666 */
    &mpx_mod_solar,         /* D669 */
    &mpx_mod_educacion,     /* D674 */
    &mpx_mod_aparcamientos, /* D674 */
};
const int mp_ext_n_modulos = (int)(sizeof(mp_ext_tabla) / sizeof(mp_ext_tabla[0]));

int16_t mp_ext_turismo_zona(MpSim *sim, const MpPosition *pos, int16_t zscore, int tipo);   /* mp_ext_turismo.c */

static int activo(const MpExt *e, const MpxModulo *m)
{
    return m->bit == 0 || (e->modulos & m->bit);
}

const MpxCapa *mp_ext_capa(const MpSim *sim, int i)
{
    const MpExt *e = mp_ext(sim);
    int k, j;
    if (e == NULL || i < 0) return NULL;
    for (k = 0; k < mp_ext_n_modulos; k++) {
        const MpxModulo *m = mp_ext_tabla[k];
        if (!activo(e, m) || m->capas == NULL) continue;
        for (j = 0; m->capas[j].nombre != NULL; j++) {
            if (i-- == 0) return &m->capas[j];
        }
    }
    return NULL;
}

/* ------------------------------------------------------------------ */
/* Ciclo de vida                                                        */
/* ------------------------------------------------------------------ */

uint32_t mp_ext_azar(MpExt *e)
{
    e->azar = e->azar * 1103515245u + 12345u;
    return (e->azar >> 16) & 0x7fffu;
}

int mp_ext_activar(MpSim *sim, uint32_t modulos)
{
    MpExt *e = mp_ext(sim);
    uint32_t antes;
    int k;

    modulos &= MPX_TODOS;
    if (modulos == 0) {
        mp_ext_desactivar(sim);
        return 0;
    }
    if (e == NULL) {
        e = (MpExt *)calloc(1, sizeof(MpExt));
        if (e == NULL) {
            return -1;
        }
        e->azar = 0x5a9e1u;
        e->mes_ant = -1;
        sim->ext = e;
        if (mpx_mod_nucleo.iniciar) mpx_mod_nucleo.iniciar(sim);
    }
    antes = e->modulos;
    e->modulos = modulos;
    for (k = 0; k < mp_ext_n_modulos; k++) {
        const MpxModulo *m = mp_ext_tabla[k];
        if (m->bit && (modulos & m->bit) && !(antes & m->bit) && m->iniciar) m->iniciar(sim);
    }
    mp_ext_fase(sim, 11);          /* calcula las redes ya, sin esperar al ciclo */
    return 0;
}

void mp_ext_desactivar(MpSim *sim)
{
    free(sim->ext);
    sim->ext = NULL;
}

uint32_t mp_ext_modulos(const MpSim *sim)
{
    return sim->ext ? mp_ext(sim)->modulos : 0;
}

uint32_t mp_ext_de_texto(const char *s)
{
    uint32_t m = 0;
    char p[32];
    int n, k;

    while (s && *s) {
        n = 0;
        while (*s && *s != ',' && n < (int)sizeof(p) - 1) p[n++] = *s++;
        p[n] = 0;
        if (*s == ',') s++;
        if (!strcmp(p, "todos")) m |= MPX_TODOS;
        for (k = 0; k < mp_ext_n_modulos; k++) {
            if (mp_ext_tabla[k]->bit && !strcmp(p, mp_ext_tabla[k]->clave)) m |= mp_ext_tabla[k]->bit;
        }
    }
    return m;
}

/* ------------------------------------------------------------------ */
/* Fichero
 *
 * La ciudad clásica (27.120 bytes, sin un byte cambiado) y detrás el bloque de los módulos:
 *
 *   "MPXT"  u16 versión del bloque (2)  u16 0  u32 módulos activos  u32 número de secciones
 *   sección: etiqueta (4 letras)  u16 versión  u16 0  u32 longitud  datos[longitud]
 *
 * Todo en little-endian. Cada módulo escribe y lee sus secciones (`guardar`, `cargar` de su entrada de la tabla);
 * una sección que nadie reconoce (de un módulo de una versión más nueva) se salta. Secciones de ahora:
 *
 *   NUCL v1  generador propio, último cobro de mantenimiento            (núcleo)
 *   VIAS v1  capa de superficie, 12.000 bytes                          (núcleo)
 *   SUBS v1  capa del subsuelo, 12.000 bytes                           (núcleo)
 *   VECI v1  los cuatro vecinos por borde (nombre, población, reserva)  (núcleo)
 *   AGUA v1  nivel de los depósitos                                    (agua)
 *   TRAN v1  viajes acumulados                                        (transporte)
 *   IMPU v1  impuesto de cada sector (3 x s16)                          (impuestos por sector, D666)
 *   HOTL v1  tasa hotelera, hoteles (x, y) y pernoctaciones del año     (turismo, D666)
 *   SOLA v1  centrales solares (x, y)                                   (solar, D669)
 *   EDUC v1  edificios de la educación (x, y, tipo)                     (educación, D674)
 *   APAR v1  aparcamientos (x, y, tipo)                                 (aparcamientos, D674)
 *
 * D666: VIAS y SUBS miden ancho x alto del mundo (12.000 bytes en el clásico de 120 x 100).
 *
 * El cargador original (y cualquier Micropolis clásico) rechaza el fichero por su tamaño; el del port lo acepta y,
 * si el bloque está dañado, carga la ciudad en modo clásico.                                                      */
/* ------------------------------------------------------------------ */

struct MpxEscritor {
    FILE *f;
    int n;
    int ok;
};

static void pon_u16(uint8_t *b, uint32_t v) { b[0] = (uint8_t)v; b[1] = (uint8_t)(v >> 8); }
static void pon_u32(uint8_t *b, uint32_t v) { pon_u16(b, v); pon_u16(b + 2, v >> 16); }

uint32_t mpx_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

int mpx_seccion(MpxEscritor *w, const char *etiqueta, uint16_t version, const void *datos, uint32_t len)
{
    uint8_t c[12];
    memcpy(c, etiqueta, 4);
    pon_u16(c + 4, version);
    pon_u16(c + 6, 0);
    pon_u32(c + 8, len);
    if (w->ok && (fwrite(c, 1, 12, w->f) != 12 || (len && fwrite(datos, 1, len, w->f) != len))) {
        w->ok = 0;
    }
    w->n++;
    return w->ok;
}

int mp_ext_fichero_ampliado(void *fv, long size, long tam_clasico)
{
    FILE *f = (FILE *)fv;
    char m[4];
    int ok;

    if (size < tam_clasico + 16) {
        return 0;
    }
    fseek(f, tam_clasico, SEEK_SET);
    ok = fread(m, 1, 4, f) == 4 && memcmp(m, MPX_BLOQUE_MAGIA, 4) == 0;
    fseek(f, 0L, SEEK_SET);
    return ok;
}

int mp_ext_cargar(MpSim *sim, void *fv, int hay_bloque)
{
    FILE *f = (FILE *)fv;
    uint8_t cab[16], *buf = NULL;
    long ini, fin;
    uint32_t mods, nsec, i, len, pos = 0;
    int k;

    mp_ext_desactivar(sim);
    if (!hay_bloque) {
        return 1;                       /* ciudad clásica o escenario: modo clásico */
    }
    ini = ftell(f);
    fseek(f, 0L, SEEK_END);
    fin = ftell(f);
    fseek(f, ini, SEEK_SET);
    if (fin - ini < 16 || fin - ini > (1L << 22) || fread(cab, 1, 16, f) != 16 ||
        memcmp(cab, MPX_BLOQUE_MAGIA, 4) != 0 || (cab[4] | (cab[5] << 8)) != MPX_BLOQUE_VERSION) {
        fprintf(stderr, "micropolis: bloque de módulos desconocido; se carga la ciudad en modo clásico\n");
        return 1;
    }
    mods = mpx_u32(cab + 8);
    nsec = mpx_u32(cab + 12);
    len = (uint32_t)(fin - ini - 16);
    buf = (uint8_t *)malloc(len ? len : 1);
    if (buf == NULL || fread(buf, 1, len, f) != len || mp_ext_activar(sim, mods) != 0) {
        free(buf);
        mp_ext_desactivar(sim);
        return 1;
    }
    for (i = 0; i < nsec; i++) {
        char et[4];
        uint16_t ver;
        uint32_t l;
        if (pos + 12 > len) break;
        memcpy(et, buf + pos, 4);
        ver = (uint16_t)(buf[pos + 4] | (buf[pos + 5] << 8));
        l = mpx_u32(buf + pos + 8);
        pos += 12;
        if (l > len - pos) break;
        for (k = 0; k < mp_ext_n_modulos; k++) {
            const MpxModulo *m = mp_ext_tabla[k];
            if (m->cargar && m->cargar(sim, et, ver, buf + pos, l)) break;
        }
        pos += l;                       /* una sección desconocida se salta */
    }
    free(buf);
    mp_ext_fase(sim, 11);
    /* al cargar, el mapa de electricidad está vacío hasta el primer paso (mp_sim_load_init lo rehace antes de mirar
     * las zonas): las bombas parecerían apagadas; las redes se rehacen otra vez al juzgar la primera zona */
    mp_ext(sim)->recalcular = 1;
    return 1;
}

int mp_ext_guardar(MpSim *sim, void *fv)
{
    MpxEscritor w;
    MpExt *e = mp_ext(sim);
    uint8_t cab[16];
    long pos_cab;
    int k;

    if (e == NULL) {
        return 1;
    }
    w.f = (FILE *)fv;
    w.n = 0;
    w.ok = 1;
    pos_cab = ftell(w.f);
    memcpy(cab, MPX_BLOQUE_MAGIA, 4);
    pon_u16(cab + 4, MPX_BLOQUE_VERSION);
    pon_u16(cab + 6, 0);
    pon_u32(cab + 8, e->modulos);
    pon_u32(cab + 12, 0);
    if (fwrite(cab, 1, 16, w.f) != 16) return 0;
    for (k = 0; k < mp_ext_n_modulos; k++) {
        const MpxModulo *m = mp_ext_tabla[k];
        if (activo(e, m) && m->guardar && !m->guardar(sim, &w)) w.ok = 0;
    }
    /* el número de secciones, ahora que se sabe */
    pon_u32(cab + 12, (uint32_t)w.n);
    if (fseek(w.f, pos_cab, SEEK_SET) != 0 || fwrite(cab, 1, 16, w.f) != 16) return 0;
    fseek(w.f, 0L, SEEK_END);
    return w.ok;
}

/* ------------------------------------------------------------------ */
/* Consultas                                                            */
/* ------------------------------------------------------------------ */

static int tile_carretera(MapValue v)
{
    int t = v & MP_LOMASK;
    return t >= MP_ROADBASE && t <= MP_LASTROAD;
}

int mp_ext_es_carretera(const MpSim *sim, int x, int y)
{
    return mp_test_bounds(x, y) && tile_carretera(sim->map[x][y]);
}

int mp_ext_vecinas(const MpSim *sim, int x, int y, int *mascara)
{
    int m = 0, n = 0;
    if (mp_ext_es_carretera(sim, x, y - 1)) { m |= 1; n++; }
    if (mp_ext_es_carretera(sim, x + 1, y)) { m |= 2; n++; }
    if (mp_ext_es_carretera(sim, x, y + 1)) { m |= 4; n++; }
    if (mp_ext_es_carretera(sim, x - 1, y)) { m |= 8; n++; }
    if (mascara) *mascara = m;
    return n;
}

uint8_t mp_ext_via(const MpSim *sim, int x, int y)
{
    const MpExt *e = mp_ext(sim);
    return (e && mp_test_bounds(x, y)) ? e->via[IDX(x, y)] : 0;
}

uint8_t mp_ext_sub(const MpSim *sim, int x, int y)
{
    const MpExt *e = mp_ext(sim);
    return (e && mp_test_bounds(x, y)) ? e->sub[IDX(x, y)] : 0;
}

int mp_ext_tipo_via(const MpSim *sim, int x, int y)
{
    const MpExt *e = mp_ext(sim);
    if (e == NULL || !(e->modulos & MPX_CARRETERAS) || !mp_ext_es_carretera(sim, x, y)) return MPX_CALLE;
    return e->via[IDX(x, y)] & MPX_V_TIPO;
}

int mp_ext_agua(const MpSim *sim, int x, int y)
{
    const MpExt *e = mp_ext(sim);
    return (e && mp_test_bounds(x, y)) ? e->agua[IDX(x, y)] : 0;
}

int mp_ext_cobertura(const MpSim *sim, int x, int y)
{
    const MpExt *e = mp_ext(sim);
    int c;
    if (e == NULL || !mp_test_bounds(x, y)) return -1;
    c = e->cob[IDX(x, y)];
    return c < 0 ? -1 : c >> 12;
}

/* ------------------------------------------------------------------ */
/* Herramientas                                                         */
/* ------------------------------------------------------------------ */

static const struct { int coste; uint32_t modulo; int subsuelo; int arrastre; } k_herr[MPX_H_ULTIMA - MPX_H_PRIMERA] = {
    { 25, MPX_CARRETERAS, 0, 1 },     /* avenida (además de la calle si no la hay) */
    { 60, MPX_CARRETERAS, 0, 1 },     /* autovía */
    { 50, MPX_CONTROL, 0, 0 },        /* semáforo */
    { 150, MPX_CONTROL, 0, 0 },       /* rotonda */
    { 40, MPX_TRANSPORTE, 0, 0 },     /* parada de autobús */
    { 40, MPX_TRANSPORTE, 0, 1 },     /* vía de tranvía */
    { 80, MPX_TRANSPORTE, 0, 0 },     /* parada de tranvía */
    { 5, MPX_AGUA, 1, 1 },            /* tubería */
    { 600, MPX_AGUA, 1, 0 },          /* bomba */
    { 300, MPX_AGUA, 1, 0 },          /* depósito */
    { 1500, MPX_AGUA, 1, 0 },         /* depuradora */
    { 100, MPX_TRANSPORTE, 1, 1 },    /* túnel */
    { 1000, MPX_TRANSPORTE, 1, 0 },   /* estación de metro */
    { 5, MPX_AGUA | MPX_TRANSPORTE, 1, 1 },                       /* excavar */
    { 5, MPX_CARRETERAS | MPX_CONTROL | MPX_TRANSPORTE, 0, 1 },   /* quitar */
    { 1200, MPX_TRANSPORTE, 0, 0 },   /* estación de tren (D665) */
    { 800, MPX_TURISMO, 0, 0 },       /* hotel (D666): la zona comercial y el permiso */
    { 1300, MPX_SOLAR, 0, 0 },        /* central solar de 3x3 (D669) */
    { 700, MPX_EDUCACION, 0, 0 },     /* colegio 3x2 (D674; los costes de verdad, en mp_ext_educacion.c) */
    { 1200, MPX_EDUCACION, 0, 0 },    /* instituto 3x2 */
    { 4000, MPX_EDUCACION, 0, 0 },    /* universidad 4x3 */
    { 500, MPX_EDUCACION, 0, 0 },     /* biblioteca 2x2 */
    { 300, MPX_EDUCACION, 0, 0 },     /* pistas deportivas 2x2 */
    { 250, MPX_APARCAMIENTOS, 0, 0 }, /* aparcamiento 3x2 */
};

static int herr_valida(int tool)
{
    return tool >= MPX_H_PRIMERA && tool < MPX_H_ULTIMA;
}

int mp_ext_coste(int tool)
{
    return herr_valida(tool) ? k_herr[tool - MPX_H_PRIMERA].coste : 0;
}

int mp_ext_es_subsuelo(int tool)
{
    return herr_valida(tool) && k_herr[tool - MPX_H_PRIMERA].subsuelo;
}

int mp_ext_arrastrable(int tool)
{
    return herr_valida(tool) && k_herr[tool - MPX_H_PRIMERA].arrastre;
}

uint32_t mp_ext_modulo_de(int tool)
{
    return herr_valida(tool) ? k_herr[tool - MPX_H_PRIMERA].modulo : 0;
}

static int es_agua_tile(int t)
{
    return t >= MP_WATER_LOW && t <= MP_WATER_HIGH;
}

/* Cobra `coste` si hay fondos. */
static int cobrar(MpSim *sim, int coste)
{
    if (coste > sim->total_funds) {
        return 0;
    }
    mp_spend(sim, coste);
    return 1;
}

/* Pone carretera (la del motor) si la casilla no la tiene. */
static int asegurar_carretera(MpSim *sim, int x, int y)
{
    int r;
    if (mp_ext_es_carretera(sim, x, y)) {
        return MP_TOOLRESULT_OK;
    }
    r = mp_do_tool(sim, MP_TOOL_ROAD, x, y);
    if (r == MP_TOOLRESULT_OK && !mp_ext_es_carretera(sim, x, y)) {
        r = MP_TOOLRESULT_FAILED;
    }
    return r;
}

#define MPX_H_AUTOVIA_1 (-2)    /* interna: una sola casilla de autovía */
static int aplicar(MpSim *sim, int tool, int x, int y);

/* D665: la autovía ocupa dos casillas de ancho: cada paso pone un bloque de 2x2 (la casilla y las de su derecha y
 * debajo), así que al arrastrar sale una franja doble en horizontal, en vertical o en L. Cada casilla se cobra aparte
 * y las que ya son autovía no cuestan nada. Vale si se pudo poner alguna. */
static int aplicar_autovia(MpSim *sim, int x, int y)
{
    int i, r, bien = 0, sin_dinero = 0;
    for (i = 0; i < 4; i++) {
        r = aplicar(sim, MPX_H_AUTOVIA_1, x + (i & 1), y + (i >> 1));
        if (r == MP_TOOLRESULT_OK) bien = 1;
        else if (r == MP_TOOLRESULT_NO_MONEY) sin_dinero = 1;
    }
    return bien ? MP_TOOLRESULT_OK : (sin_dinero ? MP_TOOLRESULT_NO_MONEY : MP_TOOLRESULT_FAILED);
}

static int aplicar(MpSim *sim, int tool, int x, int y)
{
    MpExt *e = mp_ext(sim);
    uint8_t *v, *s;
    int coste, r, t, edif;

    if (tool == MPX_H_AUTOVIA) return aplicar_autovia(sim, x, y);
    if (tool == MPX_H_AUTOVIA_1) tool = MPX_H_AUTOVIA;      /* una casilla de la franja */
    if (e == NULL || !herr_valida(tool) || !(e->modulos & k_herr[tool - MPX_H_PRIMERA].modulo) || !mp_test_bounds(x, y)) {
        return MP_TOOLRESULT_FAILED;
    }
    coste = k_herr[tool - MPX_H_PRIMERA].coste;
    if (coste > sim->total_funds) {
        return MP_TOOLRESULT_NO_MONEY;
    }
    v = &e->via[IDX(x, y)];
    s = &e->sub[IDX(x, y)];
    t = sim->map[x][y] & MP_LOMASK;
    edif = (*s & MPX_S_EDIF) >> MPX_S_EDIF_SH;

    switch (tool) {
        case MPX_H_AVENIDA:
        case MPX_H_AUTOVIA: {
            int tipo = tool == MPX_H_AVENIDA ? MPX_AVENIDA : MPX_AUTOVIA;
            if ((*v & MPX_V_TIPO) == (uint8_t)tipo && mp_ext_es_carretera(sim, x, y)) return MP_TOOLRESULT_OK;
            if ((r = asegurar_carretera(sim, x, y)) != MP_TOOLRESULT_OK) return r;
            if (!cobrar(sim, coste)) return MP_TOOLRESULT_NO_MONEY;
            *v = (uint8_t)((*v & ~MPX_V_TIPO) | tipo);
            if (tipo == MPX_AUTOVIA) *v &= (uint8_t)~(MPX_V_BUS | MPX_V_TRANVIA | MPX_V_PTRANVIA);   /* sin paradas */
            return MP_TOOLRESULT_OK;
        }
        case MPX_H_SEMAFORO:
        case MPX_H_ROTONDA:
            if (!mp_ext_es_carretera(sim, x, y) || mp_ext_vecinas(sim, x, y, NULL) < 3) return MP_TOOLRESULT_FAILED;
            if (tool == MPX_H_ROTONDA && t < MP_ROADS) return MP_TOOLRESULT_FAILED;          /* no en un puente */
            if (!cobrar(sim, coste)) return MP_TOOLRESULT_NO_MONEY;
            *v = (uint8_t)((*v & ~MPX_V_CONTROL) | (tool == MPX_H_SEMAFORO ? MPX_V_SEMAFORO : MPX_V_ROTONDA));
            return MP_TOOLRESULT_OK;
        case MPX_H_PARADA_BUS:
            if (*v & MPX_V_BUS) return MP_TOOLRESULT_OK;
            if (!mp_ext_es_carretera(sim, x, y) || (*v & MPX_V_TIPO) == MPX_AUTOVIA) return MP_TOOLRESULT_FAILED;
            if (!cobrar(sim, coste)) return MP_TOOLRESULT_NO_MONEY;
            *v |= MPX_V_BUS;
            return MP_TOOLRESULT_OK;
        case MPX_H_TRANVIA:
            if ((*v & MPX_V_TRANVIA) && mp_ext_es_carretera(sim, x, y)) return MP_TOOLRESULT_OK;
            if ((r = asegurar_carretera(sim, x, y)) != MP_TOOLRESULT_OK) return r;
            if ((*v & MPX_V_TIPO) == MPX_AUTOVIA) return MP_TOOLRESULT_FAILED;
            if (!cobrar(sim, coste)) return MP_TOOLRESULT_NO_MONEY;
            *v |= MPX_V_TRANVIA;
            return MP_TOOLRESULT_OK;
        case MPX_H_PARADA_TRANVIA:
            if (!(*v & MPX_V_TRANVIA) || !mp_ext_es_carretera(sim, x, y)) return MP_TOOLRESULT_FAILED;
            if (*v & MPX_V_PTRANVIA) return MP_TOOLRESULT_OK;
            if (!cobrar(sim, coste)) return MP_TOOLRESULT_NO_MONEY;
            *v |= MPX_V_PTRANVIA;
            return MP_TOOLRESULT_OK;
        case MPX_H_TUBERIA:
            if (*s & MPX_S_TUBO) return MP_TOOLRESULT_OK;
            if (!cobrar(sim, coste)) return MP_TOOLRESULT_NO_MONEY;
            *s |= MPX_S_TUBO;
            return MP_TOOLRESULT_OK;
        case MPX_H_BOMBA:
        case MPX_H_DEPOSITO:
        case MPX_H_DEPURADORA:
            /* D669: ocupan su casilla en la superficie (libre o que se pueda nivelar sola) y necesitan calle al lado */
            if (edif != MPX_E_NADA) return MP_TOOLRESULT_NEED_BULLDOZE;
            if ((r = mpx_casilla_libre(sim, x, y, &coste)) != MP_TOOLRESULT_OK) return r;
            if (!mp_ext_acceso(sim, x, y)) return MP_TOOLRESULT_FAILED;
            if (!cobrar(sim, coste)) return MP_TOOLRESULT_NO_MONEY;
            edif = tool == MPX_H_BOMBA ? MPX_E_BOMBA : (tool == MPX_H_DEPOSITO ? MPX_E_DEPOSITO : MPX_E_DEPURADORA);
            mp_map_set_tile(sim, x, y, (MapValue)(MPX_T_AGUA | MPX_T_BITS));
            *s = (uint8_t)((*s & ~MPX_S_EDIF) | (edif << MPX_S_EDIF_SH) | MPX_S_TUBO | MPX_S_SUPERF);
            return MP_TOOLRESULT_OK;
        case MPX_H_TUNEL:
            if (*s & MPX_S_TUNEL) return MP_TOOLRESULT_OK;
            if (!cobrar(sim, coste)) return MP_TOOLRESULT_NO_MONEY;
            *s |= MPX_S_TUNEL;
            return MP_TOOLRESULT_OK;
        case MPX_H_ESTACION:
            if (edif != MPX_E_NADA) return edif == MPX_E_ESTACION ? MP_TOOLRESULT_OK : MP_TOOLRESULT_NEED_BULLDOZE;
            if (es_agua_tile(t)) return MP_TOOLRESULT_FAILED;          /* la boca tiene que salir a tierra firme */
            /* D669: la boca abre en la acera de una calle (no en un puente) o en un solar con calle al lado */
            if (mp_ext_es_carretera(sim, x, y)) {
                if (t < MP_ROADS) return MP_TOOLRESULT_FAILED;
                if (!cobrar(sim, coste)) return MP_TOOLRESULT_NO_MONEY;
            } else {
                if ((r = mpx_casilla_libre(sim, x, y, &coste)) != MP_TOOLRESULT_OK) return r;
                if (!mp_ext_acceso(sim, x, y)) return MP_TOOLRESULT_FAILED;
                if (!cobrar(sim, coste)) return MP_TOOLRESULT_NO_MONEY;
                mp_map_set_tile(sim, x, y, (MapValue)(MPX_T_METRO | MPX_T_BITS));
            }
            *s = (uint8_t)((*s & ~MPX_S_EDIF) | (MPX_E_ESTACION << MPX_S_EDIF_SH) | MPX_S_TUNEL | MPX_S_SUPERF);
            return MP_TOOLRESULT_OK;
        case MPX_H_EST_TREN:          /* D665: sobre una vía del tren (no en un cruce con carretera) */
            if (*v & MPX_V_ETREN) return MP_TOOLRESULT_OK;
            if (!((t >= MP_RAILBASE && t <= MP_LVRAIL10) || t == MP_RAILHPOWERV || t == MP_RAILVPOWERH)) {
                return MP_TOOLRESULT_FAILED;
            }
            if (!cobrar(sim, coste)) return MP_TOOLRESULT_NO_MONEY;
            *v = MPX_V_ETREN;
            return MP_TOOLRESULT_OK;
        case MPX_H_EXCAVAR:
            if (*s == 0) return MP_TOOLRESULT_OK;
            if (!cobrar(sim, coste)) return MP_TOOLRESULT_NO_MONEY;
            /* D669: el edificio se va también de la superficie (su casilla queda libre) */
            if ((*s & MPX_S_SUPERF) && (t == MPX_T_AGUA || t == MPX_T_METRO)) mp_map_set_tile(sim, x, y, MP_DIRT);
            *s = 0;
            return MP_TOOLRESULT_OK;
        case MPX_H_HOTEL:
            return mp_ext_poner_hotel(sim, x, y, coste);
        case MPX_H_SOLAR:
            return mp_ext_poner_solar(sim, x, y, coste);
        case MPX_H_COLEGIO:
        case MPX_H_INSTITUTO:
        case MPX_H_UNIVERSIDAD:
        case MPX_H_BIBLIOTECA:
        case MPX_H_PISTAS:
        case MPX_H_APARCAMIENTO:
            return mp_ext_poner_edif(sim, mp_ext_edif_tipo(tool), x, y);     /* D674 */
        case MPX_H_QUITAR:
            if (*v == 0) return MP_TOOLRESULT_OK;
            if (!cobrar(sim, coste)) return MP_TOOLRESULT_NO_MONEY;
            *v = 0;
            return MP_TOOLRESULT_OK;
        default:
            return MP_TOOLRESULT_FAILED;
    }
}

int mp_ext_herramienta(MpSim *sim, int tool, int x, int y)
{
    int r = aplicar(sim, tool, x, y);
    if (r == MP_TOOLRESULT_OK && sim->ext) {
        mp_ext_fase(sim, 11);           /* las redes cambian ya (también en pausa) */
    }
    return r;
}

void mp_ext_arrastrar(MpSim *sim, int tool, int x0, int y0, int x1, int y1)
{
    int dx = x1 > x0 ? 1 : -1, dy = y1 > y0 ? 1 : -1;

    /* en L: primero en horizontal y luego en vertical (como se tienden las tuberías) */
    aplicar(sim, tool, x0, y0);
    while (x0 != x1) {
        x0 += dx;
        aplicar(sim, tool, x0, y0);
    }
    while (y0 != y1) {
        y0 += dy;
        aplicar(sim, tool, x0, y0);
    }
    if (sim->ext) mp_ext_fase(sim, 11);
}

/* ------------------------------------------------------------------ */
/* Mantenimiento anual                                                  */
/* ------------------------------------------------------------------ */

int mp_ext_mantenimiento(const MpSim *sim)
{
    const MpExt *e = mp_ext(sim);
    int i, total = 0, tubos = 0;
    static const int k_edif[MPX_E_N] = { 0, 40, 15, 80, 30 };

    if (e == NULL) return 0;
    for (i = 0; i < MP_WORLD_W * MP_WORLD_H; i++) {
        uint8_t v = e->via[i], s = e->sub[i];
        if (v) {
            int tipo = v & MPX_V_TIPO;
            total += tipo == MPX_AVENIDA ? 1 : (tipo == MPX_AUTOVIA ? 3 : 0);
            total += (v & MPX_V_SEMAFORO) ? 4 : ((v & MPX_V_ROTONDA) ? 2 : 0);
            total += (v & MPX_V_BUS) ? 6 : 0;
            total += (v & MPX_V_TRANVIA) ? 2 : 0;
            total += (v & MPX_V_PTRANVIA) ? 8 : 0;
            total += (v & MPX_V_ETREN) ? 12 : 0;
        }
        if (s) {
            int ed = (s & MPX_S_EDIF) >> MPX_S_EDIF_SH;
            if (s & MPX_S_TUBO) tubos++;
            if (s & MPX_S_TUNEL) total += 3;
            if (ed < MPX_E_N) total += k_edif[ed];
        }
    }
    /* D669: 25 al año cada central solar; D674: los edificios de la educación y los aparcamientos */
    return total + tubos / 4 + e->n_solares * 25 + mp_ext_edif_mantenimiento(sim);
}

/* ------------------------------------------------------------------ */
/* Vecinos por borde                                                    */
/* ------------------------------------------------------------------ */

static const char *const k_nombres[] = {
    "Valdelobos", "Puerto Claro", "Sierra Alta", "Villanueva", "Riomar", "Campoverde", "Peñaluna", "Fuentesol",
    "Altamira", "Lagoazul", "Robledal", "San Ciprián",
};

/* Cuenta lo que llega a cada borde: la casilla del borde (x = 0, x = 119, y = 0 o y = 99). */
void mp_ext_vecinos(MpSim *sim)
{
    MpExt *e = mp_ext(sim);
    int b, i;

    for (b = 0; b < MPX_NBORDES; b++) {
        int n = (b == MPX_BORDE_N || b == MPX_BORDE_S) ? MP_WORLD_W : MP_WORLD_H;
        memset(e->vecinos[b].conexiones, 0, sizeof(e->vecinos[b].conexiones));
        for (i = 0; i < n; i++) {
            int x = b == MPX_BORDE_E ? MP_WORLD_W - 1 : (b == MPX_BORDE_O ? 0 : i);
            int y = b == MPX_BORDE_S ? MP_WORLD_H - 1 : (b == MPX_BORDE_N ? 0 : i);
            int t = sim->map[x][y] & MP_LOMASK;
            uint8_t s = e->sub[IDX(x, y)];
            if (t >= MP_ROADBASE && t <= MP_LASTROAD) e->vecinos[b].conexiones[MPX_CONEX_CARRETERA]++;
            if (t >= MP_RAILBASE && t <= MP_LASTRAIL) e->vecinos[b].conexiones[MPX_CONEX_TREN]++;
            if (s & MPX_S_TUNEL) e->vecinos[b].conexiones[MPX_CONEX_METRO]++;
            if (s & MPX_S_TUBO) e->vecinos[b].conexiones[MPX_CONEX_TUBERIA]++;
        }
    }
}

/* ------------------------------------------------------------------ */
/* El núcleo: entrada 0 del registro                                    */
/* ------------------------------------------------------------------ */

/* Quita lo que ya no tiene sentido (una parada en una casilla que dejó de ser carretera, por el bulldozer, un
 * incendio o una inundación). El motor no avisa de esos cambios: se repasa en cada ciclo. */
static void limpiar_superficie(MpSim *sim)
{
    MpExt *e = mp_ext(sim);
    int x, y;
    for (x = 0; x < MP_WORLD_W; x++) {
        for (y = 0; y < MP_WORLD_H; y++) {
            uint8_t *v = &e->via[IDX(x, y)];
            if (*v && !tile_carretera(sim->map[x][y])) {
                int t = sim->map[x][y] & MP_LOMASK;      /* D665: la estación de tren vive sobre la vía */
                int via_tren = (t >= MP_RAILBASE && t <= MP_LVRAIL10) || t == MP_RAILHPOWERV || t == MP_RAILVPOWERH;
                *v = via_tren ? (uint8_t)(*v & MPX_V_ETREN) : 0;
            } else if ((*v & MPX_V_CONTROL) && mp_ext_vecinas(sim, x, y, NULL) < 3) {
                *v &= (uint8_t)~MPX_V_CONTROL;              /* ya no es un cruce */
            }
        }
    }
}

static void nucleo_iniciar(MpSim *sim)
{
    MpExt *e = mp_ext(sim);
    int b, n = (int)(sizeof(k_nombres) / sizeof(k_nombres[0])), usado = 0;

    for (b = 0; b < MPX_NBORDES; b++) {
        int k;
        do {
            k = (int)(mp_ext_azar(e) % (uint32_t)n);
        } while (usado & (1 << k));
        usado |= 1 << k;
        snprintf(e->vecinos[b].nombre, sizeof(e->vecinos[b].nombre), "%s", k_nombres[k]);
        e->vecinos[b].poblacion = 20000 + (int32_t)(mp_ext_azar(e) % 180) * 1000;
    }
}

static void nucleo_fase(MpSim *sim, int fase)
{
    MpExt *e = mp_ext(sim);

    if (fase == 0) {
        int mes = (int)((sim->city_time / 4) & 0x7fff);
        if (mes != e->mes_ant) {
            int i;
            for (i = 0; i < MPX_NMODOS; i++) {
                e->viajes_mes[i] = e->viajes[i];
                e->viajes[i] = 0;
            }
            for (i = 0; i < MPX_MAX_LINEAS; i++) {          /* D665: viajes de cada línea */
                e->lineas[i].viajes_mes = e->lineas[i].viajes;
                e->lineas[i].viajes = 0;
            }
            e->coche_mes = e->viajes_coche;
            e->viajes_coche = 0;
            e->sin_destino_mes = e->viajes_sin_destino;     /* D669 */
            e->viajes_sin_destino = 0;
            e->mes_ant = (int16_t)mes;
        }
    } else if (fase == 9) {
        if (sim->city_time % MP_TAX_FREQUENCY == 0) {
            int c = mp_ext_mantenimiento(sim);
            mp_spend(sim, c);
            e->ultimo_cobro = c;
        }
    } else if (fase == 11) {
        mpx_vigilar_superficie(sim);                  /* D669: antes de que el agua y el transporte hagan sus redes */
        limpiar_superficie(sim);
        mp_ext_vecinos(sim);
        e->mantenimiento = mp_ext_mantenimiento(sim);
    }
}

static int nucleo_guardar(MpSim *sim, MpxEscritor *w)
{
    MpExt *e = mp_ext(sim);
    uint8_t b[8], veci[MPX_NBORDES * 48];
    int i, j;

    pon_u32(b, e->azar);
    pon_u32(b + 4, (uint32_t)e->ultimo_cobro);
    memset(veci, 0, sizeof(veci));
    for (i = 0; i < MPX_NBORDES; i++) {
        uint8_t *p = veci + i * 48;
        memcpy(p, e->vecinos[i].nombre, 24);
        pon_u32(p + 24, (uint32_t)e->vecinos[i].poblacion);
        for (j = 0; j < 4; j++) pon_u32(p + 32 + j * 4, (uint32_t)e->vecinos[i].reservado[j]);
    }
    return mpx_seccion(w, "NUCL", 1, b, 8) && mpx_seccion(w, "VIAS", 1, e->via, (uint32_t)(MP_WORLD_W * MP_WORLD_H)) &&
           mpx_seccion(w, "SUBS", 1, e->sub, (uint32_t)(MP_WORLD_W * MP_WORLD_H)) && mpx_seccion(w, "VECI", 1, veci, sizeof(veci));
}

static int nucleo_cargar(MpSim *sim, const char *et, uint16_t ver, const uint8_t *d, uint32_t len)
{
    MpExt *e = mp_ext(sim);
    int i, j;

    if (!memcmp(et, "NUCL", 4)) {
        if (ver == 1 && len >= 8) {
            e->azar = mpx_u32(d);
            e->ultimo_cobro = (int32_t)mpx_u32(d + 4);
        }
        return 1;
    }
    if (!memcmp(et, "VIAS", 4)) {
        if (ver == 1 && len == (uint32_t)(MP_WORLD_W * MP_WORLD_H)) memcpy(e->via, d, len);   /* D666: el tamaño del mundo */
        return 1;
    }
    if (!memcmp(et, "SUBS", 4)) {
        if (ver == 1 && len == (uint32_t)(MP_WORLD_W * MP_WORLD_H)) memcpy(e->sub, d, len);
        return 1;
    }
    if (!memcmp(et, "VECI", 4)) {
        if (ver == 1 && len >= MPX_NBORDES * 48) {
            for (i = 0; i < MPX_NBORDES; i++) {
                const uint8_t *p = d + i * 48;
                memcpy(e->vecinos[i].nombre, p, 24);
                e->vecinos[i].nombre[23] = 0;
                e->vecinos[i].poblacion = (int32_t)mpx_u32(p + 24);
                for (j = 0; j < 4; j++) e->vecinos[i].reservado[j] = (int32_t)mpx_u32(p + 32 + j * 4);
            }
        }
        return 1;
    }
    return 0;
}

const MpxModulo mpx_mod_nucleo = {
    0, "nucleo", N_("Núcleo"), N_("Capas de superficie y subsuelo, vecinos por borde y mantenimiento"),
    nucleo_iniciar, nucleo_fase, NULL, nucleo_guardar, nucleo_cargar, NULL
};

/* ------------------------------------------------------------------ */
/* Ganchos generales del motor: reparten entre los módulos activos      */
/* ------------------------------------------------------------------ */

void mp_ext_fase(MpSim *sim, int fase)
{
    MpExt *e = mp_ext(sim);
    int k;

    for (k = 0; k < mp_ext_n_modulos; k++) {
        const MpxModulo *m = mp_ext_tabla[k];
        if (activo(e, m) && m->fase) m->fase(sim, fase);
    }
}

void mp_ext_tras_suelo(MpSim *sim)
{
    MpExt *e = mp_ext(sim);
    int k;

    if (e == NULL) return;
    for (k = 0; k < mp_ext_n_modulos; k++) {
        const MpxModulo *m = mp_ext_tabla[k];
        if (activo(e, m) && m->tras_suelo) m->tras_suelo(sim);
    }
}

/* Mayor densidad de tráfico alrededor de una zona de 3x3 (bloques de 2x2 del mapa de tráfico). */
static int trafico_alrededor(const MpSim *sim, int cx, int cy)
{
    int dx, dy, m = 0;
    for (dx = -2; dx <= 2; dx += 2) {
        for (dy = -2; dy <= 2; dy += 2) {
            int v = mp_map_world_get(&sim->traffic_density_map, cx + dx, cy + dy);
            if (v > m) m = v;
        }
    }
    return m;
}

int16_t mp_ext_ajuste_zona(MpSim *sim, const MpPosition *pos, int16_t zscore, int tipo)
{
    MpExt *e = mp_ext(sim);
    int32_t z = zscore;

    if (e->recalcular) {
        e->recalcular = 0;
        mp_ext_fase(sim, 11);
    }
    if (e->modulos & MPX_AGUA) {
        if (!e->zona_agua[IDX(pos->pos_x, pos->pos_y)]) {
            /* sin agua crecen menos (no se paran del todo, como sin corriente) */
            z -= tipo == MP_ZT_RESIDENTIAL ? 600 : (tipo == MP_ZT_COMMERCIAL ? 500 : 400);
        }
    }
    if (e->modulos & (MPX_CARRETERAS | MPX_CONTROL | MPX_TRANSPORTE)) {
        /* los atascos alrededor quitan atractivo a la zona. D665: sobre todo a las casas; al comercio y a la industria,
         * que viven del tráfico, solo los atascos fuertes (antes les quitaban lo mismo y no crecían) */
        int t = trafico_alrededor(sim, pos->pos_x, pos->pos_y);
        if (tipo == MP_ZT_RESIDENTIAL) {
            if (t > 140) z -= (t - 140) * 3;
        } else if (t > 200) {
            z -= (t - 200) * 2;
        }
    }
    if (z < -32000) z = -32000;
    if (z > 32000) z = 32000;
    if (e->modulos & MPX_TURISMO) {     /* D666: hoteles y comercio cerca de ellos */
        z = mp_ext_turismo_zona(sim, pos, (int16_t)z, tipo);
    }
    if (e->modulos & MPX_EDUCACION) {   /* D674: viviendas con colegios, institutos... cerca */
        z = mpx_educacion_zona(sim, pos, (int16_t)z, tipo);
    }
    return (int16_t)z;
}
