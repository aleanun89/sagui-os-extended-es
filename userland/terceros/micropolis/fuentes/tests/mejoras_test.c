/* SPDX-License-Identifier: GPL-3.0-only */
/* mejoras_test.c
 *
 * Micropolis para SaguiOS (D669) -- prueba de la presencia en la superficie de los edificios del subsuelo, los avisos y
 * consejos de los módulos, los destinos del transporte público y las centrales solares. Sin SDL: solo el motor y los
 * módulos. Uso: mejoras_test haight.cty carpeta_de_salida
 *
 *   superficie  la bomba ocupa su casilla (MPX_T_AGUA, con los bits de edificio), no se construye encima, necesita
 *               calle al lado y tierra libre; la excavadora del motor la derriba y se pierde lo de abajo (aviso); el
 *               fuego también (aviso de pérdida); excavar deja libre la casilla; la estación abre en la acera de una
 *               calle o en un solar; sin calle no funciona; un edificio de un fichero anterior se adopta.
 *   destinos    un viaje solo va en metro si su línea lleva a una zona del tipo que busca.
 *   solar       3x3 casillas del motor, alimenta una zona sin centrales clásicas, menos que el carbón y más en verano,
 *               mantenimiento, derribo (tierra) y fuego (escombros) con aviso, se guarda y se carga.
 *   avisos      los de estado no se repiten en medio año; consejos sobre la red de agua.
 *   clásico     con los módulos apagados nada de esto actúa (la paridad bit a bit la vigila h664).
 */

#include "mp_sim.h"
#include "mp_ext.h"
#include "mp_evaluate.h"
#include "mp_fileio.h"
#include "mp_budget.h"
#include "mp_generate.h"
#include "mp_power.h"
#include "mp_simulate.h"
#include "mp_tool.h"
#include "mp_zone.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fallos;
#define COMPROBAR(c, ...) do { int ok_ = (c); printf(ok_ ? "ok: " : "FALLO: "); printf(__VA_ARGS__); printf("\n"); if (!ok_) fallos++; } while (0)

#define T(s, x, y) ((s)->map[x][y] & MP_LOMASK)

/* Una ciudad vacía (todo tierra) con fondos. */
static MpSim *vacia(uint32_t mods)
{
    MpSim *s = mp_sim_new();
    mp_sim_seed(s, 669);
    s->terrain_tree_level = 0;
    s->terrain_lake_level = 0;
    s->terrain_curve_level = 0;
    s->terrain_create_island = 0;
    mp_generate_map(s, 669);
    s->init_sim_load = 2;
    mp_do_sim_init(s);
    s->enable_disasters = 0;
    mp_set_funds(s, 900000);
    if (mods) mp_ext_activar(s, mods);
    return s;
}

static int contar_avisos(MpSim *s, int codigo, MpxAviso *ultimo)
{
    MpxAviso a;
    int n = 0;
    while (mp_ext_aviso(s, &a)) {
        if (a.codigo == codigo) {
            n++;
            if (ultimo) *ultimo = a;
        }
    }
    return n;
}

static void superficie(void)
{
    MpSim *s = vacia(MPX_AGUA | MPX_TRANSPORTE);
    MpExt *e = mp_ext(s);
    int r, cx = 40, cy = 40;
    MpxAviso av;

    mp_tool_drag(s, MP_TOOL_ROAD, cx - 10, cy, cx + 10, cy);
    contar_avisos(s, 0, NULL);

    /* bomba en un solar con calle al lado */
    r = mp_ext_herramienta(s, MPX_H_BOMBA, cx, cy - 1);
    COMPROBAR(r == MP_TOOLRESULT_OK && T(s, cx, cy - 1) == MPX_T_AGUA && (s->map[cx][cy - 1] & MPX_T_BITS) == MPX_T_BITS &&
              (e->sub[cx * MP_WORLD_H + cy - 1] & MPX_S_SUPERF), "la bomba ocupa su casilla en la superficie (casilla %d)",
              T(s, cx, cy - 1));
    COMPROBAR(mp_ext_herramienta(s, MPX_H_BOMBA, cx + 3, cy - 4) == MP_TOOLRESULT_FAILED, "sin calle al lado no se pone");
    COMPROBAR(mp_ext_herramienta(s, MPX_H_DEPOSITO, cx + 2, cy) == MP_TOOLRESULT_NEED_BULLDOZE,
              "encima de una calle no (es de la estación)");
    r = mp_do_tool(s, MP_TOOL_RESIDENTIAL, cx, cy - 2);
    COMPROBAR(r != MP_TOOLRESULT_OK && T(s, cx, cy - 1) == MPX_T_AGUA, "no se construye una zona encima (%d)", r);
    r = mp_do_tool(s, MP_TOOL_WIRE, cx, cy - 1);
    COMPROBAR(r != MP_TOOLRESULT_OK && T(s, cx, cy - 1) == MPX_T_AGUA, "ni un cable (la nivelación automática no la quita)");

    /* la excavadora del motor la derriba: lo de abajo se pierde (la tubería queda) */
    r = mp_do_tool(s, MP_TOOL_BULLDOZER, cx, cy - 1);
    mp_ext_fase(s, 11);
    COMPROBAR(r == MP_TOOLRESULT_OK && T(s, cx, cy - 1) == MP_DIRT &&
              (e->sub[cx * MP_WORLD_H + cy - 1] & MPX_S_EDIF) == 0 && (e->sub[cx * MP_WORLD_H + cy - 1] & MPX_S_TUBO),
              "la excavadora derriba la bomba y queda la tubería");
    COMPROBAR(contar_avisos(s, MPX_AV_DERRIBADO, &av) == 1 && av.dato == MPX_E_BOMBA && av.x == cx && av.y == cy - 1,
              "con aviso de derribo en su casilla");

    /* el fuego */
    mp_ext_herramienta(s, MPX_H_DEPOSITO, cx + 1, cy - 1);
    mp_map_set_tile(s, cx + 1, cy - 1, MP_FIRE);
    mp_ext_fase(s, 11);
    COMPROBAR((e->sub[(cx + 1) * MP_WORLD_H + cy - 1] & MPX_S_EDIF) == 0 && contar_avisos(s, MPX_AV_QUEMADO, &av) == 1 &&
              av.dato == MPX_E_DEPOSITO, "el depósito se pierde con el fuego (aviso de pérdida)");

    /* excavar deja la casilla libre */
    mp_ext_herramienta(s, MPX_H_DEPURADORA, cx + 2, cy + 1);
    r = mp_ext_herramienta(s, MPX_H_EXCAVAR, cx + 2, cy + 1);
    COMPROBAR(r == MP_TOOLRESULT_OK && T(s, cx + 2, cy + 1) == MP_DIRT && e->sub[(cx + 2) * MP_WORLD_H + cy + 1] == 0,
              "excavar quita el edificio de abajo y deja libre la casilla de arriba");
    COMPROBAR(contar_avisos(s, MPX_AV_DERRIBADO, NULL) == 0, "sin aviso al excavarlo uno mismo");

    /* estación: en la acera de una calle o en un solar con calle */
    r = mp_ext_herramienta(s, MPX_H_ESTACION, cx - 5, cy);
    COMPROBAR(r == MP_TOOLRESULT_OK && mp_ext_es_carretera(s, cx - 5, cy) && mp_ext_es_parada(s, MPX_METRO, cx - 5, cy),
              "estación con la boca en la acera: la calle sigue");
    r = mp_ext_herramienta(s, MPX_H_ESTACION, cx + 5, cy + 1);
    COMPROBAR(r == MP_TOOLRESULT_OK && T(s, cx + 5, cy + 1) == MPX_T_METRO, "estación en un solar junto a la calle");
    /* sin calle no funciona: se quita la calle de al lado */
    mp_do_tool(s, MP_TOOL_BULLDOZER, cx + 5, cy);
    mp_ext_fase(s, 11);
    COMPROBAR(!mp_ext_es_parada(s, MPX_METRO, cx + 5, cy + 1) && T(s, cx + 5, cy + 1) == MPX_T_METRO,
              "sin calle al lado la estación no funciona (pero sigue)");
    COMPROBAR(contar_avisos(s, MPX_AV_SIN_CALLE, &av) == 0 || av.dato == MPX_E_ESTACION, "aviso de que le falta la calle");
    s->city_time = 100;
    mp_ext_fase(s, 11);
    COMPROBAR(contar_avisos(s, MPX_AV_SIN_CALLE, &av) == 1 && av.dato == MPX_E_ESTACION, "se avisa: sin calle (%d)", av.dato);
    mp_ext_fase(s, 11);
    s->city_time = 110;
    mp_ext_fase(s, 11);
    COMPROBAR(contar_avisos(s, MPX_AV_SIN_CALLE, NULL) == 0, "un aviso de estado no se repite en medio año");
    s->city_time = 130;
    mp_ext_fase(s, 11);
    COMPROBAR(contar_avisos(s, MPX_AV_SIN_CALLE, NULL) == 1, "pasado medio año se repite");
    /* derribar la calle bajo la boca de la acera la pierde */
    mp_do_tool(s, MP_TOOL_BULLDOZER, cx - 5, cy);
    mp_ext_fase(s, 11);
    COMPROBAR((e->sub[(cx - 5) * MP_WORLD_H + cy] & MPX_S_EDIF) == 0 && (e->sub[(cx - 5) * MP_WORLD_H + cy] & MPX_S_TUNEL),
              "sin la calle, la boca de la acera se pierde (el túnel queda)");

    /* un edificio de un fichero anterior (sin la marca) en un solar con calle se adopta */
    e->sub[(cx - 2) * MP_WORLD_H + cy + 1] = (uint8_t)((MPX_E_BOMBA << MPX_S_EDIF_SH) | MPX_S_TUBO);
    e->sub[(cx - 2) * MP_WORLD_H + cy + 5] = (uint8_t)((MPX_E_DEPOSITO << MPX_S_EDIF_SH) | MPX_S_TUBO);   /* sin calle */
    mp_ext_fase(s, 11);
    COMPROBAR(T(s, cx - 2, cy + 1) == MPX_T_AGUA && (e->sub[(cx - 2) * MP_WORLD_H + cy + 1] & MPX_S_SUPERF),
              "un edificio de antes con calle al lado se adopta");
    COMPROBAR(T(s, cx - 2, cy + 5) == MP_DIRT && mp_ext_edificio_funciona(s, (cx - 2) * MP_WORLD_H + cy + 5),
              "uno sin calle sigue como antes (funciona, sin casilla arriba)");
    mp_sim_free(s);
}

static void destinos(void)
{
    MpSim *s = vacia(MPX_TRANSPORTE);
    MpExt *e = mp_ext(s);
    MpPosition z = { 20, 22 };
    int l, i, si = 0, no = 0;

    /* casas al oeste, comercio al este, cada una con su calle y una estación; un túnel entre las dos */
    mp_tool_drag(s, MP_TOOL_ROAD, 15, 20, 75, 20);
    mp_do_tool(s, MP_TOOL_RESIDENTIAL, 20, 22);
    mp_do_tool(s, MP_TOOL_COMMERCIAL, 70, 22);
    mp_ext_herramienta(s, MPX_H_ESTACION, 20, 20);
    mp_ext_herramienta(s, MPX_H_ESTACION, 70, 20);
    mp_ext_arrastrar(s, MPX_H_TUNEL, 20, 20, 70, 20);
    l = mp_ext_linea_nueva(s, MPX_METRO);
    mp_ext_linea_parada(s, l, 20, 20);
    mp_ext_linea_parada(s, l, 70, 20);
    mp_ext_linea_vehiculos(s, l, 6);
    e->lineas[l].tarifa = MPX_TARIFA_BARATA;
    mp_ext_fase(s, 11);
    COMPROBAR(e->lineas[l].activa && e->lineas[l].destinos[MP_ZT_COMMERCIAL] == 1 && e->lineas[l].destinos[MP_ZT_RESIDENTIAL] == 1 &&
              e->lineas[l].destinos[MP_ZT_INDUSTRIAL] == 0, "la línea sabe qué zonas tiene cerca de cada parada (C %d, R %d, I %d)",
              e->lineas[l].destinos[MP_ZT_COMMERCIAL], e->lineas[l].destinos[MP_ZT_RESIDENTIAL],
              e->lineas[l].destinos[MP_ZT_INDUSTRIAL]);
    for (i = 0; i < 40; i++) {
        mp_ext_fase(s, 11);                       /* plazas de nuevo */
        si += mp_ext_viaje_publico(s, &z, MP_ZT_COMMERCIAL);
        no += mp_ext_viaje_publico(s, &z, MP_ZT_INDUSTRIAL);
    }
    COMPROBAR(si > 0, "de las casas al comercio se va en metro (%d de 40)", si);
    COMPROBAR(no == 0 && e->viajes_sin_destino >= 40, "a la industria no, que la línea no lleva (%d, %d sin destino)", no,
              e->viajes_sin_destino);
    COMPROBAR(mp_ext_viaje_publico(s, &z, MP_ZT_RESIDENTIAL) == 0, "ni a las casas de su propia parada");
    mp_sim_free(s);
}

/* D674b: la ruta dibujada de una línea sigue las calles (casilla a casilla) y no cruza lo que hay entre las paradas. */
static void rutas(void)
{
    MpSim *s = vacia(MPX_TRANSPORTE);
    MpExt *e = mp_ext(s);
    int l, i, ok = 1, vecinas = 1, n = 0, giros = 0;

    /* una calle en L y una manzana de casas dentro de la L: la recta entre paradas la cruzaría */
    mp_tool_drag(s, MP_TOOL_ROAD, 20, 20, 50, 20);
    mp_tool_drag(s, MP_TOOL_ROAD, 50, 20, 50, 50);
    mp_do_tool(s, MP_TOOL_RESIDENTIAL, 30, 30);
    mp_ext_herramienta(s, MPX_H_PARADA_BUS, 20, 20);
    mp_ext_herramienta(s, MPX_H_PARADA_BUS, 50, 50);
    l = mp_ext_linea_nueva(s, MPX_BUS);
    mp_ext_linea_parada(s, l, 20, 20);
    mp_ext_linea_parada(s, l, 50, 50);
    mp_ext_linea_vehiculos(s, l, 3);
    mp_ext_fase(s, 11);
    COMPROBAR(e->lineas[l].activa && e->lineas[l].ruta_n == 61, "la ruta recorre la calle de una parada a la otra (%d casillas)", e->lineas[l].ruta_n);
    for (i = 0; i < e->lineas[l].ruta_n; i++) {
        int x = e->lineas[l].ruta[i] / MP_WORLD_H, y = e->lineas[l].ruta[i] % MP_WORLD_H;
        ok &= mp_ext_es_carretera(s, x, y);
        if (i > 0) {
            int px = e->lineas[l].ruta[i - 1] / MP_WORLD_H, py = e->lineas[l].ruta[i - 1] % MP_WORLD_H;
            vecinas &= abs(px - x) + abs(py - y) == 1;
            n++;
        }
        giros += (x == 50 && y == 20);
    }
    COMPROBAR(ok && vecinas && n == 60 && giros == 1, "todas las casillas son calle, contiguas, y pasa por la esquina (%d)", n);
    /* sin camino entre las paradas no hay ruta: nunca una recta por encima de los edificios */
    mp_tool_drag(s, MP_TOOL_ROAD, 10, 60, 40, 60);
    mp_ext_herramienta(s, MPX_H_PARADA_BUS, 10, 60);
    mp_ext_linea_parada(s, l, 10, 60);
    mp_ext_fase(s, 11);
    COMPROBAR(e->lineas[l].ruta_n == 61, "una parada en otra red no añade tramo (%d)", e->lineas[l].ruta_n);
    mp_sim_free(s);
}

/* D674b: el censo que ve el cliente no baja a un parcial a mitad de ciclo y las tres cifras suman la poblacion mostrada. */
static void censo(const char *ciudad)
{
    MpSim *s = mp_sim_new();
    int i, ciclos = 0, estable = 1, suma = 1, parcial_visto = 0, hab_ok = 1;
    int16_t ref;

    if (s == NULL || !mp_load_file(s, ciudad)) {
        COMPROBAR(0, "carga %s", ciudad);
        return;
    }
    mp_sim_set_speed(s, 3);
    COMPROBAR(s->censo_res > 0 && s->censo_res == s->res_pop, "recien cargada, la copia del censo es la completa (%d)",
              (int)mp_poblacion_censada(s));
    ref = s->censo_res;
    for (i = 0; i < 16 * 3; i++) {
        int f = s->phase_cycle & 15;      /* la fase que se va a ejecutar */
        int32_t tot = mp_poblacion_censada(s);
        if (s->censo_res != ref) estable = 0;                    /* solo cambia al ejecutar la fase 9 */
        if (f >= 2 && f <= 8 && s->res_pop < s->censo_res) parcial_visto++;   /* lo que veria la tarjeta con res_pop */
        suma &= (s->censo_res * 20 + s->censo_com * 160 + s->censo_ind * 160) == tot;
        hab_ok &= tot > 0;
        mp_sim_frame(s);
        if (f == 9) { ref = s->censo_res; ciclos++; }
    }
    COMPROBAR(ciclos >= 2, "se avanzan al menos dos ciclos completos fase a fase (%d)", ciclos);
    COMPROBAR(estable, "a mitad de ciclo la tarjeta no baja a un parcial (la copia solo cambia al acabar el recorrido)");
    COMPROBAR(parcial_visto > 0, "con res_pop la tarjeta si bajaria a un parcial a mitad de ciclo (%d fases lo veian)", parcial_visto);
    COMPROBAR(suma && hab_ok, "en todas las fases las tres cifras suman la poblacion mostrada");
    mp_sim_free(s);
}

static void solar(const char *salida)
{
    MpSim *s = vacia(MPX_SOLAR), *c;
    MpExt *e = mp_ext(s);
    int r, x, y, buenas = 1, mant0;
    char ruta[512];
    MpxAviso av;

    COMPROBAR(mp_ext_solar_mes(6) > mp_ext_solar_mes(11) && mp_ext_solar_mes(6) < MP_COAL_POWER_STRENGTH,
              "más en verano que en invierno (%d frente a %d) y menos que el carbón (%d)", mp_ext_solar_mes(6),
              mp_ext_solar_mes(11), MP_COAL_POWER_STRENGTH);
    mant0 = mp_ext_mantenimiento(s);
    r = mp_ext_herramienta(s, MPX_H_SOLAR, 30, 30);
    for (x = 29; x <= 31; x++)
        for (y = 29; y <= 31; y++) buenas &= T(s, x, y) == MPX_T_SOLAR && (s->map[x][y] & MP_CONDBIT);
    COMPROBAR(r == MP_TOOLRESULT_OK && buenas && e->n_solares == 1, "la central solar ocupa 3x3 casillas conductoras");
    COMPROBAR(mp_ext_herramienta(s, MPX_H_SOLAR, 31, 31) == MP_TOOLRESULT_NEED_BULLDOZE, "no se pisan dos centrales");
    COMPROBAR(mp_do_tool(s, MP_TOOL_COMMERCIAL, 31, 32) != MP_TOOLRESULT_OK, "ni una zona encima");
    COMPROBAR(mp_ext_mantenimiento(s) == mant0 + 25, "mantenimiento: 25 al año (%d)", mp_ext_mantenimiento(s) - mant0);

    /* una zona pegada, sin ninguna central clásica: tiene corriente */
    mp_do_tool(s, MP_TOOL_RESIDENTIAL, 33, 30);
    s->power_stack_pointer = 0;
    mp_do_power_scan(s);
    COMPROBAR(s->coal_power_pop + s->nuclear_power_pop == 0 && mp_map_world_get(&s->power_grid_map, 33, 30) &&
              mp_ext_centrales(s) == 1, "la zona de al lado tiene corriente solo con la solar");
    {   /* sin el módulo, la misma ciudad no la tiene */
        void *ext = s->ext;
        s->ext = NULL;
        s->power_stack_pointer = 0;
        mp_do_power_scan(s);
        COMPROBAR(!mp_map_world_get(&s->power_grid_map, 33, 30), "en el modo clásico no hay corriente");
        s->ext = ext;
    }

    /* se guarda y se carga */
    snprintf(ruta, sizeof(ruta), "%s/solar.cty", salida);
    COMPROBAR(mp_save_file(s, ruta), "se guarda con la central solar");
    c = mp_sim_new();
    COMPROBAR(mp_load_file(c, ruta) && c->ext && mp_ext(c)->n_solares == 1 && mp_ext(c)->solares[0].x == 30 &&
              T(c, 30, 30) == MPX_T_SOLAR, "y se carga (sección SOLA)");
    mp_sim_free(c);

    /* derribo: queda tierra; fuego: escombros */
    contar_avisos(s, 0, NULL);
    mp_do_tool(s, MP_TOOL_BULLDOZER, 29, 29);
    mp_ext_fase(s, 11);
    COMPROBAR(e->n_solares == 0 && T(s, 31, 31) == MP_DIRT && contar_avisos(s, MPX_AV_SOLAR_PERDIDA, &av) == 1 && av.dato == 1,
              "la excavadora la derriba entera (tierra, aviso de derribo)");
    mp_ext_herramienta(s, MPX_H_SOLAR, 30, 30);
    mp_map_set_tile(s, 30, 29, MP_FIRE);
    mp_ext_fase(s, 11);
    COMPROBAR(e->n_solares == 0 && T(s, 31, 31) >= MP_RUBBLE && T(s, 31, 31) <= MP_LASTRUBBLE &&
              contar_avisos(s, MPX_AV_SOLAR_PERDIDA, &av) == 1 && av.dato == 0, "con fuego se pierde (escombros, aviso)");
    mp_sim_free(s);
}

static void consejos(void)
{
    MpSim *s = vacia(MPX_AGUA);
    int x = -9, y = -9;
    const char *t;
    mp_tool_drag(s, MP_TOOL_ROAD, 20, 40, 60, 40);
    mp_do_tool(s, MP_TOOL_RESIDENTIAL, 30, 42);
    mp_do_tool(s, MP_TOOL_RESIDENTIAL, 34, 42);
    mp_ext_fase(s, 11);
    t = mp_ext_consejo(s, 0, &x, &y);
    COMPROBAR(t != NULL && strstr(t, "2 zonas sin agua") && x == 30 && y == 42, "consejo: tubería donde faltan (%s)", t ? t : "-");
    mp_ext_arrastrar(s, MPX_H_TUBERIA, 30, 43, 40, 43);
    mp_ext_herramienta(s, MPX_H_BOMBA, 41, 41);          /* sin corriente cerca */
    mp_ext_arrastrar(s, MPX_H_TUBERIA, 41, 41, 41, 43);
    t = mp_ext_consejo(s, 0, &x, &y);
    COMPROBAR(t != NULL && strstr(t, "corriente") && x == 41 && y == 41, "consejo: a la bomba le falta corriente (%s)", t ? t : "-");
    mp_sim_free(s);
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "uso: mejoras_test ciudad.cty salida\n");
        return 2;
    }
    superficie();
    destinos();
    rutas();
    censo(argv[1]);
    solar(argv[2]);
    consejos();
    printf(fallos ? "MEJORAS: %d fallos\n" : "MEJORAS OK\n", fallos);
    return fallos ? 1 : 0;
}
