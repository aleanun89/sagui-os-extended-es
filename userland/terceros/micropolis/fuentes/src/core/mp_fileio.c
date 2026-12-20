/* mp_fileio.c
 *
 * Micropolis C -- lectura y escritura de ciudades y escenarios (fileio.cpp).
 *
 * Port de MicropolisCore/src/MicropolisEngine/src/fileio.cpp (523 lineas).
 *
 * PARIDAD
 * -------
 * El formato de fichero es el del original y no se puede cambiar: las
 * ciudades guardadas por el original se cargan aqui y viceversa.
 *
 * QUIRKS
 * ------
 *   1. El fichero DEBE medir exactamente 27120 bytes; si no, la carga falla
 *      (fileio.cpp:234).
 *   2. `miscHist` guarda algunos valores de 32 bits haciendo PUNNING: los
 *      fondos en los indices 50..51, el tiempo de ciudad en 8..9 y los
 *      porcentajes de financiacion en 58..59, 60..61 y 62..63. El punning
 *      depende del orden de bytes: en little-endian (todos los sistemas que
 *      nos interesan) el indice 50 es la parte baja.
 *   3. `loadFile()` calcula los porcentajes de financiacion DOS veces
 *      (fileio.cpp:285-305): la primera con `HALF_SWAP_LONGS()` y la segunda
 *      sin ella. En little-endian `HALF_SWAP_LONGS()` no hace nada, asi que
 *      el resultado es el mismo. Se replica la segunda asignacion, que es la
 *      que queda.
 *   4. `loadFile()` pone `initSimLoad = 1` (ciudad recien cargada, no nueva)
 *      y `doInitialEval = false`, y termina con `doSimInit()`.
 *   5. `loadScenario()` NO comprueba el resultado de `loadFileDir()`: si el
 *      fichero de recursos no esta, la ciudad se queda vacia pero la funcion
 *      no lo indica.
 *   6. `loadScenario()` acota el escenario: si no esta entre
 *      `SC_DULLSVILLE` y `SC_RIO`, usa Dullsville.
 *   7. `loadScenario()` NO fija `initSimLoad` antes de `doSimInit()`, pero lo
 *      deja a 1 explicitamente justo antes.
 *   8. ORDEN DE BYTES (QUIRK IMPORTANTE). El upstream define `IS_INTEL` de
 *      forma INCONDICIONAL en `micropolis.h:116`:
 *
 *          #define IS_INTEL 1
 *
 *      asi que `SWAP_SHORTS` y `HALF_SWAP_LONGS` estan ACTIVAS en cualquier
 *      plataforma (fileio.cpp:75-150):
 *
 *        - `load_short()` intercambia los bytes de cada `short` LEIDO.
 *        - `save_short()` intercambia los bytes de cada `short` ESCRITO.
 *        - `HALF_SWAP_LONGS()` intercambia las dos mitades de 16 bits de un
 *          `long` de 32 bits (no los bytes, las MITADES).
 *
 *      Es decir: el formato de fichero del upstream es de `short` en orden
 *      BIG-ENDIAN. El port replica este comportamiento exactamente.
 *
 *      El half-swap de los `long` solo afecta al PUNNING de `miscHist`: el
 *      valor de 32 bits se lee/escribe en memoria y luego se intercambian sus
 *      dos mitades de 16 bits (no sus bytes). Ver `mp_half_swap_long()`.
 */

#include "mp_fileio.h"

#include "mp_budget.h"
#include "mp_simulate.h"
#include "mp_update.h"
#include "mp_util.h"
#include "mp_ext.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/**
 * Tamano exacto de un fichero de ciudad, en bytes.
 *
 * 6 historiales de 240 shorts + miscHist de 120 shorts + 12000 tiles.
 */
#define MP_CITY_FILE_SIZE 27120

/**
 * D666: cabecera de una ciudad que no mide 120 x 100: «MPXG», version (u16 = 1), ancho y alto (u16, little-endian) y
 * relleno hasta 16 bytes. Detras va lo mismo que en la clasica (historiales y mapa, este de ancho x alto) y, si la
 * ciudad tiene modulos, su bloque «MPXT». Una ciudad clasica no lleva cabecera y no cambia.
 */
#define MP_TAMANO_MAGIA "MPXG"
#define MP_TAMANO_CAB 16

/** Numero de muestras de cada historial en el fichero. */
#define MP_FILE_HIST_SAMPLES 240

/** Numero de muestras de `miscHist` en el fichero. */
#define MP_FILE_MISC_SAMPLES 120

/**
 * Intercambia los bytes de cada `short` del buffer.
 *
 * Port de `swap_shorts()` (fileio.cpp:96).
 *
 * El upstream la usa SIEMPRE: `micropolis.h:116` define `IS_INTEL` de forma
 * incondicional, de modo que `SWAP_SHORTS` no es la macro vacia de la rama
 * `#else` (fileio.cpp:138) sino la llamada real. El formato de fichero del
 * upstream es, por tanto, de `short` en orden big-endian.
 *
 * @param buf Buffer a intercambiar.
 * @param len Numero de shorts.
 */
static void mp_swap_shorts(int16_t *buf, int32_t len)
{
    int32_t i;

    for (i = 0; i < len; i++) {
        uint16_t v = (uint16_t)buf[i];
        buf[i] = (int16_t)(((v & 0x00ffu) << 8) | ((v & 0xff00u) >> 8));
    }
}

/**
 * Intercambia las dos mitades de 16 bits de un valor de 32 bits.
 *
 * Port de `half_swap_longs()` (fileio.cpp:113) aplicado a un solo valor.
 *
 * OJO: esto NO es un intercambio de bytes, es un intercambio de MITADES: los
 * 16 bits bajos pasan a ser los altos y viceversa. Es lo que hace el upstream
 * con `HALF_SWAP_LONGS()` sobre los `long` de 32 bits (`-m32`).
 *
 * @param value Valor de 32 bits.
 * @return El valor con las dos mitades intercambiadas.
 */
static uint32_t mp_half_swap_long(uint32_t value)
{
    return ((value & 0x0000ffffu) << 16) | ((value & 0xffff0000u) >> 16);
}

/**
 * Lee un array de shorts de un fichero.
 *
 * Port de `load_short()` (fileio.cpp:161).
 *
 * @param buf  Destino.
 * @param len  Numero de shorts.
 * @param f    Fichero.
 * @return 1 si se leyeron todos, 0 si no.
 */
static int mp_load_short(int16_t *buf, int32_t len, FILE *f)
{
    size_t result = fread(buf, sizeof(int16_t), (size_t)len, f);

    if ((int32_t)result != len) {
        return 0;
    }

    /* `SWAP_SHORTS` esta ACTIVA porque `IS_INTEL` esta definido sin
     * condiciones (fileio.cpp:75-82). */
    mp_swap_shorts(buf, len);

    return 1;
}

/**
 * Escribe un array de shorts en un fichero.
 *
 * Port de `save_short()` (fileio.cpp:184).
 *
 * @param buf  Origen.
 * @param len  Numero de shorts.
 * @param f    Fichero.
 * @return 1 si se escribieron todos, 0 si no.
 */
static int mp_save_short(int16_t *buf, int32_t len, FILE *f)
{
    /* `SWAP_SHORTS` esta ACTIVA: se intercambian los bytes ANTES de
     * escribir ("to MAC") y DESPUES ("back to intel"), de modo que el buffer
     * en memoria queda igual que estaba. */
    mp_swap_shorts(buf, len);

    if ((int32_t)fwrite(buf, sizeof(int16_t), (size_t)len, f) != len) {
        mp_swap_shorts(buf, len);
        return 0;
    }

    mp_swap_shorts(buf, len);

    return 1;
}

/**
 * Lee un valor de 32 bits del historial auxiliar (punning).
 *
 * Equivalente a `*(Quad *)(miscHist + indice)`.
 *
 * @param sim    Simulador.
 * @param indice Indice (en shorts) dentro de `misc_hist`.
 * @return El valor de 32 bits.
 */
static uint32_t mp_misc_hist_quad(const MpSim *sim, int32_t indice)
{
    uint32_t value;

    /* El original hace `*(Quad *)(miscHist + indice)`: en little-endian el
     * indice es la parte baja del valor. */
    memcpy(&value, &sim->misc_hist[indice], sizeof(value));

    return value;
}

/**
 * Escribe un valor de 32 bits en el historial auxiliar (punning).
 *
 * Equivalente a `*(Quad *)(miscHist + indice) = valor`.
 *
 * @param sim    Simulador.
 * @param indice Indice (en shorts) dentro de `misc_hist`.
 * @param value  Valor a escribir.
 */
static void mp_misc_hist_set_quad(MpSim *sim, int32_t indice, uint32_t value)
{
    memcpy(&sim->misc_hist[indice], &value, sizeof(value));
}

int mp_load_file_dir(MpSim *sim, const char *filename, const char *dir)
{
    char *path = NULL;
    FILE *f;
    long size;

    /* Si hace falta, construir la ruta del fichero. */
    if (dir != NULL) {
        size_t len = strlen(dir) + 1 + strlen(filename) + 1;
        path = (char *)malloc(len);
        if (path == NULL) {
            return 0;
        }
        sprintf(path, "%s/%s", dir, filename);
        filename = path;
    }

    /* Abrir el fichero. */
    f = fopen(filename, "rb");

    /* Antes de comprobar si `open()` funciono, soltar la ruta. */
    if (path != NULL) {
        free(path);
    }

    /* `open()` fallo: informar del fallo. */
    if (f == NULL) {
        return 0;
    }

    fseek(f, 0L, SEEK_END);
    size = ftell(f);
    fseek(f, 0L, SEEK_SET);

    /* D666: una ciudad de otro tamano empieza por la cabecera «MPXG» (ver MP_TAMANO_CAB); la clasica, no. */
    long tam = MP_CITY_FILE_SIZE, cab = 0;
    int w = MP_WORLD_CLASICO_W, h = MP_WORLD_CLASICO_H;
    {
        unsigned char c[MP_TAMANO_CAB];
        if (size >= MP_TAMANO_CAB && fread(c, 1, MP_TAMANO_CAB, f) == MP_TAMANO_CAB &&
            memcmp(c, MP_TAMANO_MAGIA, 4) == 0 && (c[4] | (c[5] << 8)) == 1) {
            w = c[6] | (c[7] << 8);
            h = c[8] | (c[9] << 8);
            cab = MP_TAMANO_CAB;
            tam = cab + (MP_CITY_FILE_SIZE - 2L * MP_WORLD_CLASICO_W * MP_WORLD_CLASICO_H) + 2L * w * h;
        } else {
            fseek(f, 0L, SEEK_SET);
        }
    }
    if (mp_sim_tamano(sim, w, h) != 0) {
        fclose(f);
        return 0;
    }

    /* D664: una ciudad con modulos es la clasica con un bloque detras. */
    int ampliado = (size != tam) &&
                   mp_ext_fichero_ampliado(f, size, tam);
    if (cab) {
        fseek(f, cab, SEEK_SET);        /* mp_ext_fichero_ampliado deja el fichero al principio */
    }

    int result =
      (size == tam || ampliado) &&
      mp_load_short(sim->res_hist, MP_FILE_HIST_SAMPLES, f) &&
      mp_load_short(sim->com_hist, MP_FILE_HIST_SAMPLES, f) &&
      mp_load_short(sim->ind_hist, MP_FILE_HIST_SAMPLES, f) &&
      mp_load_short(sim->crime_hist, MP_FILE_HIST_SAMPLES, f) &&
      mp_load_short(sim->pollution_hist, MP_FILE_HIST_SAMPLES, f) &&
      mp_load_short(sim->money_hist, MP_FILE_HIST_SAMPLES, f) &&
      mp_load_short(sim->misc_hist, MP_FILE_MISC_SAMPLES, f) &&
      mp_load_short((int16_t *)sim->map_base, MP_WORLD_TILES, f);

    /* D664: lee los modulos o, si es una ciudad clasica, los quita. */
    if (result) {
        mp_ext_cargar(sim, f, ampliado);
    }

    fclose(f);

    return result;
}

int mp_load_file(MpSim *sim, const char *filename)
{
    uint32_t n;

    if (!mp_load_file_dir(sim, filename, NULL)) {
        return 0;
    }

    /* Los fondos son un `long` (32 bits con -m32) guardados en los indices
     * 50 y 51 de `miscHist`. `HALF_SWAP_LONGS()` intercambia las dos mitades
     * de 16 bits del valor. */
    n = mp_half_swap_long(mp_misc_hist_quad(sim, 50));
    mp_set_funds(sim, (int32_t)n);

    n = mp_half_swap_long(mp_misc_hist_quad(sim, 8));
    sim->city_time = (int32_t)n;

    mp_set_auto_bulldoze(sim, sim->misc_hist[52] != 0);
    mp_set_auto_budget(sim, sim->misc_hist[53] != 0);
    mp_set_auto_goto(sim, sim->misc_hist[54] != 0);
    mp_set_enable_sound(sim, sim->misc_hist[55] != 0);
    mp_set_city_tax(sim, sim->misc_hist[56]);
    mp_sim_set_speed(sim, sim->misc_hist[57]);
    mp_change_census(sim);
    sim->must_update_options = 1;

    /* Los porcentajes de financiacion se guardan como `percent * 65536`.
     *
     * El upstream los calcula DOS veces: la primera con `HALF_SWAP_LONGS()`
     * (fileio.cpp:285-295) y la segunda SIN el intercambio (fileio.cpp:297-
     * 305). Gana la segunda asignacion, que es la que se replica aqui. */
    sim->police_percent =
        (float)(mp_misc_hist_quad(sim, 58)) / (float)65536.0;
    sim->fire_percent =
        (float)(mp_misc_hist_quad(sim, 60)) / (float)65536.0;
    sim->road_percent =
        (float)(mp_misc_hist_quad(sim, 62)) / (float)65536.0;

    if (sim->city_time < 0) {
        sim->city_time = 0;
    }

    /* Si el impuesto no tiene sentido, se deja un valor razonable. */
    if (sim->city_tax > 20 || sim->city_tax < 0) {
        mp_set_city_tax(sim, 7);
    }

    /* Si la velocidad no tiene sentido, se deja un valor razonable. */
    if (sim->sim_speed < 0 || sim->sim_speed > 3) {
        mp_sim_set_speed(sim, 3);
    }

    mp_sim_set_speed(sim, sim->sim_speed);
    mp_set_passes(sim, 1);
    mp_init_funding_level(sim);

    /* Poner el identificador de escenario a 0. */
    mp_init_will_stuff(sim);
    sim->scenario = MP_SC_NONE;
    sim->init_sim_load = 1;
    sim->do_initial_eval = 0;
    mp_do_sim_init(sim);
    mp_invalidate_maps(sim);

    return 1;
}

int mp_save_file(MpSim *sim, const char *filename)
{
    FILE *f;

    if ((f = fopen(filename, "wb")) == NULL) {
        return 0;
    }

    /* Los fondos van en los indices 50 y 51 de `miscHist`, con las dos
     * mitades de 16 bits intercambiadas (`HALF_SWAP_LONGS`). */
    mp_misc_hist_set_quad(sim, 50,
                          mp_half_swap_long((uint32_t)sim->total_funds));

    /* El tiempo de ciudad va en los indices 8 y 9. */
    mp_misc_hist_set_quad(sim, 8,
                          mp_half_swap_long((uint32_t)sim->city_time));

    sim->misc_hist[52] = (int16_t)sim->auto_bulldoze;
    sim->misc_hist[53] = (int16_t)sim->auto_budget;
    sim->misc_hist[54] = (int16_t)sim->auto_goto;
    sim->misc_hist[55] = (int16_t)sim->enable_sound;
    sim->misc_hist[57] = (int16_t)sim->sim_speed;
    sim->misc_hist[56] = sim->city_tax;

    /* Los porcentajes de financiacion van en 58..59, 60..61 y 62..63. */
    mp_misc_hist_set_quad(sim, 58,
                          mp_half_swap_long((uint32_t)(int32_t)
                                            (sim->police_percent * 65536)));
    mp_misc_hist_set_quad(sim, 60,
                          mp_half_swap_long((uint32_t)(int32_t)
                                            (sim->fire_percent * 65536)));
    mp_misc_hist_set_quad(sim, 62,
                          mp_half_swap_long((uint32_t)(int32_t)
                                            (sim->road_percent * 65536)));

    /* D666: si el mundo no es el clasico, la cabecera con el tamano va delante. */
    if (MP_WORLD_W != MP_WORLD_CLASICO_W || MP_WORLD_H != MP_WORLD_CLASICO_H) {
        unsigned char c[MP_TAMANO_CAB] = { 0 };
        memcpy(c, MP_TAMANO_MAGIA, 4);
        c[4] = 1;
        c[6] = (unsigned char)(MP_WORLD_W & 0xff);
        c[7] = (unsigned char)(MP_WORLD_W >> 8);
        c[8] = (unsigned char)(MP_WORLD_H & 0xff);
        c[9] = (unsigned char)(MP_WORLD_H >> 8);
        if (fwrite(c, 1, MP_TAMANO_CAB, f) != MP_TAMANO_CAB) {
            fclose(f);
            return 0;
        }
    }

    int result =
        mp_save_short(sim->res_hist, MP_FILE_HIST_SAMPLES, f) &&
        mp_save_short(sim->com_hist, MP_FILE_HIST_SAMPLES, f) &&
        mp_save_short(sim->ind_hist, MP_FILE_HIST_SAMPLES, f) &&
        mp_save_short(sim->crime_hist, MP_FILE_HIST_SAMPLES, f) &&
        mp_save_short(sim->pollution_hist, MP_FILE_HIST_SAMPLES, f) &&
        mp_save_short(sim->money_hist, MP_FILE_HIST_SAMPLES, f) &&
        mp_save_short(sim->misc_hist, MP_FILE_MISC_SAMPLES, f) &&
        mp_save_short((int16_t *)sim->map_base, MP_WORLD_TILES, f);

    /* D664: el bloque de los modulos, solo si la ciudad los tiene. */
    if (result && sim->ext) {
        result = mp_ext_guardar(sim, f);
    }

    fclose(f);

    return result;
}

void mp_did_load_scenario(MpSim *sim)
{
    (void)sim;
    /* Upstream: `callback("didLoadScenario", "")`. */
}

void mp_load_scenario(MpSim *sim, int32_t scenario, const char *resource_dir)
{
    const char *name = NULL;
    const char *fname = NULL;

    mp_set_clean_city_name(sim, "");

    mp_set_game_level(sim, MP_LEVEL_EASY);

    if (scenario < MP_SC_DULLSVILLE || scenario > MP_SC_RIO_DE_JANEIRO) {
        scenario = MP_SC_DULLSVILLE;
    }

    switch (scenario) {
        case MP_SC_DULLSVILLE:
            name = "Dullsville";
            fname = "snro.111";
            sim->scenario = MP_SC_DULLSVILLE;
            sim->city_time = ((1900 - 1900) * 48) + 2;
            mp_set_funds(sim, 5000);
            break;
        case MP_SC_SAN_FRANCISCO:
            name = "San Francisco";
            fname = "snro.222";
            sim->scenario = MP_SC_SAN_FRANCISCO;
            sim->city_time = ((1906 - 1900) * 48) + 2;
            mp_set_funds(sim, 20000);
            break;
        case MP_SC_HAMBURG:
            name = "Hamburg";
            fname = "snro.333";
            sim->scenario = MP_SC_HAMBURG;
            sim->city_time = ((1944 - 1900) * 48) + 2;
            mp_set_funds(sim, 20000);
            break;
        case MP_SC_BERN:
            name = "Bern";
            fname = "snro.444";
            sim->scenario = MP_SC_BERN;
            sim->city_time = ((1965 - 1900) * 48) + 2;
            mp_set_funds(sim, 20000);
            break;
        case MP_SC_TOKYO:
            name = "Tokyo";
            fname = "snro.555";
            sim->scenario = MP_SC_TOKYO;
            sim->city_time = ((1957 - 1900) * 48) + 2;
            mp_set_funds(sim, 20000);
            break;
        case MP_SC_DETROIT:
            name = "Detroit";
            fname = "snro.666";
            sim->scenario = MP_SC_DETROIT;
            sim->city_time = ((1972 - 1900) * 48) + 2;
            mp_set_funds(sim, 20000);
            break;
        case MP_SC_BOSTON:
            name = "Boston";
            fname = "snro.777";
            sim->scenario = MP_SC_BOSTON;
            sim->city_time = ((2010 - 1900) * 48) + 2;
            mp_set_funds(sim, 20000);
            break;
        case MP_SC_RIO_DE_JANEIRO:
            name = "Rio de Janeiro";
            fname = "snro.888";
            sim->scenario = MP_SC_RIO_DE_JANEIRO;
            sim->city_time = ((2047 - 1900) * 48) + 2;
            mp_set_funds(sim, 20000);
            break;
        default:
            break;
    }

    mp_set_clean_city_name(sim, name);
    mp_sim_set_speed(sim, 3);
    mp_set_city_tax(sim, 7);

    mp_load_file_dir(sim, fname, resource_dir);

    mp_init_will_stuff(sim);
    mp_init_funding_level(sim);
    mp_update_funds(sim);
    mp_invalidate_maps(sim);
    sim->init_sim_load = 1;
    sim->do_initial_eval = 0;
    mp_do_sim_init(sim);
    mp_did_load_scenario(sim);
}
