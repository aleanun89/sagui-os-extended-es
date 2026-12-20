/* SPDX-License-Identifier: GPL-3.0-only */
/* mp_ext_turismo.c
 *
 * Micropolis para SaguiOS (D666) -- dos módulos de ampliación de la economía:
 *
 *   IMPUESTOS POR SECTOR (MPX_IMPUESTOS)
 *     El impuesto único del original se parte en tres: residencial, comercial e industrial. Cada uno mueve la válvula
 *     de demanda de su sector con la misma tabla del original (gancho en setValves) y recauda sobre su parte de la
 *     población (en collectTax: la población total del motor es residentes / 8 + comercio + industria, así que cada
 *     sector paga por su sumando). El impuesto de la ciudad (`city_tax`, el que miran la evaluación y los avisos) pasa
 *     a ser la media ponderada de los tres.
 *
 *   TURISMO (MPX_TURISMO)
 *     - Atractivo (0..100): parques y fuentes, costa (orilla con tierra al lado), bosques, estadios, puertos y
 *       aeropuertos, y el valor medio del suelo; el crimen y la contaminación medios lo bajan.
 *     - Visitantes: los de la propia ciudad (según su población) y los de las ciudades vecinas conectadas por
 *       carretera, tren o metro (ver «vecinos por borde» en mp_ext.h); el aeropuerto los multiplica. Una tasa hotelera
 *       alta espanta a parte de ellos.
 *     - Hoteles: zonas comerciales de 3x3 marcadas como hotel (herramienta MPX_H_HOTEL). Crecen como el comercio pero
 *       según la demanda turística (no la del comercio): si sobran visitantes crecen, si sobran plazas se vacían. Sus
 *       plazas dependen de lo que haya crecido la zona.
 *     - Efectos: la tasa hotelera se cobra con los impuestos (gancho en collectTax); los hoteles con clientes dan valor
 *       al suelo de alrededor y los visitantes animan el comercio cercano a los hoteles.
 *
 * Nada de esto consume el generador aleatorio del motor (el banco diferencial lo vigila con los módulos apagados).
 */

#include "mp_ext.h"
#include "mp_idioma.h"
#include "mp_zone.h"
#include "mp_tool.h"
#include "mp_budget.h"

#include <stdlib.h>
#include <string.h>

#define IDX(x, y) ((x) * MP_WORLD_H + (y))

static void pon_u16(uint8_t *b, uint32_t v) { b[0] = (uint8_t)v; b[1] = (uint8_t)(v >> 8); }
static void pon_u32(uint8_t *b, uint32_t v) { pon_u16(b, v); pon_u16(b + 2, v >> 16); }
static int lee_s16(const uint8_t *p) { return (int16_t)(p[0] | (p[1] << 8)); }

static int acotar(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

/* ================================================================== */
/* Impuestos por sector                                                 */
/* ================================================================== */

static const char *const k_sectores[MPX_NSECTORES] = { N_("Residencial"), N_("Comercial"), N_("Industrial") };

const char *mp_ext_nombre_sector(int sector)
{
    return sector >= 0 && sector < MPX_NSECTORES ? TR(k_sectores[sector]) : "";
}

/* La población de cada sector tal como la suma el motor en `totalPop`. */
static void partes(const MpSim *sim, int32_t p[MPX_NSECTORES])
{
    p[MPX_SECTOR_RES] = sim->res_pop / 8;
    p[MPX_SECTOR_COM] = sim->com_pop;
    p[MPX_SECTOR_IND] = sim->ind_pop;
}

/* El impuesto medio de la ciudad: ponderado por la población de cada sector (o la media simple sin población). */
static void media_ciudad(MpSim *sim)
{
    MpExt *e = mp_ext(sim);
    int32_t p[MPX_NSECTORES], n = 0, s = 0;
    int k;

    partes(sim, p);
    for (k = 0; k < MPX_NSECTORES; k++) {
        n += p[k];
        s += p[k] * e->tasa[k];
    }
    if (n > 0) {
        sim->city_tax = (int16_t)((s + n / 2) / n);
    } else {
        sim->city_tax = (int16_t)((e->tasa[0] + e->tasa[1] + e->tasa[2] + 1) / 3);
    }
}

void mp_ext_poner_tasa(MpSim *sim, int sector, int tasa)
{
    MpExt *e = mp_ext(sim);
    if (e == NULL || !(e->modulos & MPX_IMPUESTOS) || sector < 0 || sector >= MPX_NSECTORES) return;
    e->tasa[sector] = (int16_t)acotar(tasa, 0, MPX_TASA_MAX);
    media_ciudad(sim);
}

void mp_ext_poner_tasa_hotel(MpSim *sim, int tasa)
{
    MpExt *e = mp_ext(sim);
    if (e == NULL) return;
    e->tasa_hotel = (int16_t)acotar(tasa, 0, MPX_TASA_MAX);
}

int mp_ext_tasas(const MpSim *sim, int16_t tasas[MPX_NSECTORES])
{
    const MpExt *e = mp_ext(sim);
    int k;
    if (e == NULL || !(e->modulos & MPX_IMPUESTOS)) return 0;
    for (k = 0; k < MPX_NSECTORES; k++) tasas[k] = e->tasa[k];
    return 1;
}

int32_t mp_ext_recaudacion(const MpSim *sim, int32_t t_clasico, int32_t por_sector[MPX_NSECTORES + 1])
{
    const MpExt *e = mp_ext(sim);
    int32_t t = t_clasico, p[MPX_NSECTORES];
    int k;

    if (por_sector != NULL) {
        for (k = 0; k <= MPX_NSECTORES; k++) por_sector[k] = 0;
    }
    if (e == NULL) return t;
    if (e->modulos & MPX_IMPUESTOS) {
        /* como el original, (población total * valor medio del suelo) / 120 * impuesto, con la población total del
         * censo repartida entre los sectores según su peso (los contadores de cada sector se rehacen a lo largo del
         * ciclo; su proporción vale aunque estén a medias) */
        int32_t base = (int32_t)sim->total_pop * (int32_t)sim->land_value_average / 120, n;
        partes(sim, p);
        n = p[0] + p[1] + p[2];
        t = 0;
        for (k = 0; k < MPX_NSECTORES; k++) {
            int32_t ts = n > 0 ? (int32_t)((int64_t)base * e->tasa[k] * p[k] / n) : base * e->tasa[k] / MPX_NSECTORES;
            if (por_sector != NULL) por_sector[k] = ts;
            t += ts;
        }
    } else if (por_sector != NULL) {
        /* impuesto único: se reparte por la población de cada sector solo para enseñarlo */
        int32_t n;
        partes(sim, p);
        n = p[0] + p[1] + p[2];
        for (k = 0; k < MPX_NSECTORES; k++) por_sector[k] = n > 0 ? (int32_t)((int64_t)t_clasico * p[k] / n) : 0;
    }
    if (e->modulos & MPX_TURISMO) {
        if (por_sector != NULL) por_sector[MPX_NSECTORES] = e->tur_ingreso_ano;
        t += e->tur_ingreso_ano;
    }
    return t;
}

static void impuestos_iniciar(MpSim *sim)
{
    MpExt *e = mp_ext(sim);
    int k;
    for (k = 0; k < MPX_NSECTORES; k++) e->tasa[k] = (int16_t)acotar(sim->city_tax, 0, MPX_TASA_MAX);
}

static void impuestos_fase(MpSim *sim, int fase)
{
    if (fase == 0) media_ciudad(sim);       /* la población cambia: el impuesto medio también */
}

static int impuestos_guardar(MpSim *sim, MpxEscritor *w)
{
    MpExt *e = mp_ext(sim);
    uint8_t b[8];
    int k;
    memset(b, 0, sizeof(b));
    for (k = 0; k < MPX_NSECTORES; k++) pon_u16(b + k * 2, (uint32_t)(uint16_t)e->tasa[k]);
    return mpx_seccion(w, "IMPU", 1, b, sizeof(b));
}

static int impuestos_cargar(MpSim *sim, const char *et, uint16_t ver, const uint8_t *d, uint32_t len)
{
    MpExt *e = mp_ext(sim);
    int k;
    if (memcmp(et, "IMPU", 4) != 0) return 0;
    if (ver == 1 && len >= MPX_NSECTORES * 2) {
        for (k = 0; k < MPX_NSECTORES; k++) e->tasa[k] = (int16_t)acotar(lee_s16(d + k * 2), 0, MPX_TASA_MAX);
    }
    return 1;
}

const MpxModulo mpx_mod_impuestos = {
    MPX_IMPUESTOS, "impuestos", N_("Impuestos por sector"),
    N_("Un impuesto distinto para viviendas, comercio e industria"),
    impuestos_iniciar, impuestos_fase, NULL, impuestos_guardar, impuestos_cargar, NULL
};

/* ================================================================== */
/* Turismo                                                              */
/* ================================================================== */

static int es_centro_com(MapValue v)
{
    int t = v & MP_LOMASK;
    return (v & MP_ZONEBIT) && t >= MP_COMBASE && t <= MP_COMLAST;
}

int mp_ext_hotel_en(const MpSim *sim, int x, int y)
{
    const MpExt *e = mp_ext(sim);
    int i;
    if (e == NULL) return -1;
    for (i = 0; i < e->n_hoteles; i++) {
        if (e->hoteles[i].x == x && e->hoteles[i].y == y) return i;
    }
    return -1;
}

int mp_ext_hotel_de(const MpSim *sim, int x, int y)
{
    const MpExt *e = mp_ext(sim);
    int i;
    if (e == NULL || !(e->modulos & MPX_TURISMO)) return -1;
    for (i = 0; i < e->n_hoteles; i++) {
        if (abs(e->hoteles[i].x - x) <= 1 && abs(e->hoteles[i].y - y) <= 1) return i;
    }
    return -1;
}

int mp_ext_poner_hotel(MpSim *sim, int x, int y, int coste)
{
    MpExt *e = mp_ext(sim);
    int r, extra;

    if (e == NULL || !(e->modulos & MPX_TURISMO)) return MP_TOOLRESULT_FAILED;
    if (mp_ext_hotel_de(sim, x, y) >= 0) return MP_TOOLRESULT_OK;
    if (e->n_hoteles >= MPX_MAX_HOTELES) return MP_TOOLRESULT_FAILED;
    /* una zona comercial vacía se puede convertir en hotel; si no, se pone la zona (la cobra el motor) */
    if (!es_centro_com(sim->map[x][y]) || (sim->map[x][y] & MP_LOMASK) != MP_COMCLR) {
        r = mp_do_tool(sim, MP_TOOL_COMMERCIAL, x, y);
        if (r != MP_TOOLRESULT_OK) return r;
        if (!es_centro_com(sim->map[x][y])) return MP_TOOLRESULT_FAILED;
    }
    extra = coste - 100;                         /* la zona comercial ya cuesta 100 en el motor */
    if (extra > 0) {
        if (extra > sim->total_funds) return MP_TOOLRESULT_NO_MONEY;
        mp_spend(sim, extra);
    }
    memset(&e->hoteles[e->n_hoteles], 0, sizeof(e->hoteles[0]));
    e->hoteles[e->n_hoteles].x = (int16_t)x;
    e->hoteles[e->n_hoteles].y = (int16_t)y;
    e->n_hoteles++;
    return MP_TOOLRESULT_OK;
}

/* Quita los hoteles cuya zona ya no existe (demolida, quemada...). */
static void revisar_hoteles(MpSim *sim, MpExt *e)
{
    int i, j = 0;
    for (i = 0; i < e->n_hoteles; i++) {
        MpxHotel h = e->hoteles[i];
        if (h.x >= 0 && h.y >= 0 && h.x < MP_WORLD_W && h.y < MP_WORLD_H && es_centro_com(sim->map[h.x][h.y])) {
            e->hoteles[j++] = h;
        }
    }
    e->n_hoteles = (int16_t)j;
}

static int es_agua(int t) { return t >= MP_WATER_LOW && t <= MP_WATER_HIGH; }

/* Cuenta lo que atrae visitantes y calcula el atractivo (0..100). */
static void atractivo(MpSim *sim, MpExt *e)
{
    int x, y, parques = 0, costa = 0, bosque = 0, estadios = 0, aeropuertos = 0, puertos = 0, a;

    for (x = 0; x < MP_WORLD_W; x++) {
        for (y = 0; y < MP_WORLD_H; y++) {
            MapValue v = sim->map[x][y];
            int t = v & MP_LOMASK;
            if (t == MP_FOUNTAIN || (t >= MP_WOODS2 && t <= MP_WOODS5)) parques++;
            else if (t >= MP_WOODS_LOW && t <= MP_WOODS) bosque++;
            if (v & MP_ZONEBIT) {
                if (t == MP_STADIUM || t == MP_FULLSTADIUM) estadios++;
                else if (t == MP_AIRPORT) aeropuertos++;
                else if (t == MP_PORT) puertos++;
            }
            /* costa: tierra (no agua) con agua al lado, contada en las casillas de tierra urbanizadas o verdes */
            if (!es_agua(t) && t != MP_DIRT && (x & 1) == 0 && (y & 1) == 0) {
                if ((x > 0 && es_agua(sim->map[x - 1][y] & MP_LOMASK)) ||
                    (x + 1 < MP_WORLD_W && es_agua(sim->map[x + 1][y] & MP_LOMASK)) ||
                    (y > 0 && es_agua(sim->map[x][y - 1] & MP_LOMASK)) ||
                    (y + 1 < MP_WORLD_H && es_agua(sim->map[x][y + 1] & MP_LOMASK))) costa++;
            }
        }
    }
    e->tur_parques = (int16_t)acotar(parques, 0, 32000);
    e->tur_costa = (int16_t)acotar(costa, 0, 32000);
    e->tur_estadios = (int16_t)estadios;
    e->tur_aeropuertos = (int16_t)aeropuertos;
    e->tur_puertos = (int16_t)puertos;

    a = 10;
    a += acotar(parques / 3, 0, 25);
    a += acotar(costa / 4, 0, 20);
    a += acotar(bosque / 120, 0, 8);
    a += acotar(estadios * 10, 0, 20);
    a += acotar(puertos * 4, 0, 8);
    a += acotar(aeropuertos * 6, 0, 12);
    a += acotar(mp_ext_pistas(sim) * 4, 0, 12);     /* D674: pistas deportivas */
    a += acotar(sim->land_value_average / 8, 0, 15);
    a -= acotar(sim->crime_average / 6, 0, 25);
    a -= acotar(sim->pollution_average / 6, 0, 25);
    e->tur_atractivo = (int16_t)acotar(a, 0, 100);
}

/* Plazas de un hotel según lo que ha crecido la zona (población comercial de 0 a 5). */
static int plazas_hotel(const MpSim *sim, const MpxHotel *h)
{
    MapValue v = sim->map[h->x][h->y];
    int pop = (int)mp_get_com_zone_pop((MapTile)(v & MP_LOMASK));
    if (!(v & MP_PWRBIT)) return 0;              /* sin corriente no abre */
    return pop <= 0 ? 0 : 20 + pop * 30;
}

static void calcular(MpSim *sim, MpExt *e)
{
    int32_t demanda, vecinos = 0, plazas = 0, ocupadas, b;
    int i;

    revisar_hoteles(sim, e);
    atractivo(sim, e);

    /* visitantes que quieren dormir aquí cada mes: los de la ciudad y los de los vecinos conectados */
    for (b = 0; b < MPX_NBORDES; b++) {
        const MpxVecino *v = &e->vecinos[b];
        int con = v->conexiones[MPX_CONEX_CARRETERA] + 2 * v->conexiones[MPX_CONEX_TREN] +
                  2 * v->conexiones[MPX_CONEX_METRO];
        if (con > 0) vecinos += v->poblacion / 400 * (con > 4 ? 4 : con) / 4;
    }
    demanda = (int32_t)sim->total_pop / 4 + vecinos + 40;
    if (e->tur_aeropuertos > 0) demanda = demanda * 3 / 2;
    demanda = demanda * e->tur_atractivo / 100;
    demanda = demanda * (100 - 3 * e->tasa_hotel) / 100;   /* la tasa hotelera espanta visitantes */
    if (demanda < 0) demanda = 0;
    e->tur_demanda = demanda;

    for (i = 0; i < e->n_hoteles; i++) {
        e->hoteles[i].plazas = (int16_t)plazas_hotel(sim, &e->hoteles[i]);
        plazas += e->hoteles[i].plazas;
    }
    ocupadas = demanda < plazas ? demanda : plazas;
    for (i = 0; i < e->n_hoteles; i++) {
        e->hoteles[i].ocupadas = (int16_t)(plazas > 0 ? (int32_t)e->hoteles[i].plazas * ocupadas / plazas : 0);
    }
    e->tur_plazas = plazas;
    e->tur_ocupadas = ocupadas;
    e->tur_ocupacion = (int16_t)(plazas > 0 ? ocupadas * 100 / plazas : 0);
    /* al año: 12 meses de plazas ocupadas; la tasa sobre una noche de unos 3 $ */
    e->tur_ingreso_ano = ocupadas * 12 * 3 * e->tasa_hotel / 100;
    e->tur_gasto_ano = ocupadas * 12 * 2;
}

/* Los hoteles en marcha dan valor al suelo de alrededor; el atractivo da algo de valor a la costa. */
static void turismo_suelo(MpSim *sim)
{
    MpExt *e = mp_ext(sim);
    int i, dx, dy;

    calcular(sim, e);
    for (i = 0; i < e->n_hoteles; i++) {
        const MpxHotel *h = &e->hoteles[i];
        int fuerza;
        if (h->plazas <= 0) continue;
        fuerza = 10 + 40 * h->ocupadas / (h->plazas > 0 ? h->plazas : 1);
        for (dx = -8; dx <= 8; dx += 2) {
            for (dy = -8; dy <= 8; dy += 2) {
                int d = abs(dx) + abs(dy), x = h->x + dx, y = h->y + dy, v;
                if (d > 10 || x < 0 || y < 0 || x >= MP_WORLD_W || y >= MP_WORLD_H) continue;
                v = mp_map_world_get(&sim->land_value_map, x, y);
                if (v <= 0) continue;                  /* sin valor: sin urbanizar */
                v += fuerza * (12 - d) / 12;
                mp_map_world_set(&sim->land_value_map, x, y, (int16_t)(v > 250 ? 250 : v));
            }
        }
    }
}

static void turismo_fase(MpSim *sim, int fase)
{
    MpExt *e = mp_ext(sim);
    if (fase == 0) {
        int mes = (int)((sim->city_time / 4) & 0x7fff);
        if (mes % 12 == 0 && sim->city_time % 4 == 0) e->tur_visitantes_ano = 0;
        if (sim->city_time % 4 == 0) e->tur_visitantes_ano += e->tur_ocupadas;
    } else if (fase == 11) {
        calcular(sim, e);
    }
}

/* Gancho de las zonas: los hoteles crecen según la demanda turística; el comercio cerca de hoteles llenos, más. */
int16_t mp_ext_turismo_zona(MpSim *sim, const MpPosition *pos, int16_t zscore, int tipo);
int16_t mp_ext_turismo_zona(MpSim *sim, const MpPosition *pos, int16_t zscore, int tipo)
{
    MpExt *e = mp_ext(sim);
    int32_t z = zscore;
    int h, i;

    if (tipo != MP_ZT_COMMERCIAL) return zscore;
    h = mp_ext_hotel_en(sim, pos->pos_x, pos->pos_y);
    if (h >= 0) {
        /* demanda turística en lugar de la del comercio: con visitantes de sobra crece, con plazas vacías se vacía */
        int32_t libres = e->tur_demanda - e->tur_plazas;
        if (z <= -500) return zscore;             /* sin corriente: como cualquier zona */
        z = libres > 0 ? 300 + (libres > 400 ? 400 : libres) * 4 : -200 + libres * 6;
        if (e->tur_plazas == 0 && e->tur_demanda > 0) z = 1200;
    } else if (e->tur_ocupadas > 0) {
        for (i = 0; i < e->n_hoteles; i++) {
            int d = abs(e->hoteles[i].x - pos->pos_x) + abs(e->hoteles[i].y - pos->pos_y);
            if (d <= 12 && e->hoteles[i].ocupadas > 0) z += 40 + e->hoteles[i].ocupadas;
        }
    }
    if (z < -32000) z = -32000;
    if (z > 32000) z = 32000;
    return (int16_t)z;
}

static void turismo_iniciar(MpSim *sim)
{
    MpExt *e = mp_ext(sim);
    e->tasa_hotel = 6;
    e->n_hoteles = 0;
}

static int turismo_guardar(MpSim *sim, MpxEscritor *w)
{
    MpExt *e = mp_ext(sim);
    uint8_t b[8 + MPX_MAX_HOTELES * 4];
    int i;
    memset(b, 0, sizeof(b));
    pon_u16(b, (uint32_t)(uint16_t)e->tasa_hotel);
    pon_u16(b + 2, (uint32_t)(uint16_t)e->n_hoteles);
    pon_u32(b + 4, (uint32_t)e->tur_visitantes_ano);
    for (i = 0; i < e->n_hoteles; i++) {
        pon_u16(b + 8 + i * 4, (uint32_t)(uint16_t)e->hoteles[i].x);
        pon_u16(b + 10 + i * 4, (uint32_t)(uint16_t)e->hoteles[i].y);
    }
    return mpx_seccion(w, "HOTL", 1, b, (uint32_t)(8 + e->n_hoteles * 4));
}

static int turismo_cargar(MpSim *sim, const char *et, uint16_t ver, const uint8_t *d, uint32_t len)
{
    MpExt *e = mp_ext(sim);
    int i, n;
    if (memcmp(et, "HOTL", 4) != 0) return 0;
    if (ver == 1 && len >= 8) {
        e->tasa_hotel = (int16_t)acotar(lee_s16(d), 0, MPX_TASA_MAX);
        n = lee_s16(d + 2);
        e->tur_visitantes_ano = (int32_t)mpx_u32(d + 4);
        if (n < 0 || n > MPX_MAX_HOTELES || len < (uint32_t)(8 + n * 4)) n = 0;
        e->n_hoteles = 0;
        for (i = 0; i < n; i++) {
            int x = lee_s16(d + 8 + i * 4), y = lee_s16(d + 10 + i * 4);
            if (x < 0 || y < 0 || x >= MP_WORLD_W || y >= MP_WORLD_H) continue;
            memset(&e->hoteles[e->n_hoteles], 0, sizeof(e->hoteles[0]));
            e->hoteles[e->n_hoteles].x = (int16_t)x;
            e->hoteles[e->n_hoteles].y = (int16_t)y;
            e->n_hoteles++;
        }
    }
    return 1;
}

/* Capa del minimapa: los hoteles (llenos en verde, vacíos en rojo) y, en el resto, el valor del suelo atenuado. */
static int capa_turismo(const MpSim *sim, int x, int y)
{
    const MpExt *e = mp_ext(sim);
    int h = mp_ext_hotel_de(sim, x, y);
    if (h >= 0) {
        const MpxHotel *ho = &e->hoteles[h];
        return ho->plazas > 0 ? 128 + 127 * ho->ocupadas / ho->plazas : 0;
    }
    return -1;
}

static const MpxCapa k_capas_turismo[] = {
    { N_("Hoteles"), N_("vacíos"), N_("llenos"), 0xe2553du, 0xf2c14eu, 0x3fd08cu, capa_turismo },
    { NULL, NULL, NULL, 0, 0, 0, NULL }
};

const MpxModulo mpx_mod_turismo = {
    MPX_TURISMO, "turismo", N_("Turismo"),
    N_("Visitantes, hoteles, tasa hotelera y valor del suelo"),
    turismo_iniciar, turismo_fase, turismo_suelo, turismo_guardar, turismo_cargar, k_capas_turismo
};
