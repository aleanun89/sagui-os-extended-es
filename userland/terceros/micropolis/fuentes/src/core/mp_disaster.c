/* mp_disaster.c
 *
 * Micropolis C -- desastres.
 *
 * Port de MicropolisCore/src/MicropolisEngine/src/disasters.cpp (339 lineas).
 *
 * ALCANCE
 * -------
 * Se portan las diez funciones de `disasters.cpp` mas las piezas de
 * `sprite.cpp` que dependen de ellas (`makeTornado()`, `makeMonster()`,
 * `makeMonsterAt()` y `makeExplosion()`), porque su CONSUMO DE PRNG y sus
 * avisos son observables.
 *
 * Lo que NO se replica es la creacion de sprites (no existen en el port): se
 * conserva el consumo de azar y los `sendMessage()`, que si son observables.
 *
 * PARIDAD
 * -------
 * Traduccion mecanica: mismo numero y orden de llamadas al PRNG, mismas
 * probabilidades y mismos valores escritos en el mapa.
 *
 * QUIRKS
 * ------
 *   1. `doDisasters()` (disasters.cpp:82) consume DOS valores del PRNG antes
 *      de mirar si los desastres estan activados: `getRandom(DisChance[x])` y,
 *      si sale 0, `getRandom(8)`. El primero se tira ANTES del `if
 *      (!enableDisasters) return;`? NO: el `return` por desastres desactivados
 *      esta ANTES de la tirada, asi que con los desastres desactivados NO se
 *      consume azar. El `floodCount--` y el `scenarioDisaster()` si se ejecutan
 *      siempre.
 *   2. `DisChance[3] = {10 * 48, 5 * 48, 60}`: la probabilidad de que pase
 *      algo es `1/(DisChance[x]+1)` porque `getRandom()` es INCLUSIVO. Con el
 *      nivel 0 sale un desastre cada 481 meses.
 *   3. `getRandom(8)` reparte el tipo de desastre: 2/9 fuego, 2/9 inundacion,
 *      1/9 nada, 1/9 tornado, 1/9 terremoto y 2/9 monstruo (que solo aparece
 *      si `pollutionAverage > 60`).
 *   4. `setFire()` (disasters.cpp:275) tira DOS valores (`getRandom(119)` y
 *      `getRandom(99)`) y solo enciende fuego si el tile NO es el centro de
 *      una zona y su valor esta entre `LHTHR` (exclusive) y `LASTZONE`
 *      (exclusive).
 *   5. `makeFire()` (disasters.cpp:294) hace hasta 40 intentos, con DOS
 *      tiradas cada uno, y sale en cuanto successfully enciende fuego. Exige
 *      que el tile tenga `BURNBIT` y que su valor este entre 21 (exclusive) y
 *      `LASTZONE` (exclusive).
 *   6. `makeEarthquake()` (disasters.cpp:247) calcula `strength =
 *      getRandom(700) + 300` (de 300 a 1000) y luego tira DOS valores mas por
 *      cada uno de los `strength` tiles candidatos. De cada 4, uno empieza un
 *      fuego y los otros 3 se convierten en escombros.
 *   7. `makeFlood()` (disasters.cpp:336) hace hasta 300 intentos con DOS
 *      tiradas cada uno, y en el primero que encuentra inunda UN solo tile y
 *      sale (`return`). `floodCount` se pone a 30.
 *   8. `makeFlood()` compara `c == DIRT` con el valor COMPLETO del mapa (sin
 *      mascara), de modo que un tile de tierra con bits de estado puestos no
 *      cuenta como inundable.
 *   9. `makeMonster()` (sprite.cpp:1912) hace hasta 300 intentos con DOS
 *      tiradas cada uno buscando un tile de RIO; si no lo encuentra, el
 *      monstruo aparece en (60, 50). El aviso se manda con `x + 5`.
 *  10. `makeTornado()` (sprite.cpp:1991) tira DOS valores y el aviso usa
 *      `(x >> 4) + 3` y `(y >> 4) + 2`, porque las coordenadas del sprite son
 *      en pixels y no en tiles.
 *  11. `doFlood()` (disasters.cpp:375) tira de `getRandom16() & 7` para cada
 *      uno de los cuatro vecinos: un 12,5 % de probabilidad por vecino. La
 *      tirada se hace SIEMPRE, tanto si el vecino esta dentro del mapa como
 *      si no, de modo que el consumo de PRNG es independiente del terreno.
 *  12. El tile inundado es `FLOOD + getRandom(2)`, y `getRandom(2)` es
 *      INCLUSIVO: vale 0, 1 o 2, asi que el tile puede ser FLOOD, FLOOD+1 o
 *      FLOOD+2.
 *  13. Cuando la inundacion ha terminado (`floodCount == 0`), el original
 *      convierte el tile central en DIRT con un 1/16 de probabilidad
 *      (`getRandom16() & 15`), sin comprobar nada mas.
 *  14. La EXISTENCIA de los sprites es observable: `makeMonster()` y
 *      `makeTornado()` vuelven pronto, SIN consumir PRNG ni avisar, si su
 *      sprite ya existe (`getSprite()` != NULL). Como el motor nunca borra
 *      sprites (eso lo hace el front-end en `moveObjects()`), el segundo
 *      monstruo o tornado ya no consume azar. Se modela con las banderas
 *      `monster_sprite_active` y `tornado_sprite_active` de `MpSim`.
 */

#include "mp_disaster.h"

#include "mp_message.h"
#include "mp_sprite.h"
#include "mp_simulate.h"

/**
 * Construye una explosion (sprite).
 *
 * Port de `Micropolis::makeExplosion()` (sprite.cpp:2015). Solo crea el sprite:
 * no consume PRNG ni cambia el estado del motor.
 */
static void mp_disaster_make_explosion(MpSim *sim, int32_t x, int32_t y)
{
    mp_sprite_make_explosion_at(sim, (x << 4) + 8, (y << 4) + 8);
}

/**
 * Crea un monstruo en una posicion (sprite + aviso).
 *
 * Port de `Micropolis::makeMonsterAt()` (sprite.cpp:1951).
 */
void mp_make_monster_at(MpSim *sim, int32_t x, int32_t y)
{
    /* makeSprite(SPRITE_MONSTER, ...): crea el sprite, que a partir de aqui
     * bloquea el consumo de PRNG del proximo `makeMonster()`. */
    mp_sprite_make_monster_at(sim, x, y);
    mp_send_message(sim, MP_MESSAGE_MONSTER_SIGHTED, x + 5, y, 1, 1);
}

/**
 * Crea un monstruo.
 *
 * Port de `Micropolis::makeMonster()` (sprite.cpp:1912).
 */
void mp_make_monster(MpSim *sim)
{
    int32_t x, y, z;
    int done = 0;

    /* QUIRK (sprite.cpp:1912): si el sprite del monstruo ya existe, el
     * upstream solo actualiza sus campos y vuelve SIN consumir PRNG ni enviar
     * el aviso. Como el motor nunca borra sprites, esto pasa una sola vez. */
    if (sim->monster_sprite_active) {
        mp_sprite_retarget_monster(sim);
        return;
    }

    for (z = 0; z < 300; z++) {

        x = mp_get_random(sim, MP_WORLD_W - 20) + 10;
        y = mp_get_random(sim, MP_WORLD_H - 10) + 5;

        if (mp_map_get_tile(sim, x, y) == MP_RIVER ||
            mp_map_get_tile(sim, x, y) == (MP_RIVER | MP_BULLBIT)) {
            mp_make_monster_at(sim, x, y);
            done = 1;
            break;
        }

    }

    if (!done) {
        mp_make_monster_at(sim, 60, 50);
    }
}

/**
 * Crea un tornado.
 *
 * Port de `Micropolis::makeTornado()` (sprite.cpp:1991).
 */
void mp_make_tornado(MpSim *sim)
{
    int32_t x, y;

    /* QUIRK (sprite.cpp:1991): si el sprite del tornado ya existe, el upstream
     * solo pone `count = 200` y vuelve SIN consumir PRNG ni avisar. */
    if (sim->tornado_sprite_active) {
        mp_sprite_retarget_tornado(sim);
        return;
    }

    x = mp_get_random(sim, (MP_WORLD_W << 4) - 800) + 400;
    y = mp_get_random(sim, (MP_WORLD_H << 4) - 200) + 100;

    /* makeSprite(SPRITE_TORNADO, x, y): crea el sprite. */
    mp_sprite_make_tornado_at(sim, x, y);
    mp_send_message(sim, MP_MESSAGE_TORNADO_SIGHTED, (x >> 4) + 3,
                    (y >> 4) + 2, 1, 1);
}

/**
 * Avisa a la interfaz de que hay un terremoto en curso.
 *
 * Port de `Micropolis::doEarthquake()` (stubs.cpp:294): solo callbacks, no
 * consume PRNG.
 */
static void mp_disaster_do_earthquake(MpSim *sim, int32_t strength)
{
    (void)sim;
    (void)strength;
}

int mp_vulnerable(int32_t tem)
{
    int32_t tem2 = tem & MP_LOMASK;

    if (tem2 < MP_RESBASE || tem2 > MP_LASTZONE || (tem & MP_ZONEBIT)) {
        return 0;
    }

    return 1;
}

void mp_set_fire(MpSim *sim)
{
    int32_t x, y, z;

    x = mp_get_random(sim, MP_WORLD_W - 1);
    y = mp_get_random(sim, MP_WORLD_H - 1);
    z = mp_map_get_tile(sim, x, y);

    if ((z & MP_ZONEBIT) == 0) {
        z = z & MP_LOMASK;
        if (z > MP_LHTHR && z < MP_LASTZONE) {
            mp_map_set_tile(sim, x, y, mp_random_fire(sim));
            mp_send_message(sim, MP_MESSAGE_FIRE_REPORTED, x, y, 1, 0);
        }
    }
}

void mp_make_fire(MpSim *sim)
{
    int32_t t, x, y, z;

    for (t = 0; t < 40; t++) {
        x = mp_get_random(sim, MP_WORLD_W - 1);
        y = mp_get_random(sim, MP_WORLD_H - 1);
        z = mp_map_get_tile(sim, x, y);

        if ((!(z & MP_ZONEBIT)) && (z & MP_BURNBIT)) {
            z = z & MP_LOMASK;
            if ((z > 21) && (z < MP_LASTZONE)) {
                mp_map_set_tile(sim, x, y, mp_random_fire(sim));
                mp_send_message(sim, MP_MESSAGE_FIRE_REPORTED, x, y, 0, 0);
                return;
            }
        }
    }
}

void mp_make_earthquake(MpSim *sim)
{
    int32_t x, y, z;
    int32_t strength = mp_get_random(sim, 700) + 300;

    mp_disaster_do_earthquake(sim, strength);

    mp_send_message(sim, MP_MESSAGE_EARTHQUAKE, sim->city_center_x,
                    sim->city_center_y, 1, 0);

    for (z = 0; z < strength; z++) {
        x = mp_get_random(sim, MP_WORLD_W - 1);
        y = mp_get_random(sim, MP_WORLD_H - 1);

        if (mp_vulnerable(mp_map_get_tile(sim, x, y))) {

            if ((z & 0x3) != 0) { /* 3 of 4 times reduce to rubble */
                mp_map_set_tile(sim, x, y, mp_random_rubble(sim));
            } else {
                /* 1 of 4 times start fire */
                mp_map_set_tile(sim, x, y, mp_random_fire(sim));
            }
        }
    }
}

void mp_fire_bomb(MpSim *sim)
{
    int32_t crash_x = mp_get_random(sim, MP_WORLD_W - 1);
    int32_t crash_y = mp_get_random(sim, MP_WORLD_H - 1);

    mp_disaster_make_explosion(sim, crash_x, crash_y);
    mp_send_message(sim, MP_MESSAGE_FIREBOMBING, crash_x, crash_y, 1, 1);
}

void mp_make_fire_bombs(MpSim *sim)
{
    int32_t count = 2 + (mp_get_random16(sim) & 1);

    while (count > 0) {
        mp_fire_bomb(sim);
        count--;
    }
}

void mp_make_meltdown(MpSim *sim)
{
    int32_t x, y;

    for (x = 0; x < (MP_WORLD_W - 1); x++) {
        for (y = 0; y < (MP_WORLD_H - 1); y++) {
            if ((mp_map_get_tile(sim, x, y) & MP_LOMASK) == MP_NUCLEAR) {
                MpPosition pos;
                pos.pos_x = x;
                pos.pos_y = y;
                mp_do_meltdown(sim, &pos);
                return;
            }
        }
    }
}

void mp_make_flood(MpSim *sim)
{
    static const int16_t dx[4] = { 0, 1, 0, -1 };
    static const int16_t dy[4] = { -1, 0, 1, 0 };
    int32_t xx, yy, c;
    int32_t z, t, x, y;

    for (z = 0; z < 300; z++) {
        x = mp_get_random(sim, MP_WORLD_W - 1);
        y = mp_get_random(sim, MP_WORLD_H - 1);
        c = mp_map_get_tile(sim, x, y) & MP_LOMASK;

        if (c > MP_CHANNEL && c <= MP_WATER_HIGH) { /* if riveredge */
            for (t = 0; t < 4; t++) {
                xx = x + dx[t];
                yy = y + dy[t];
                if (mp_test_bounds(xx, yy)) {
                    c = mp_map_get_tile(sim, xx, yy);

                    /* tile is floodable */
                    if (c == MP_DIRT ||
                        (c & (MP_BULLBIT | MP_BURNBIT)) ==
                        (MP_BULLBIT | MP_BURNBIT)) {
                        mp_map_set_tile(sim, xx, yy, MP_FLOOD);
                        sim->flood_count = 30;
                        mp_send_message(sim, MP_MESSAGE_FLOODING_REPORTED, xx,
                                        yy, 1, 0);
                        return;
                    }
                }
            }
        }
    }
}

void mp_scenario_disaster(MpSim *sim)
{
    switch (sim->disaster_event) {

        case MP_SC_DULLSVILLE:
            break;

        case MP_SC_SAN_FRANCISCO:
            if (sim->disaster_wait == 1) {
                mp_make_earthquake(sim);
            }
            break;

        case MP_SC_HAMBURG:
            if (sim->disaster_wait % 10 == 0) {
                mp_make_fire_bombs(sim);
            }
            break;

        case MP_SC_BERN:
            break;

        case MP_SC_TOKYO:
            if (sim->disaster_wait == 1) {
                mp_make_monster(sim);
            }
            break;

        case MP_SC_DETROIT:
            break;

        case MP_SC_BOSTON:
            if (sim->disaster_wait == 1) {
                mp_make_meltdown(sim);
            }
            break;

        case MP_SC_RIO_DE_JANEIRO:
            if ((sim->disaster_wait % 24) == 0) {
                mp_make_flood(sim);
            }
            break;

        default:
            break; /* Never used */
    }

    if (sim->disaster_wait > 0) {
        sim->disaster_wait--;
    } else {
        sim->disaster_event = MP_SC_NONE;
    }
}

void mp_do_disasters(MpSim *sim)
{
    /* Chance of disasters at lev 0 1 2 */
    static const int16_t dis_chance[3] = {
        10 * 48, /* Game level 0 */
        5 * 48,  /* Game level 1 */
        60       /* Game level 2 */
    };

    if (sim->flood_count) {
        sim->flood_count--;
    }

    if (sim->disaster_event != MP_SC_NONE) {
        mp_scenario_disaster(sim);
    }

    if (!sim->enable_disasters) { /* Disasters have been disabled */
        return;
    }

    int32_t x = sim->game_level;
    if (x > MP_LEVEL_HARD) {
        x = MP_LEVEL_EASY;
    }

    if (!mp_get_random(sim, dis_chance[x])) {
        switch (mp_get_random(sim, 8)) {
            case 0:
            case 1:
                mp_set_fire(sim);   /* 2/9 chance a fire breaks out */
                break;

            case 2:
            case 3:
                mp_make_flood(sim); /* 2/9 chance for a flood */
                break;

            case 4:
                /* 1/9 chance nothing happens */
                break;

            case 5:
                mp_make_tornado(sim); /* 1/9 chance tornado */
                break;

            case 6:
                mp_make_earthquake(sim); /* 1/9 chance earthquake */
                break;

            case 7:
            case 8:
                /* 2/9 chance a scary monster arrives in a dirty town */
                if (sim->pollution_average > 60) {
                    mp_make_monster(sim);
                }
                break;
        }
    }
}

/**
 * Inunda el terreno alrededor de una posicion.
 *
 * Port de `Micropolis::doFlood()` (disasters.cpp:375).
 */
void mp_do_flood(MpSim *sim, const MpPosition *pos)
{
    static const int16_t dx[4] = { 0, 1, 0, -1 };
    static const int16_t dy[4] = { -1, 0, 1, 0 };
    int32_t z;

    if (sim->flood_count > 0) {

        /* La inundacion no ha terminado todavia. */
        for (z = 0; z < 4; z++) {

            if ((mp_get_random16(sim) & 7) == 0) { /* 12,5 % de probabilidad */

                int32_t xx = pos->pos_x + dx[z];
                int32_t yy = pos->pos_y + dy[z];

                if (mp_test_bounds(xx, yy)) {

                    MapValue c = mp_map_get_tile(sim, xx, yy);
                    MapTile t = (MapTile)(c & MP_LOMASK);

                    if (((c & MP_BURNBIT) == MP_BURNBIT) || c == MP_DIRT ||
                        (t >= MP_WOODS5 && t < MP_FLOOD)) {

                        if ((c & MP_ZONEBIT) == MP_ZONEBIT) {
                            /* El original pone la zona en fuego antes de
                             * inundarla: `fireZone()` (simulate.cpp:1343),
                             * portado en `src/core/mp_simulate.c`. */
                            MpPosition zone_pos;
                            zone_pos.pos_x = xx;
                            zone_pos.pos_y = yy;
                            mp_fire_zone(sim, &zone_pos, c);
                        }

                        /* Upstream: `map[xx][yy] = FLOOD + getRandom(2);`
                         * `getRandom(2)` es INCLUSIVO: 0, 1 o 2. */
                        mp_map_set_tile(sim, xx, yy,
                                        (MapValue)(MP_FLOOD +
                                                   mp_get_random(sim, 2)));
                    }
                }
            }
        }

    } else {

        if ((mp_get_random16(sim) & 15) == 0) { /* 1/16 de probabilidad */
            mp_map_set_tile(sim, pos->pos_x, pos->pos_y, MP_DIRT);
        }
    }
}
