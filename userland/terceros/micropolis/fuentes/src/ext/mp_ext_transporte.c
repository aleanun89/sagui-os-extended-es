/* SPDX-License-Identifier: GPL-3.0-only */
/* mp_ext_transporte.c
 *
 * Micropolis para SaguiOS (D664, D665) -- módulo de transporte público: autobús, tranvía, metro y tren.
 *
 * Redes (se recalculan en cada ciclo, en la fase 11):
 *
 *   - Autobús: paradas sobre carreteras (no en autovías).
 *   - Tranvía: vía de tranvía tendida sobre la carretera y paradas sobre la vía.
 *   - Metro: túneles y estaciones en el subsuelo; la boca de cada estación sale a la superficie.
 *   - Tren (D665): estaciones sobre las vías del tren del motor.
 *
 * Flota y líneas (D665): el jugador crea las líneas. Cada una tiene un modo, un modelo de vehículo (tres por modo, con
 * su precio, plazas, velocidad y coste mensual), cuántos vehículos, la tarifa y sus paradas en orden. Funciona si
 * tiene dos paradas de su modo en la misma red y algún vehículo. De ahí salen:
 *
 *   - frecuencia (0..100): de los vehículos y la velocidad frente a lo larga que es la línea;
 *   - capacidad por ciclo: vehículos x plazas x velocidad / 6, repartida entre sus paradas;
 *   - reparto: el % de los viajes de las zonas servidas que la usan (base del modo según la frecuencia, más si la
 *     tarifa es barata y menos si es cara). Esos viajes no pasan por las calles (makeTraffic): menos tráfico;
 *   - valor del suelo alrededor de las paradas (más cuanto mejor es la frecuencia);
 *   - cada año se paga la flota (vehículos x coste mensual x 12) y se cobran los billetes.
 *
 * Cada parada sirve a las casillas que tiene cerca (autobús 4, tranvía 5, tren 8, metro 7); si una casilla está cerca
 * de varias, la sirve la de más capacidad. Las ciudades guardadas antes de las líneas las crean de sus paradas.
 *
 * D669: un viaje solo va en transporte público si su línea lleva a otra parada con una zona del tipo que busca (el
 * motor pide comercio, industria o casas según la zona de salida); si no, va en coche. Las estaciones de metro
 * ocupan su casilla en la superficie (o abren la boca en una calle) y sin calle al lado no funcionan.
 */

#include "mp_ext.h"
#include "mp_idioma.h"
#include "mp_tool.h"
#include "mp_budget.h"
#include "mp_zone.h"

#include <string.h>

#define IDX(x, y) ((x) * MP_WORLD_H + (y))
#define N_CASILLAS (MP_WORLD_W * MP_WORLD_H)

static const int k_radio[MPX_NMODOS] = { 4, 5, 7, 8 };
static const int k_reparto[MPX_NMODOS] = { 35, 50, 65, 60 };
static const int k_valor[MPX_NMODOS] = { 12, 25, 40, 30 };
static const int k_prio[MPX_NMODOS] = { 0, 1, 3, 2 };         /* para la cobertura: autobús < tranvía < tren < metro */
static const int k_tarifa_reparto[MPX_NTARIFAS] = { 15, 0, -15 };
static const int k_tarifa_precio[MPX_NTARIFAS] = { 1, 2, 3 };  /* dólares por viaje */

static const MpxModelo k_modelos[MPX_NMODOS][MPX_MODELOS_POR_MODO] = {
    { { N_("Autobús urbano"), MPX_BUS, 300, 30, 1, 10, N_("Barato y sencillo") },
      { N_("Autobús articulado"), MPX_BUS, 550, 55, 1, 16, N_("Casi el doble de plazas") },
      { N_("Autobús exprés"), MPX_BUS, 480, 30, 2, 15, N_("Pocas paradas, más rápido") } },
    { { N_("Tranvía clásico"), MPX_TRANVIA_M, 900, 80, 1, 25, N_("El de siempre") },
      { N_("Tranvía moderno"), MPX_TRANVIA_M, 1500, 140, 2, 34, N_("Piso bajo, más rápido") },
      { N_("Tranvía doble"), MPX_TRANVIA_M, 2100, 230, 1, 45, N_("Dos coches enganchados") } },
    { { N_("Metro ligero"), MPX_METRO, 2800, 250, 2, 70, N_("Trenes cortos") },
      { N_("Metro clásico"), MPX_METRO, 4200, 520, 2, 105, N_("Mucha capacidad") },
      { N_("Metro automático"), MPX_METRO, 5800, 420, 3, 80, N_("Sin conductor: rápido y barato de mantener") } },
    { { N_("Cercanías"), MPX_TREN, 2400, 320, 2, 60, N_("Para el día a día") },
      { N_("Regional"), MPX_TREN, 3200, 260, 3, 70, N_("Más rápido, menos plazas") },
      { N_("Tren de dos pisos"), MPX_TREN, 4100, 560, 2, 95, N_("El que más gente lleva") } },
};

static const char *const k_nombre_modo[MPX_NMODOS] = { N_("Autobús"), N_("Tranvía"), N_("Metro"), N_("Tren") };

static int16_t g_comp[MP_WORLD_MAX_TILES];
static int32_t g_cola[MP_WORLD_MAX_TILES];   /* D666: índices de hasta 256 x 256 */
static int16_t g_n_en[MP_WORLD_MAX_TILES / 2];

const MpxModelo *mp_ext_modelo(int modo, int m)
{
    if (modo < 0 || modo >= MPX_NMODOS || m < 0 || m >= MPX_MODELOS_POR_MODO) return NULL;
    return &k_modelos[modo][m];
}

const char *mp_ext_nombre_modo(int modo)
{
    return modo >= 0 && modo < MPX_NMODOS ? TR(k_nombre_modo[modo]) : "";
}

static int es_carretera_i(const MpSim *sim, int i)
{
    int t = sim->map_base[i] & MP_LOMASK;     /* map_base va por columnas, como IDX */
    return t >= MP_ROADBASE && t <= MP_LASTROAD;
}

static int es_via_tren_i(const MpSim *sim, int i)
{
    int t = sim->map_base[i] & MP_LOMASK;
    return (t >= MP_RAILBASE && t <= MP_LASTRAIL) || t == MP_RAILHPOWERV || t == MP_RAILVPOWERH;
}

/* ¿La casilla i es parte de la red del modo? */
static int en_red(const MpSim *sim, const MpExt *e, int modo, int i)
{
    switch (modo) {
        case MPX_BUS: return es_carretera_i(sim, i) && (e->via[i] & MPX_V_TIPO) != MPX_AUTOVIA;
        case MPX_TRANVIA_M: return (e->via[i] & MPX_V_TRANVIA) && es_carretera_i(sim, i);
        case MPX_TREN: return es_via_tren_i(sim, i);
        default: return (e->sub[i] & MPX_S_TUNEL) != 0;
    }
}

static int es_parada_i(const MpSim *sim, const MpExt *e, int modo, int i)
{
    switch (modo) {
        case MPX_BUS: return (e->via[i] & MPX_V_BUS) && es_carretera_i(sim, i);
        case MPX_TRANVIA_M: return (e->via[i] & MPX_V_PTRANVIA) && (e->via[i] & MPX_V_TRANVIA) && es_carretera_i(sim, i);
        case MPX_TREN: return (e->via[i] & MPX_V_ETREN) && es_via_tren_i(sim, i);
        default: return ((e->sub[i] & MPX_S_EDIF) >> MPX_S_EDIF_SH) == MPX_E_ESTACION && mp_ext_edificio_funciona(sim, i);
    }
}

/* D669: tipo de destino (MP_ZT_*) de un centro de zona, o -1 (lo mismo que busca `driveDone` del motor). */
static int tipo_destino(MapValue v)
{
    int t = v & MP_LOMASK;
    if (!(v & MP_ZONEBIT)) return -1;
    if (t >= MP_RESBASE && t < MP_HOSPITAL) return MP_ZT_RESIDENTIAL;
    if (t >= MP_COMBASE && t < MP_INDBASE) return MP_ZT_COMMERCIAL;
    if (t >= MP_INDBASE && t < MP_PORTBASE) return MP_ZT_INDUSTRIAL;
    if (t >= MP_PORTBASE && t <= MP_LASTZONE) return MP_ZT_INDUSTRIAL;   /* puerto, aeropuerto, centrales: trabajo */
    return -1;
}

int mp_ext_es_parada(const MpSim *sim, int modo, int x, int y)
{
    const MpExt *e = mp_ext(sim);
    return e != NULL && modo >= 0 && modo < MPX_NMODOS && mp_test_bounds(x, y) && es_parada_i(sim, e, modo, IDX(x, y));
}

/* ------------------------------------------------------------------ */
/* Líneas                                                               */
/* ------------------------------------------------------------------ */

static int linea_ok(const MpExt *e, int l)
{
    return e != NULL && l >= 0 && l < MPX_MAX_LINEAS && e->lineas[l].usada;
}

int mp_ext_linea_nueva(MpSim *sim, int modo)
{
    MpExt *e = mp_ext(sim);
    int l, i, num = 1, libre = -1, colores = 0;

    if (e == NULL || modo < 0 || modo >= MPX_NMODOS) return -1;
    for (l = 0; l < MPX_MAX_LINEAS; l++) {
        if (!e->lineas[l].usada) { if (libre < 0) libre = l; continue; }
        colores |= 1 << (e->lineas[l].color & 15);
    }
    if (libre < 0) return -1;
    for (;; num++) {                       /* el primer número libre del modo */
        int usado = 0;
        for (i = 0; i < MPX_MAX_LINEAS; i++) usado |= e->lineas[i].usada && e->lineas[i].modo == modo && e->lineas[i].numero == num;
        if (!usado) break;
    }
    memset(&e->lineas[libre], 0, sizeof(e->lineas[libre]));
    e->lineas[libre].usada = 1;
    e->lineas[libre].modo = (uint8_t)modo;
    e->lineas[libre].tarifa = MPX_TARIFA_NORMAL;
    e->lineas[libre].numero = (uint8_t)num;
    for (i = 0; i < 16 && (colores & (1 << ((libre + i) & 15))); i++) {}
    e->lineas[libre].color = (uint8_t)((libre + i) & 15);
    return libre;
}

void mp_ext_linea_borrar(MpSim *sim, int l)
{
    MpExt *e = mp_ext(sim);
    if (!linea_ok(e, l)) return;
    mp_ext_linea_vehiculos(sim, l, -(int)e->lineas[l].vehiculos);
    memset(&e->lineas[l], 0, sizeof(e->lineas[l]));
    mp_ext_redes_transporte(sim);
}

int mp_ext_linea_parada(MpSim *sim, int l, int x, int y)
{
    MpExt *e = mp_ext(sim);
    MpxLinea *L;
    int i;

    if (!linea_ok(e, l)) return -1;
    L = &e->lineas[l];
    for (i = 0; i < L->n_paradas; i++) {
        if (L->px[i] == x && L->py[i] == y) {          /* ya estaba: se quita */
            memmove(&L->px[i], &L->px[i + 1], (size_t)(L->n_paradas - i - 1) * sizeof(L->px[0]));
            memmove(&L->py[i], &L->py[i + 1], (size_t)(L->n_paradas - i - 1) * sizeof(L->py[0]));
            L->n_paradas--;
            mp_ext_redes_transporte(sim);
            return 0;
        }
    }
    if (L->n_paradas >= MPX_LINEA_PARADAS || !mp_ext_es_parada(sim, L->modo, x, y)) return -1;
    L->px[L->n_paradas] = (int16_t)x;
    L->py[L->n_paradas] = (int16_t)y;
    L->n_paradas++;
    mp_ext_redes_transporte(sim);
    return 1;
}

int mp_ext_linea_vehiculos(MpSim *sim, int l, int n)
{
    MpExt *e = mp_ext(sim);
    MpxLinea *L;
    const MpxModelo *m;

    if (!linea_ok(e, l)) return MP_TOOLRESULT_FAILED;
    L = &e->lineas[l];
    m = mp_ext_modelo(L->modo, L->modelo);
    if (n > 0) {
        if (L->vehiculos + n > MPX_MAX_VEHICULOS) return MP_TOOLRESULT_FAILED;
        if ((long)m->precio * n > sim->total_funds) return MP_TOOLRESULT_NO_MONEY;
        mp_spend(sim, m->precio * n);
    } else if (n < 0) {
        if (-n > L->vehiculos) n = -(int)L->vehiculos;
        mp_spend(sim, m->precio * n / 2);           /* vender: se recupera la mitad */
    }
    L->vehiculos = (uint8_t)(L->vehiculos + n);
    mp_ext_redes_transporte(sim);
    return MP_TOOLRESULT_OK;
}

int mp_ext_linea_modelo(MpSim *sim, int l, int nuevo)
{
    MpExt *e = mp_ext(sim);
    MpxLinea *L;
    const MpxModelo *a, *b;
    long coste;

    if (!linea_ok(e, l) || nuevo < 0 || nuevo >= MPX_MODELOS_POR_MODO) return MP_TOOLRESULT_FAILED;
    L = &e->lineas[l];
    if (L->modelo == nuevo) return MP_TOOLRESULT_OK;
    a = mp_ext_modelo(L->modo, L->modelo);
    b = mp_ext_modelo(L->modo, nuevo);
    coste = (long)b->precio * L->vehiculos - (long)a->precio * L->vehiculos / 2;
    if (coste > sim->total_funds) return MP_TOOLRESULT_NO_MONEY;
    mp_spend(sim, (int32_t)coste);
    L->modelo = (uint8_t)nuevo;
    mp_ext_redes_transporte(sim);
    return MP_TOOLRESULT_OK;
}

int mp_ext_linea_de(const MpSim *sim, int x, int y)
{
    const MpExt *e = mp_ext(sim);
    int c;
    if (e == NULL || !mp_test_bounds(x, y)) return -1;
    c = e->cob[IDX(x, y)];
    return c < 0 ? -1 : e->paradas[c >> 12][c & 0xfff].linea;
}

/* Dos vehículos del modelo básico (los que se puedan pagar, si se cobra). */
static void dotar(MpSim *sim, MpExt *e, int l, int cobrar)
{
    const MpxModelo *m = mp_ext_modelo(e->lineas[l].modo, 0);
    int n = 2;
    if (cobrar) {
        while (n > 0 && (long)m->precio * n > sim->total_funds) n--;
        if (n > 0) mp_spend(sim, m->precio * n);
    }
    e->lineas[l].vehiculos = (uint8_t)n;
}

/* Paradas del modo que no están en ninguna línea, agrupadas por red: líneas de hasta 16 paradas en cada red con dos
 * paradas libres o más. */
static int en_alguna_linea(const MpExt *e, int modo, int x, int y)
{
    int l, i;
    for (l = 0; l < MPX_MAX_LINEAS; l++) {
        if (!e->lineas[l].usada || e->lineas[l].modo != modo) continue;
        for (i = 0; i < e->lineas[l].n_paradas; i++) if (e->lineas[l].px[i] == x && e->lineas[l].py[i] == y) return 1;
    }
    return 0;
}

static int automaticas(MpSim *sim, int cobrar)
{
    MpExt *e = mp_ext(sim);
    int modo, k, j, l, creadas = 0;

    for (modo = 0; modo < MPX_NMODOS; modo++) {
        for (k = 0; k < e->n_paradas[modo]; k++) {
            const MpxParada *p = &e->paradas[modo][k];
            int libres = 0;
            if (p->comp < 0 || en_alguna_linea(e, modo, p->x, p->y)) continue;
            for (j = k; j < e->n_paradas[modo]; j++) {
                const MpxParada *q = &e->paradas[modo][j];
                libres += q->comp == p->comp && !en_alguna_linea(e, modo, q->x, q->y);
            }
            if (libres < 2) continue;
            l = -1;
            for (j = k; j < e->n_paradas[modo]; j++) {
                const MpxParada *q = &e->paradas[modo][j];
                if (q->comp != p->comp || en_alguna_linea(e, modo, q->x, q->y)) continue;
                if (l < 0 || e->lineas[l].n_paradas >= MPX_LINEA_PARADAS) {    /* llena: otra línea */
                    if (l >= 0) { dotar(sim, e, l, cobrar); creadas++; }
                    l = mp_ext_linea_nueva(sim, modo);
                    if (l < 0) return creadas;
                }
                e->lineas[l].px[e->lineas[l].n_paradas] = q->x;
                e->lineas[l].py[e->lineas[l].n_paradas] = q->y;
                e->lineas[l].n_paradas++;
            }
            if (l >= 0) { dotar(sim, e, l, cobrar); creadas++; }
        }
    }
    return creadas;
}

/* ------------------------------------------------------------------ */
/* Redes                                                                */
/* ------------------------------------------------------------------ */

static void redes_modo(MpSim *sim, MpExt *e, int modo)
{
    int i, nc = 0;

    e->n_paradas[modo] = 0;
    for (i = 0; i < N_CASILLAS; i++) g_comp[i] = -1;

    /* componentes conexas de la red del modo */
    for (i = 0; i < N_CASILLAS; i++) {
        int cab = 0, fin = 0;
        if (g_comp[i] >= 0 || !en_red(sim, e, modo, i)) continue;
        if (nc >= (int)(sizeof(g_n_en) / sizeof(g_n_en[0]))) break;
        g_n_en[nc] = 0;
        g_comp[i] = (int16_t)nc;
        g_cola[fin++] = i;   /* D669: sin recortar a 16 bits (mapas de más de 32767 casillas) */
        while (cab < fin) {
            int c = g_cola[cab++], cx = c / MP_WORLD_H, cy = c % MP_WORLD_H, d;
            static const int8_t ddx[4] = { 0, 1, 0, -1 }, ddy[4] = { -1, 0, 1, 0 };
            for (d = 0; d < 4; d++) {
                int nx = cx + ddx[d], ny = cy + ddy[d], n;
                if (!mp_test_bounds(nx, ny)) continue;
                n = IDX(nx, ny);
                if (g_comp[n] < 0 && en_red(sim, e, modo, n)) {
                    g_comp[n] = (int16_t)nc;
                    g_cola[fin++] = n;
                }
            }
        }
        nc++;
    }

    for (i = 0; i < N_CASILLAS && e->n_paradas[modo] < MPX_MAX_PARADAS; i++) {
        MpxParada *p;
        if (!es_parada_i(sim, e, modo, i)) continue;
        p = &e->paradas[modo][e->n_paradas[modo]++];
        p->x = (int16_t)(i / MP_WORLD_H);
        p->y = (int16_t)(i % MP_WORLD_H);
        p->comp = g_comp[i];
        p->linea = -1;
        p->activa = 0;
        p->plazas = 0;
        p->destinos = 0;
    }
}

/* D669: qué tipos de zona tiene cerca cada parada (su radio de servicio). */
static void destinos_modo(const MpSim *sim, MpExt *e, int modo)
{
    int k, dx, dy, r = k_radio[modo];
    for (k = 0; k < e->n_paradas[modo]; k++) {
        MpxParada *p = &e->paradas[modo][k];
        int m = 0;
        for (dx = -r; dx <= r && m != 7; dx++)
            for (dy = -r; dy <= r; dy++) {
                int t;
                if (!mp_test_bounds(p->x + dx, p->y + dy)) continue;
                t = tipo_destino(sim->map[p->x + dx][p->y + dy]);
                if (t >= 0) m |= 1 << t;
            }
        p->destinos = (int16_t)m;
    }
}

/* D674b: camino más corto por la red del modo entre dos paradas (BFS); añade las casillas a la ruta de la línea. Si no
 * hay camino (o la ruta no cabe) no añade nada: la línea no se dibuja cruzando edificios. */
static void ruta_tramo(const MpSim *sim, const MpExt *e, MpxLinea *L, int modo, int x0, int y0, int x1, int y1)
{
    static int32_t marca[MP_WORLD_MAX_TILES], vez;
    static int32_t cola[MP_WORLD_MAX_TILES];
    static int32_t padre[MP_WORLD_MAX_TILES];
    int a = IDX(x0, y0), b = IDX(x1, y1), q0 = 0, q1 = 0, n, k;
    static const int dx[4] = { 1, -1, 0, 0 }, dy[4] = { 0, 0, 1, -1 };

    if (a == b) return;
    vez++;
    marca[a] = vez; padre[a] = -1; cola[q1++] = a;
    while (q0 < q1 && marca[b] != vez) {
        int c = cola[q0++], cx = c / MP_WORLD_H, cy = c % MP_WORLD_H, d;
        for (d = 0; d < 4; d++) {
            int nx = cx + dx[d], ny = cy + dy[d], i;
            if (!mp_test_bounds(nx, ny)) continue;
            i = IDX(nx, ny);
            if (marca[i] == vez || !en_red(sim, e, modo, i)) continue;
            marca[i] = vez; padre[i] = c; cola[q1++] = i;
        }
    }
    if (marca[b] != vez) return;
    for (n = 0, k = b; k >= 0; k = padre[k]) n++;
    if (L->ruta_n + n + 1 > MPX_RUTA_MAX) return;
    if (L->ruta_n > 0) L->ruta[L->ruta_n++] = 0xffffu;
    L->ruta_n += (int16_t)n;
    for (k = b, n = L->ruta_n - 1; k >= 0; k = padre[k]) L->ruta[n--] = (uint16_t)k;
}

/* Las líneas del modo: qué paradas valen, frecuencia, capacidad y reparto; y qué línea sirve cada parada. */
static void lineas_modo(MpSim *sim, MpExt *e, int modo)
{
    int l, k, i;

    e->n_lineas[modo] = 0;
    for (l = 0; l < MPX_MAX_LINEAS; l++) {
        MpxLinea *L = &e->lineas[l];
        const MpxModelo *m;
        int c0 = -1, largo = 0, ux = -1, uy = -1, vuelta, intervalo, rep;
        if (!L->usada || L->modo != modo) continue;
        m = mp_ext_modelo(modo, L->modelo);
        L->validas = 0;
        L->ruta_n = 0;
        L->destinos[0] = L->destinos[1] = L->destinos[2] = 0;
        for (i = 0; i < L->n_paradas; i++) {
            int x = L->px[i], y = L->py[i], c, j;
            if (!mp_test_bounds(x, y) || !es_parada_i(sim, e, modo, IDX(x, y))) continue;
            c = g_comp[IDX(x, y)];
            if (c0 < 0) c0 = c;
            if (c != c0) continue;
            for (j = 0; j < e->n_paradas[modo]; j++) {        /* D669: los destinos que alcanza la línea */
                const MpxParada *q = &e->paradas[modo][j];
                int d;
                if (q->x != x || q->y != y) continue;
                for (d = 0; d < 3; d++) if (q->destinos & (1 << d)) L->destinos[d]++;
                break;
            }
            if (ux >= 0) {
                largo += (x > ux ? x - ux : ux - x) + (y > uy ? y - uy : uy - y);
                ruta_tramo(sim, e, L, modo, ux, uy, x, y);
            }
            ux = x; uy = y;
            L->validas++;
        }
        L->activa = (int16_t)(L->validas >= 2 && L->vehiculos > 0);
        /* vuelta completa (ida y vuelta) en «casillas», más un poco por parada; el intervalo entre vehículos */
        vuelta = (2 * largo + 4 * L->validas) / m->velocidad;
        intervalo = L->vehiculos > 0 ? vuelta / L->vehiculos : 999;
        L->frecuencia = (int16_t)(L->activa ? 100 * 20 / (20 + intervalo) : 0);
        L->plazas_ciclo = (int16_t)(L->activa ? L->vehiculos * m->plazas * m->velocidad / 6 : 0);
        rep = k_reparto[modo] * (50 + L->frecuencia) / 100 + k_tarifa_reparto[L->tarifa % MPX_NTARIFAS];
        L->reparto = (int16_t)(rep < 5 ? 5 : (rep > 85 ? 85 : rep));
        L->zonas = 0;
        if (L->activa) e->n_lineas[modo]++;
    }
    /* cada parada: la línea activa de más capacidad que pasa por ella */
    for (k = 0; k < e->n_paradas[modo]; k++) {
        MpxParada *p = &e->paradas[modo][k];
        int mejor = -1;
        for (l = 0; l < MPX_MAX_LINEAS; l++) {
            const MpxLinea *L = &e->lineas[l];
            int esta = 0;
            if (!L->usada || L->modo != modo || !L->activa) continue;
            for (i = 0; i < L->n_paradas; i++) esta |= L->px[i] == p->x && L->py[i] == p->y;
            if (esta && (mejor < 0 || L->plazas_ciclo > e->lineas[mejor].plazas_ciclo)) mejor = l;
        }
        p->linea = (int16_t)mejor;
        p->activa = (int16_t)(mejor >= 0);
        if (mejor >= 0) {
            int pl = e->lineas[mejor].plazas_ciclo / (e->lineas[mejor].validas > 0 ? e->lineas[mejor].validas : 1);
            p->plazas = (int16_t)(pl < 1 ? 1 : pl);
        }
    }
}

int mp_ext_lineas_automaticas(MpSim *sim)
{
    MpExt *e = mp_ext(sim);
    int n;
    if (e == NULL || !(e->modulos & MPX_TRANSPORTE)) return 0;
    mp_ext_redes_transporte(sim);
    n = automaticas(sim, 1);
    mp_ext_redes_transporte(sim);
    return n;
}

void mp_ext_redes_transporte(MpSim *sim)
{
    MpExt *e = mp_ext(sim);
    int modo, k, dx, dy, l, x, y;

    if (e == NULL) return;
    for (k = 0; k < N_CASILLAS; k++) e->cob[k] = -1;
    if (!(e->modulos & MPX_TRANSPORTE)) {
        memset(e->n_paradas, 0, sizeof(e->n_paradas));
        memset(e->n_lineas, 0, sizeof(e->n_lineas));
        return;
    }
    if (e->lineas_migrar) {                 /* ciudad de antes de las líneas: se crean de sus paradas, gratis */
        e->lineas_migrar = 0;
        for (modo = 0; modo < MPX_NMODOS; modo++) redes_modo(sim, e, modo);
        automaticas(sim, 0);
    }
    for (modo = 0; modo < MPX_NMODOS; modo++) {
        redes_modo(sim, e, modo);
        destinos_modo(sim, e, modo);
        lineas_modo(sim, e, modo);
    }
    /* cobertura: lo de más capacidad encima */
    for (modo = 0; modo < MPX_NMODOS; modo++) {
        int r = k_radio[modo];
        for (k = 0; k < e->n_paradas[modo]; k++) {
            const MpxParada *p = &e->paradas[modo][k];
            if (!p->activa) continue;
            for (dx = -r; dx <= r; dx++) {
                for (dy = -r; dy <= r; dy++) {
                    int c, cx = p->x + dx, cy = p->y + dy;
                    if (!mp_test_bounds(cx, cy)) continue;
                    c = e->cob[IDX(cx, cy)];
                    if (c < 0 || k_prio[c >> 12] < k_prio[modo]) e->cob[IDX(cx, cy)] = (int16_t)((modo << 12) | k);
                }
            }
        }
    }
    /* zonas servidas por cada línea y coste anual de la flota */
    for (x = 0; x < MP_WORLD_W; x++) {
        for (y = 0; y < MP_WORLD_H; y++) {
            int c = e->cob[IDX(x, y)], ln;
            if (c < 0 || !(sim->map[x][y] & MP_ZONEBIT)) continue;
            ln = e->paradas[c >> 12][c & 0xfff].linea;
            if (ln >= 0) e->lineas[ln].zonas++;
        }
    }
    /* D669: estación de metro sin túnel a ninguna otra */
    if (sim->city_time > 0) {
        for (k = 0; k < e->n_paradas[MPX_METRO]; k++) {
            int j, otra = 0;
            for (j = 0; j < e->n_paradas[MPX_METRO]; j++) otra |= j != k && e->paradas[MPX_METRO][j].comp == e->paradas[MPX_METRO][k].comp;
            if (!otra) {
                mpx_avisar(sim, MPX_AV_ESTACION_SOLA, e->paradas[MPX_METRO][k].x, e->paradas[MPX_METRO][k].y, 0, 1);
                break;
            }
        }
    }
    e->transporte_coste_ano = 0;
    for (l = 0; l < MPX_MAX_LINEAS; l++) {
        const MpxLinea *L = &e->lineas[l];
        if (L->usada) e->transporte_coste_ano += L->vehiculos * mp_ext_modelo(L->modo, L->modelo)->coste_mes * 12;
    }
}

int mp_ext_viaje_publico(MpSim *sim, const MpPosition *zona, int32_t destino)
{
    MpExt *e = mp_ext(sim);
    int c, modo;
    MpxParada *p;
    MpxLinea *L;

    e->credito_paso = 0;
    mpx_aparcamiento_viaje(sim, zona);      /* D674: ¿sale de un comercio o una industria con aparcamiento? */
    if (!(e->modulos & MPX_TRANSPORTE) || !mp_test_bounds(zona->pos_x, zona->pos_y)) {
        e->viajes_coche++;
        return 0;
    }
    c = e->cob[IDX(zona->pos_x, zona->pos_y)];
    if (c < 0) {
        e->viajes_coche++;
        return 0;
    }
    modo = c >> 12;
    p = &e->paradas[modo][c & 0xfff];
    if (!p->activa || p->linea < 0 || p->plazas <= 0) {
        e->viajes_coche++;
        return 0;
    }
    L = &e->lineas[p->linea];
    /* D669: solo se va en transporte público si la línea lleva a otra parada con una zona del tipo que se busca
     * (las de la propia parada no cuentan: a esas se va andando o en coche) */
    if (destino >= 0 && destino < 3 && L->destinos[destino] - ((p->destinos >> destino) & 1) <= 0) {
        e->viajes_sin_destino++;
        e->viajes_coche++;
        return 0;
    }
    if ((int)(mp_ext_azar(e) % 100) >= L->reparto) {
        e->viajes_coche++;
        return 0;
    }
    p->plazas--;
    e->viajes[modo]++;
    e->viajes_total++;
    L->viajes++;
    L->viajes_ano++;
    L->ingresos_ano += k_tarifa_precio[L->tarifa % MPX_NTARIFAS];
    if (modo == MPX_BUS) {
        int t = mp_map_world_get(&sim->traffic_density_map, p->x, p->y) + 8;
        mp_map_world_set(&sim->traffic_density_map, p->x, p->y, (int16_t)(t > 240 ? 240 : t));
    }
    return 1;
}

static void transporte_suelo(MpSim *sim)
{
    MpExt *e = mp_ext(sim);
    int modo, k, bx, by;

    if (!(e->modulos & MPX_TRANSPORTE)) return;
    for (modo = 0; modo < MPX_NMODOS; modo++) {
        int r = k_radio[modo];
        for (k = 0; k < e->n_paradas[modo]; k++) {
            const MpxParada *p = &e->paradas[modo][k];
            int valor;
            if (!p->activa || p->linea < 0) continue;
            /* D665: cuanto más frecuente la línea, más vale el suelo (la mitad con un servicio malo) */
            valor = k_valor[modo] * (50 + e->lineas[p->linea].frecuencia) / 100;
            /* el mapa de valor del suelo va en bloques de 2x2 */
            for (bx = (p->x - r) / 2; bx <= (p->x + r) / 2; bx++) {
                for (by = (p->y - r) / 2; by <= (p->y + r) / 2; by++) {
                    int d, v, ddx = bx * 2 + 1 - p->x, ddy = by * 2 + 1 - p->y;
                    if (bx < 0 || by < 0 || bx >= sim->land_value_map.w || by >= sim->land_value_map.h) continue;
                    v = mp_map_get(&sim->land_value_map, bx, by);
                    if (v <= 0) continue;                   /* solo donde hay ciudad */
                    d = (ddx < 0 ? -ddx : ddx) > (ddy < 0 ? -ddy : ddy) ? (ddx < 0 ? -ddx : ddx) : (ddy < 0 ? -ddy : ddy);
                    if (d > r) continue;
                    v += valor * (r + 1 - d) / (r + 1);
                    mp_map_set(&sim->land_value_map, bx, by, (int16_t)(v > 250 ? 250 : v));
                }
            }
        }
    }
}

/* ------------------------------------------------------------------ */
/* Registro                                                             */
/* ------------------------------------------------------------------ */

static void transporte_fase(MpSim *sim, int fase)
{
    MpExt *e = mp_ext(sim);
    if (fase == 11) {
        mp_ext_redes_transporte(sim);
    } else if (fase == 9 && sim->city_time % MP_TAX_FREQUENCY == 0 && (e->modulos & MPX_TRANSPORTE)) {
        /* D665: cada año, la flota se paga y los billetes se cobran */
        int l, ingresos = 0;
        for (l = 0; l < MPX_MAX_LINEAS; l++) {
            ingresos += e->lineas[l].ingresos_ano;
            e->lineas[l].ingresos_ano = 0;
            e->lineas[l].viajes_ano = 0;
        }
        mp_spend(sim, e->transporte_coste_ano - ingresos);
        e->transporte_ingresos = ingresos;
    }
}

/* LINE v1: por línea 8 bytes (usada, modo, modelo, tarifa, vehículos, color, paradas, número) y las 16 paradas
 * (x, y) en 16 bits. */
#define LINEA_BYTES (8 + MPX_LINEA_PARADAS * 4)

static int transporte_guardar(MpSim *sim, MpxEscritor *w)
{
    MpExt *e = mp_ext(sim);
    uint32_t v = (uint32_t)e->viajes_total;
    uint8_t b[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) };
    static uint8_t lb[MPX_MAX_LINEAS * LINEA_BYTES];
    int l, i;

    for (l = 0; l < MPX_MAX_LINEAS; l++) {
        const MpxLinea *L = &e->lineas[l];
        uint8_t *q = lb + l * LINEA_BYTES;
        q[0] = L->usada; q[1] = L->modo; q[2] = L->modelo; q[3] = L->tarifa;
        q[4] = L->vehiculos; q[5] = L->color; q[6] = L->n_paradas; q[7] = L->numero;
        for (i = 0; i < MPX_LINEA_PARADAS; i++) {
            q[8 + i * 4] = (uint8_t)L->px[i]; q[9 + i * 4] = (uint8_t)(L->px[i] >> 8);
            q[10 + i * 4] = (uint8_t)L->py[i]; q[11 + i * 4] = (uint8_t)(L->py[i] >> 8);
        }
    }
    return mpx_seccion(w, "TRAN", 2, b, 4) && mpx_seccion(w, "LINE", 1, lb, sizeof(lb));
}

static int transporte_cargar(MpSim *sim, const char *et, uint16_t ver, const uint8_t *d, uint32_t len)
{
    MpExt *e = mp_ext(sim);
    if (memcmp(et, "TRAN", 4) == 0) {
        if ((ver == 1 || ver == 2) && len >= 4) e->viajes_total = (int32_t)mpx_u32(d);
        if (ver == 1) e->lineas_migrar = 1;          /* de antes de las líneas: se crean de sus paradas */
        return 1;
    }
    if (memcmp(et, "LINE", 4) == 0) {
        int l, i;
        if (ver != 1) return 1;
        memset(e->lineas, 0, sizeof(e->lineas));
        for (l = 0; l < MPX_MAX_LINEAS && (uint32_t)(l + 1) * LINEA_BYTES <= len; l++) {
            MpxLinea *L = &e->lineas[l];
            const uint8_t *q = d + l * LINEA_BYTES;
            if (!q[0] || q[1] >= MPX_NMODOS) continue;
            L->usada = 1; L->modo = q[1]; L->modelo = (uint8_t)(q[2] % MPX_MODELOS_POR_MODO);
            L->tarifa = (uint8_t)(q[3] % MPX_NTARIFAS); L->vehiculos = q[4] > MPX_MAX_VEHICULOS ? MPX_MAX_VEHICULOS : q[4];
            L->color = (uint8_t)(q[5] & 15); L->n_paradas = q[6] > MPX_LINEA_PARADAS ? MPX_LINEA_PARADAS : q[6];
            L->numero = q[7];
            for (i = 0; i < MPX_LINEA_PARADAS; i++) {
                L->px[i] = (int16_t)(q[8 + i * 4] | q[9 + i * 4] << 8);
                L->py[i] = (int16_t)(q[10 + i * 4] | q[11 + i * 4] << 8);
            }
        }
        e->lineas_migrar = 0;
        return 1;
    }
    return 0;
}

/* Capa del minimapa: qué transporte sirve cada casilla. */
static int capa_transporte(const MpSim *sim, int x, int y)
{
    int m = mp_ext_cobertura(sim, x, y);
    return m < 0 ? -1 : 60 + (m > 2 ? 2 : m) * 95;
}

static const MpxCapa k_capas_transporte[] = {
    { N_("Transporte"), N_("autobús"), N_("metro y tren"), 0x4fbf6au, 0xe8b04au, 0xd65ad8u, capa_transporte },
    { NULL, NULL, NULL, 0, 0, 0, NULL }
};

const MpxModulo mpx_mod_transporte = {
    MPX_TRANSPORTE, "transporte", N_("Transporte público"),
    N_("Autobús, tranvía, metro y tren: líneas, flota y tarifas; menos coches"),
    NULL, transporte_fase, transporte_suelo, transporte_guardar, transporte_cargar, k_capas_transporte
};
