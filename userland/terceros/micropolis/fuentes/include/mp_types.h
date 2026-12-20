/* mp_types.h
 *
 * Micropolis C -- tipos base y constantes del motor.
 *
 * Port a C puro del motor Micropolis (MicropolisCore, GPL).
 *
 * REGLA DE PARIDAD
 * ----------------
 * El motor original en C++ usa `long`/`Quad`/`UQuad` (data_types.h) para
 * el PRNG y para la serializacion de ficheros de ciudad. Eso es correcto
 * solo en plataformas de 32 bits (LP32). En LP64 `long` mide 8 bytes y
 * rompe el formato de fichero y el layout de la memoria de pantalla.
 *
 * Aqui TODOS los campos con anchura fija usan <stdint.h>:
 *   - `Quad`  (32 bits) -> int32_t
 *   - `UQuad` (32 bits) -> uint32_t
 *   - `short`           -> int16_t
 *
 * La referencia C++ que se compila para el harness diferencial se compila
 * con -m32, de modo que `long` == 4 bytes == int32_t y ambos motores
 * coinciden bit a bit.
 */

#ifndef MP_TYPES_H
#define MP_TYPES_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ */
/* Tipos base                                                          */
/* ------------------------------------------------------------------ */

/** Tipo de un valor de tile en el mapa (tiles + bits de estado). */
typedef uint16_t MapValue;

/** Caracteres de tile, sin los bits de estado (0..1023). */
typedef uint16_t MapTile;

/** Equivalente a `Quad` del original (32 bits, con signo). */
typedef int32_t MpQuad;

/** Equivalente a `UQuad` del original (32 bits, sin signo). */
typedef uint32_t MpUQuad;

/* ------------------------------------------------------------------ */
/* Dimensiones del mundo                                               */
/* ------------------------------------------------------------------ */

/* D666: el tamaño del mundo se elige al crear la ciudad (mapas de varios tamaños). El original es 120 x 100, que
 * sigue siendo el de siempre: los ficheros clásicos, los escenarios y el banco diferencial lo usan. Las tablas fijas
 * se dimensionan con el máximo; el resto lee el tamaño actual (`mp_mundo_w`, `mp_mundo_h`, en mp_sim.c), que cambia
 * `mp_sim_tamano()`. Fuera del clásico, ancho y alto son múltiplos de 8 (los mapas por bloques). */
#define MP_WORLD_CLASICO_W 120
#define MP_WORLD_CLASICO_H 100
#define MP_WORLD_MIN_W 96
#define MP_WORLD_MIN_H 80
#define MP_WORLD_MAX_W 256
#define MP_WORLD_MAX_H 256
#define MP_WORLD_MAX_TILES (MP_WORLD_MAX_W * MP_WORLD_MAX_H)
extern int mp_mundo_w, mp_mundo_h;

/** Ancho del mundo en tiles. */
#define MP_WORLD_W mp_mundo_w

/** Alto del mundo en tiles. */
#define MP_WORLD_H mp_mundo_h

/** Total de tiles del mundo. */
#define MP_WORLD_TILES (MP_WORLD_W * MP_WORLD_H)

/** Un tile del mundo ocupa 8x8 celdas. */
#define MP_TILE_CELL 8

/** Ancho del mundo en celdas. */
#define MP_WORLD_CELL_W (MP_WORLD_W * MP_TILE_CELL)

/** Alto del mundo en celdas. */
#define MP_WORLD_CELL_H (MP_WORLD_H * MP_TILE_CELL)

/* ------------------------------------------------------------------ */
/* Bits de estado de un tile (MapTileBits del original)                */
/* ------------------------------------------------------------------ */

#define MP_PWRBIT  0x8000 /**< bit 15: el tile tiene electricidad. */
#define MP_CONDBIT 0x4000 /**< bit 14: el tile conduce electricidad. */
#define MP_BURNBIT 0x2000 /**< bit 13: el tile puede quemarse. */
#define MP_BULLBIT 0x1000 /**< bit 12: el tile es nivelable. */
#define MP_ANIMBIT 0x0800 /**< bit 11: el tile esta animado. */
#define MP_ZONEBIT 0x0400 /**< bit 10: el tile es el centro de una zona. */

#define MP_ALLBITS (MP_ZONEBIT | MP_ANIMBIT | MP_BULLBIT | MP_BURNBIT | \
                    MP_CONDBIT | MP_PWRBIT)

/** Mascara de los caracteres del tile (bits 0..9). */
#define MP_LOMASK 0x03ff

#define MP_BLBNBIT   (MP_BULLBIT | MP_BURNBIT)
#define MP_BLBNCNBIT (MP_BULLBIT | MP_BURNBIT | MP_CONDBIT)
#define MP_BNCNBIT   (MP_BURNBIT | MP_CONDBIT)

/* ------------------------------------------------------------------ */
/* Caracteres de tile (MapTileCharacters del original)                 */
/* ------------------------------------------------------------------ */

enum MpTileCharacter {
    MP_DIRT           = 0,

    /* Agua */
    MP_RIVER          = 2,
    MP_REDGE          = 3,
    MP_CHANNEL        = 4,
    MP_FIRSTRIVEDGE   = 5,
    MP_LASTRIVEDGE    = 20,
    MP_WATER_LOW      = MP_RIVER,
    MP_WATER_HIGH     = MP_LASTRIVEDGE,

    /* Bosque */
    MP_TREEBASE       = 21,
    MP_WOODS_LOW      = MP_TREEBASE,
    MP_LASTTREE       = 36,
    MP_WOODS          = 37,
    MP_UNUSED_TRASH1  = 38,
    MP_UNUSED_TRASH2  = 39,
    MP_WOODS_HIGH     = MP_UNUSED_TRASH2,
    MP_WOODS2         = 40,
    MP_WOODS3         = 41,
    MP_WOODS4         = 42,
    MP_WOODS5         = 43,

    /* Escombros */
    MP_RUBBLE         = 44,
    MP_LASTRUBBLE     = 47,

    /* Inundacion */
    MP_FLOOD          = 48,
    MP_LASTFLOOD      = 51,

    MP_RADTILE        = 52,

    MP_UNUSED_TRASH3  = 53,
    MP_UNUSED_TRASH4  = 54,
    MP_UNUSED_TRASH5  = 55,

    /* Animacion de fuego */
    MP_FIRE           = 56,
    MP_FIREBASE       = MP_FIRE,
    MP_LASTFIRE       = 63,

    /* Carreteras */
    MP_HBRIDGE        = 64,
    MP_ROADBASE       = MP_HBRIDGE,
    MP_VBRIDGE        = 65,
    MP_ROADS          = 66,
    MP_ROADS2         = 67,
    MP_ROADS3         = 68,
    MP_ROADS4         = 69,
    MP_ROADS5         = 70,
    MP_ROADS6         = 71,
    MP_ROADS7         = 72,
    MP_ROADS8         = 73,
    MP_ROADS9         = 74,
    MP_ROADS10        = 75,
    MP_INTERSECTION   = 76,
    MP_HROADPOWER     = 77,
    MP_VROADPOWER     = 78,
    MP_BRWH           = 79,
    MP_LTRFBASE       = 80,
    MP_BRWV           = 95,
    MP_BRWXXX1        = 111,
    MP_BRWXXX2        = 127,
    MP_BRWXXX3        = 143,
    MP_HTRFBASE       = 144,
    MP_BRWXXX4        = 159,
    MP_BRWXXX5        = 175,
    MP_BRWXXX6        = 191,
    MP_LASTROAD       = 206,
    MP_BRWXXX7        = 207,

    /* Lineas electricas */
    MP_HPOWER         = 208,
    MP_VPOWER         = 209,
    MP_LHPOWER        = 210,
    MP_LVPOWER        = 211,
    MP_LVPOWER2       = 212,
    MP_LVPOWER3       = 213,
    MP_LVPOWER4       = 214,
    MP_LVPOWER5       = 215,
    MP_LVPOWER6       = 216,
    MP_LVPOWER7       = 217,
    MP_LVPOWER8       = 218,
    MP_LVPOWER9       = 219,
    MP_LVPOWER10      = 220,
    MP_RAILHPOWERV    = 221,
    MP_RAILVPOWERH    = 222,
    MP_POWERBASE      = MP_HPOWER,
    MP_LASTPOWER      = MP_RAILVPOWERH,

    MP_UNUSED_TRASH6  = 223,

    /* Vias de tren */
    MP_HRAIL          = 224,
    MP_VRAIL          = 225,
    MP_LHRAIL         = 226,
    MP_LVRAIL         = 227,
    MP_LVRAIL2        = 228,
    MP_LVRAIL3        = 229,
    MP_LVRAIL4        = 230,
    MP_LVRAIL5        = 231,
    MP_LVRAIL6        = 232,
    MP_LVRAIL7        = 233,
    MP_LVRAIL8        = 234,
    MP_LVRAIL9        = 235,
    MP_LVRAIL10       = 236,
    MP_HRAILROAD      = 237,
    MP_VRAILROAD      = 238,
    MP_RAILBASE       = MP_HRAIL,
    MP_LASTRAIL       = 238,

    MP_ROADVPOWERH    = 239,

    /* Zonas residenciales */
    MP_RESBASE        = 240,
    MP_FREEZ          = 244,
    MP_HOUSE          = 249,
    MP_LHTHR          = MP_HOUSE,
    MP_HHTHR          = 260,
    MP_RZB            = 265,

    MP_HOSPITALBASE   = 405,
    MP_HOSPITAL       = 409,

    MP_CHURCHBASE     = 414,
    MP_CHURCH0BASE    = 414,
    MP_CHURCH         = 418,
    MP_CHURCH0        = 418,

    /* Zonas comerciales */
    MP_COMBASE        = 423,
    MP_COMCLR         = 427,
    MP_CZB            = 436,
    MP_COMLAST        = 609,

    /* Zonas industriales */
    MP_INDBASE        = 612,
    MP_INDCLR         = 616,
    MP_LASTIND        = 620,
    MP_IND1           = 621,
    MP_IZB            = 625,
    MP_IND2           = 641,
    MP_IND3           = 644
};

/* ------------------------------------------------------------------ */
/* Tiles que faltan (MapTileCharacters del original, micropolis.h)      */
/* ------------------------------------------------------------------ */
/*
 * Los valores son EXACTAMENTE los del enum `MapTileCharacters` del original
 * (micropolis.h:403-714). No se deducen: se han copiado uno a uno.
 *
 * Los que ya estaban en otra cabecera del port (`mp_zone.h`) se repiten
 * aqui con el MISMO valor, protegidos con `#ifndef`: la redefinicion
 * identica de una macro de objeto es legal en C y no produce avisos, de
 * modo que ambos headers pueden coexistir sin problema.
 */

/** Puerto (4x4): primer tile (`PORTBASE`, micropolis.h:591). */
#ifndef MP_PORTBASE
#define MP_PORTBASE 693
#endif

/** Puerto: tile central (`PORT`, micropolis.h:592). */
#ifndef MP_PORT
#define MP_PORT 698
#endif

/** Puerto: ultimo tile (`LASTPORT`, micropolis.h:593). */
#ifndef MP_LASTPORT
#define MP_LASTPORT 708
#endif

/** Aeropuerto (6x6): primer tile (`AIRPORTBASE`, micropolis.h:595). */
#ifndef MP_AIRPORTBASE
#define MP_AIRPORTBASE 709
#endif

/** Aeropuerto: radar (`RADAR`, micropolis.h:597). */
#ifndef MP_RADAR
#define MP_RADAR 711
#endif

/** Aeropuerto: tile central (`AIRPORT`, micropolis.h:599). */
#ifndef MP_AIRPORT
#define MP_AIRPORT 716
#endif

/** Central de carbon (4x4): primer tile (`COALBASE`, micropolis.h:603). */
#ifndef MP_COALBASE
#define MP_COALBASE 745
#endif

/** Central de carbon: tile central (`POWERPLANT`, micropolis.h:604). */
#ifndef MP_POWERPLANT
#define MP_POWERPLANT 750
#endif

/** Central de carbon: ultimo tile (`LASTPOWERPLANT`, micropolis.h:605). */
#ifndef MP_LASTPOWERPLANT
#define MP_LASTPOWERPLANT 760
#endif

/** Central de bomberos (3x3): primer tile (`FIRESTBASE`, micropolis.h:608). */
#ifndef MP_FIRESTBASE
#define MP_FIRESTBASE 761
#endif

/** Central de bomberos: tile central (`FIRESTATION`, micropolis.h:609). */
#ifndef MP_FIRESTATION
#define MP_FIRESTATION 765
#endif

/** Comisaria (3x3): primer tile (`POLICESTBASE`, micropolis.h:612). */
#ifndef MP_POLICESTBASE
#define MP_POLICESTBASE 770
#endif

/** Comisaria: tile central (`POLICESTATION`, micropolis.h:615). */
#ifndef MP_POLICESTATION
#define MP_POLICESTATION 774
#endif

/** Estadio (4x4): primer tile (`STADIUMBASE`, micropolis.h:618). */
#ifndef MP_STADIUMBASE
#define MP_STADIUMBASE 779
#endif

/** Estadio: tile central (`STADIUM`, micropolis.h:619). */
#ifndef MP_STADIUM
#define MP_STADIUM 784
#endif

/** Central nuclear (4x4): primer tile (`NUCLEARBASE`, micropolis.h:627). */
#ifndef MP_NUCLEARBASE
#define MP_NUCLEARBASE 811
#endif

/** Central nuclear: tile central (`NUCLEAR`, micropolis.h:628). */
#ifndef MP_NUCLEAR
#define MP_NUCLEAR 816
#endif

/** Ultimo tile de zona (`LASTZONE`, micropolis.h:629). */
#ifndef MP_LASTZONE
#define MP_LASTZONE 826
#endif

/** Rayo (`LIGHTNINGBOLT`, micropolis.h:631). */
#ifndef MP_LIGHTNINGBOLT
#define MP_LIGHTNINGBOLT 827
#endif

/** Puentes horizontales (`HBRDG0..HBRDG3`, micropolis.h:632-635). */
#ifndef MP_HBRDG0
#define MP_HBRDG0 828
#endif
#ifndef MP_HBRDG1
#define MP_HBRDG1 829
#endif
#ifndef MP_HBRDG2
#define MP_HBRDG2 830
#endif
#ifndef MP_HBRDG3
#define MP_HBRDG3 831
#endif

/** Radar del aeropuerto (`RADAR0`, micropolis.h:637). */
#ifndef MP_RADAR0
#define MP_RADAR0 832
#endif

/** Fuente del parque (`FOUNTAIN`, micropolis.h:645). */
#ifndef MP_FOUNTAIN
#define MP_FOUNTAIN 840
#endif

/** Zona industrial alternativa (`INDBASE2`, micropolis.h:647). */
#ifndef MP_INDBASE2
#define MP_INDBASE2 844
#endif

/** Primer tile de la red de telecommunications (`TELEBASE`, micropolis.h:648). */
#ifndef MP_TELEBASE
#define MP_TELEBASE 844
#endif

/** Ultimo tile de la red de telecommunications (`TELELAST`, micropolis.h:650). */
#ifndef MP_TELELAST
#define MP_TELELAST 851
#endif

/** Primer tile del humo (`SMOKEBASE`, micropolis.h:651). */
#ifndef MP_SMOKEBASE
#define MP_SMOKEBASE 852
#endif

/** Primer tile de contaminacion pequena (`TINYEXP`, micropolis.h:653). */
#ifndef MP_TINYEXP
#define MP_TINYEXP 860
#endif

/** Contaminacion pequena sin animacion (`SOMETINYEXP`, micropolis.h:655). */
#ifndef MP_SOMETINYEXP
#define MP_SOMETINYEXP 864
#endif

/** Ultimo tile de contaminacion pequena (`LASTTINYEXP`, micropolis.h:657). */
#ifndef MP_LASTTINYEXP
#define MP_LASTTINYEXP 867
#endif

/** Humo de la central de carbon (`COALSMOKE1..4`, micropolis.h:662-672). */
#ifndef MP_COALSMOKE1
#define MP_COALSMOKE1 916
#endif
#ifndef MP_COALSMOKE2
#define MP_COALSMOKE2 920
#endif
#ifndef MP_COALSMOKE3
#define MP_COALSMOKE3 924
#endif
#ifndef MP_COALSMOKE4
#define MP_COALSMOKE4 928
#endif

/** Partido de futbol (`FOOTBALLGAME1/2`, micropolis.h:674-676). */
#ifndef MP_FOOTBALLGAME1
#define MP_FOOTBALLGAME1 932
#endif
#ifndef MP_FOOTBALLGAME2
#define MP_FOOTBALLGAME2 940
#endif

/** Puentes verticales (`VBRDG0..VBRDG3`, micropolis.h:678-681). */
#ifndef MP_VBRDG0
#define MP_VBRDG0 948
#endif
#ifndef MP_VBRDG1
#define MP_VBRDG1 949
#endif
#ifndef MP_VBRDG2
#define MP_VBRDG2 950
#endif
#ifndef MP_VBRDG3
#define MP_VBRDG3 951
#endif

/** Remolino de la central nuclear (`NUKESWIRL1`, micropolis.h:683). */
#ifndef MP_NUKESWIRL1
#define MP_NUKESWIRL1 952
#endif

/** Iglesias extendidas: base de la iglesia 1 (`CHURCH1BASE`, micropolis.h:693). */
#ifndef MP_CHURCH1BASE
#define MP_CHURCH1BASE 956
#endif

/** Iglesias extendidas: ultimo tile (`CHURCH7LAST`, micropolis.h:707). */
#ifndef MP_CHURCH7LAST
#define MP_CHURCH7LAST 1018
#endif

/** Numero total de tiles distintos (10 bits de caracteres). */
#define MP_TILE_COUNT 1024

/* ------------------------------------------------------------------ */
/* Pilas de posiciones                                                 */
/* ------------------------------------------------------------------ */

/**
 * Tamano de la pila electrica (`POWER_STACK_SIZE`, micropolis.h:221).
 *
 * El original es `(WORLD_W * WORLD_H) / 4`.
 */
#define MP_POWER_STACK_SIZE (MP_WORLD_MAX_TILES / 4)

/** Distancia maxima de la pila de trafico (`MAX_TRAFFIC_DISTANCE`). */
#define MP_MAX_TRAFFIC_DISTANCE 30

/**
 * Tamano de la pila de trafico (`curMapStackXY`).
 *
 * El original es `MAX_TRAFFIC_DISTANCE + 1`.
 */
#define MP_TRAFFIC_STACK_SIZE (MP_MAX_TRAFFIC_DISTANCE + 1)

/* ------------------------------------------------------------------ */
/* Herramientas del jugador (tool.cpp / connect.cpp)                    */
/* ------------------------------------------------------------------ */

/**
 * Resultado de una herramienta (`ToolResult` del original, micropolis.h:387).
 *
 * Los valores son los del upstream: `NO_MONEY` es -2 y `NEED_BULLDOZE` es -1,
 * de modo que `result > 0` significa "la herramienta se aplico".
 */
enum MpToolResult {
    MP_TOOLRESULT_NO_MONEY = -2,     /**< El jugador no tiene dinero suficiente. */
    MP_TOOLRESULT_NEED_BULLDOZE = -1,/**< Hay que nivelar el terreno antes. */
    MP_TOOLRESULT_FAILED = 0,        /**< No se puede construir aqui. */
    MP_TOOLRESULT_OK = 1             /**< Correcto. */
};

/**
 * Herramientas de edicion (`EditingTool` del original, micropolis.h:721).
 *
 * Los 21 valores originales (0..20) son los del upstream y NO se tocan:
 * `TOOL_COUNT` es 20 en el original (hay 20 herramientas, de RESIDENTIAL a
 * FOREST) y el 21 es el relleno de las tablas `gCostOf`/`gToolSize`.
 */
enum MpEditingTool {
    MP_TOOL_RESIDENTIAL = 0,
    MP_TOOL_COMMERCIAL,
    MP_TOOL_INDUSTRIAL,
    MP_TOOL_FIRESTATION,
    MP_TOOL_POLICESTATION,
    MP_TOOL_QUERY,
    MP_TOOL_WIRE,
    MP_TOOL_BULLDOZER,
    MP_TOOL_RAILROAD,
    MP_TOOL_ROAD,
    MP_TOOL_STADIUM,
    MP_TOOL_PARK,
    MP_TOOL_SEAPORT,
    MP_TOOL_COALPOWER,
    MP_TOOL_NUCLEARPOWER,
    MP_TOOL_AIRPORT,
    MP_TOOL_NETWORK,
    MP_TOOL_WATER,
    MP_TOOL_LAND,
    MP_TOOL_FOREST,

    MP_TOOL_COUNT,       /**< 20: igual que el `TOOL_COUNT` del original. */
    MP_TOOL_FIRST = MP_TOOL_RESIDENTIAL,
    MP_TOOL_LAST = MP_TOOL_FOREST,

    /* --- Extension del port: NO existen en el upstream. ---
     *
     * El motor del upstream no expone herramientas de iglesia ni de hospital
     * (su `EditingTool` no las tiene), pero si soporta sus tiles: zone.cpp
     * los procesa en `doHospitalChurch()`. El alcance del port incluye
     * ambas, asi que se anaden como extension documentada.
     *
     * Van DESPUES de `MP_TOOL_COUNT` para no alterar ningun valor del
     * original.
     *
     * Los valores son EXPLICITOS a proposito: en C el enumerador siguiente
     * continua desde el ultimo valor asignado, y como aqui los ultimos
     * valores explicitos son `MP_TOOL_FIRST` (0) y `MP_TOOL_LAST` (19), sin
     * asignarlos la enumeracion habria dado 20 y 21 (los indices del
     * relleno de `gCostOf`/`gToolSize`) en vez de 21 y 22. */
    MP_TOOL_CHURCH = 21,  /**< 21: iglesia de 3x3 (extension del port). */
    MP_TOOL_HOSPITAL = 22 /**< 22: hospital de 3x3 (extension del port). */
};

/**
 * Comandos de conexion de tiles (`ConnectTileCommand`, micropolis.h:374).
 *
 * Los valores son los del upstream (0..4) y se usan para indexar las tablas
 * de conectores de `connect.cpp`.
 */
enum MpConnectTileCommand {
    MP_CONNECT_TILE_FIX = 0,      /**< Repara la zona (via, carretera, tren). */
    MP_CONNECT_TILE_BULLDOZE,     /**< Nivela la zona. */
    MP_CONNECT_TILE_ROAD,         /**< Pone carretera y repara la zona. */
    MP_CONNECT_TILE_RAILROAD,     /**< Pone via y repara la zona. */
    MP_CONNECT_TILE_WIRE          /**< Pone linea electrica y repara la zona. */
};

/* ------------------------------------------------------------------ */
/* Direcciones (Direction / Direction2 del original)                   */
/* ------------------------------------------------------------------ */

/** Direcciones cardinales, en el orden del original. */
enum MpDirection {
    MP_DIR_NORTH = 0,
    MP_DIR_NORTHEAST,
    MP_DIR_EAST,
    MP_DIR_SOUTHEAST,
    MP_DIR_SOUTH,
    MP_DIR_SOUTHWEST,
    MP_DIR_WEST,
    MP_DIR_NORTHWEST,
    MP_DIR_BEGIN = MP_DIR_NORTH,
    MP_DIR_END = MP_DIR_NORTHWEST,
    MP_DIR_INVALID = -1
};

/**
 * Direcciones en pasos de 45 grados (Direction2 del original).
 *
 * OJO: en el original `DIR2_INVALID` es el valor 0 y `DIR2_NORTH` es el 1.
 * Se reproduce exactamente porque el motor compara contra DIR2_BEGIN
 * (1) y DIR2_END (9) e incrementa de 2 en 2 (90 grados).
 */
enum MpDirection2 {
    MP_DIR2_INVALID = 0,
    MP_DIR2_NORTH = 1,
    MP_DIR2_NORTH_EAST,
    MP_DIR2_EAST,
    MP_DIR2_SOUTH_EAST,
    MP_DIR2_SOUTH,
    MP_DIR2_SOUTH_WEST,
    MP_DIR2_WEST,
    MP_DIR2_NORTH_WEST,
    MP_DIR2_BEGIN = MP_DIR2_NORTH,
    MP_DIR2_END = MP_DIR2_NORTH_WEST + 1
};

/* ------------------------------------------------------------------ */
/* Tipos de mapa para el filtro del cliente (MapType del original)     */
/* ------------------------------------------------------------------ */

enum MpMapType {
    MP_MAP_TYPE_ALL = 0,
    MP_MAP_TYPE_RES,
    MP_MAP_TYPE_COM,
    MP_MAP_TYPE_IND,
    MP_MAP_TYPE_POWER,
    MP_MAP_TYPE_ROAD,
    MP_MAP_TYPE_POPULATION_DENSITY,
    MP_MAP_TYPE_RATE_OF_GROWTH,
    MP_MAP_TYPE_TRAFFIC_DENSITY,
    MP_MAP_TYPE_POLLUTION,
    MP_MAP_TYPE_CRIME,
    MP_MAP_TYPE_LAND_VALUE,
    MP_MAP_TYPE_FIRE_RADIUS,
    MP_MAP_TYPE_POLICE_RADIUS,
    MP_MAP_TYPE_DYNAMIC,
    MP_MAP_TYPE_COUNT
};

/* ------------------------------------------------------------------ */
/* Utilidades numericas                                                */
/* ------------------------------------------------------------------ */

#define MP_MIN(a, b) ((a) < (b) ? (a) : (b))
#define MP_MAX(a, b) ((a) > (b) ? (a) : (b))

/** Limita `v` al rango [lo, hi]. */
static inline int32_t mp_clamp32(int32_t v, int32_t lo, int32_t hi)
{
    if (v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

/** Valor absoluto (`absoluteValue()` del upstream). */
static inline int32_t mp_abs32(int32_t v)
{
    return (v < 0) ? -v : v;
}

/* ------------------------------------------------------------------ */
/* Problemas de la ciudad (CityVotingProblems del original)             */
/* ------------------------------------------------------------------ */

enum MpCityVotingProblems {
    MP_CVP_CRIME = 0,
    MP_CVP_POLLUTION,
    MP_CVP_HOUSING,
    MP_CVP_TAXES,
    MP_CVP_TRAFFIC,
    MP_CVP_UNEMPLOYMENT,
    MP_CVP_FIRE,
    MP_CVP_NUMPROBLEMS,             /**< Numero de problemas (7). */
    MP_CVP_PROBLEM_COMPLAINTS = 4,  /**< Problemas de los que se queja el ciudadano. */
    MP_PROBNUM = 10                 /**< Tamano de la tabla de votos. */
};

/* Clases de ciudad (CityClass del original). */
enum MpCityClass {
    MP_CC_VILLAGE = 0,
    MP_CC_TOWN,
    MP_CC_CITY,
    MP_CC_CAPITAL,
    MP_CC_METROPOLIS,
    MP_CC_MEGALOPOLIS,
    MP_CC_NUM_CITIES
};

/** Efecto maximo de las carreteras sobre la puntuacion. */
#define MP_MAX_ROAD_EFFECT 32
/** Efecto maximo de las comisarías sobre la puntuacion. */
#define MP_MAX_POLICE_STATION_EFFECT 1000
/** Efecto maximo de los bomberos sobre la puntuacion. */
#define MP_MAX_FIRE_STATION_EFFECT 1000

/**
 * Rango de la valvula de demanda residencial (`RES_VALVE_RANGE`).
 *
 * El original (micropolis.h:259) usa 2000 para la residencial y 1500 para
 * la comercial y la industrial: los rangos NO son todos iguales.
 */
#define MP_RES_VALVE_RANGE 2000
/** Rango de la valvula de demanda comercial (`COM_VALVE_RANGE`). */
#define MP_COM_VALVE_RANGE 1500
/** Rango de la valvula de demanda industrial (`IND_VALVE_RANGE`). */
#define MP_IND_VALVE_RANGE 1500

/* ------------------------------------------------------------------ */
/* Potencia de las centrales (power.cpp)                               */
/* ------------------------------------------------------------------ */

/** Tiles que puede alimentar una central de carbon (power.cpp:76). */
#define MP_COAL_POWER_STRENGTH 700
/** Tiles que puede alimentar una central nuclear (power.cpp:79). */
#define MP_NUCLEAR_POWER_STRENGTH 2000

/* ------------------------------------------------------------------ */
/* Frecuencias del ciclo de simulacion (simulate.cpp:80-91)            */
/* ------------------------------------------------------------------ */

/**
 * Cada cuantos meses se toma la muestra del censo de 10 anos.
 *
 * `static const int CENSUS_FREQUENCY_10 = 4;` (simulate.cpp:80).
 */
#define MP_CENSUS_FREQUENCY_10 4

/**
 * Cada cuantos meses se toma la muestra del censo de 120 anos.
 *
 * `static const int CENSUS_FREQUENCY_120 = CENSUS_FREQUENCY_10 * 12;`
 * (simulate.cpp:86), es decir 48.
 */
#define MP_CENSUS_FREQUENCY_120 (MP_CENSUS_FREQUENCY_10 * 12)

/**
 * Cada cuantos meses se recauda el impuesto.
 *
 * `static const int TAX_FREQUENCY = 48;` (simulate.cpp:91).
 */
#define MP_TAX_FREQUENCY 48

/* ------------------------------------------------------------------ */
/* Numeros de aviso (MessageNumber del original, text.h:96)            */
/* ------------------------------------------------------------------ */

/**
 * Numeros de aviso (`MessageNumber` del original, text.h:96).
 *
 * Los VALORES son los del upstream y NO se tocan: el numero travels con el
 * original (de ahi lo leen las tablas de textos de la interfaz) y ademas lo
 * usan `doScenarioScore()` y `sendMessages()`.
 *
 * La lista es una copia literal de `text.h:96-146`, con los mismos numeros.
 */
enum MpMessageNumber {
    MP_MESSAGE_NEED_MORE_RESIDENTIAL = 1,  /**< Faltan zonas residenciales. */
    MP_MESSAGE_NEED_MORE_COMMERCIAL,       /**< Faltan zonas comerciales. */
    MP_MESSAGE_NEED_MORE_INDUSTRIAL,       /**< Faltan zonas industriales. */
    MP_MESSAGE_NEED_MORE_ROADS,            /**< Faltan carreteras. */
    MP_MESSAGE_NEED_MORE_RAILS,            /**< Faltan vias de tren. */
    MP_MESSAGE_NEED_ELECTRICITY,           /**< Construye una central. */
    MP_MESSAGE_NEED_STADIUM,               /**< Los vecinos piden un estadio. */
    MP_MESSAGE_NEED_SEAPORT,               /**< La industria pide un puerto. */
    MP_MESSAGE_NEED_AIRPORT,               /**< El comercio pide un aeropuerto. */
    MP_MESSAGE_HIGH_POLLUTION,             /**< Contaminacion muy alta. */
    MP_MESSAGE_HIGH_CRIME,                 /**< Crimen muy alto. */
    MP_MESSAGE_TRAFFIC_JAMS,               /**< Atascos de trafico. */
    MP_MESSAGE_NEED_FIRE_STATION,          /**< Piden bomberos. */
    MP_MESSAGE_NEED_POLICE_STATION,        /**< Piden policia. */
    MP_MESSAGE_BLACKOUTS_REPORTED,         /**< Apagones: mira el mapa electrico. */
    MP_MESSAGE_TAX_TOO_HIGH,               /**< El impuesto es demasiado alto. */
    MP_MESSAGE_ROAD_NEEDS_FUNDING,         /**< Las carreteras se deterioran. */
    MP_MESSAGE_FIRE_STATION_NEEDS_FUNDING, /**< Los bomberos necesitan fondos. */
    MP_MESSAGE_POLICE_NEEDS_FUNDING,       /**< La policia necesita fondos. */
    MP_MESSAGE_FIRE_REPORTED,              /**< Incendio. */
    MP_MESSAGE_MONSTER_SIGHTED,            /**< Un monstruo. */
    MP_MESSAGE_TORNADO_SIGHTED,            /**< Un tornado. */
    MP_MESSAGE_EARTHQUAKE,                 /**< Un terremoto. */
    MP_MESSAGE_PLANE_CRASHED,              /**< Un avion se ha estrellado. */
    MP_MESSAGE_SHIP_CRASHED,               /**< Un barco se ha hundido. */
    MP_MESSAGE_TRAIN_CRASHED,              /**< Un tren se ha estrellado. */
    MP_MESSAGE_HELICOPTER_CRASHED,         /**< Un helicoptero se ha estrellado. */
    MP_MESSAGE_HIGH_UNEMPLOYMENT,          /**< Desempleo alto. */
    MP_MESSAGE_NO_MONEY,                   /**< La ciudad se ha quedado sin dinero. */
    MP_MESSAGE_FIREBOMBING,                /**Bombardeo. */
    MP_MESSAGE_NEED_MORE_PARKS,            /**< Faltan parques. */
    MP_MESSAGE_EXPLOSION_REPORTED,         /**< Explosion. */
    MP_MESSAGE_NOT_ENOUGH_FUNDS,           /**< Fondos insuficientes. */
    MP_MESSAGE_BULLDOZE_AREA_FIRST,        /**< Hay que nivelar antes. */
    MP_MESSAGE_REACHED_TOWN,               /**< Poblacion: 2.000. */
    MP_MESSAGE_REACHED_CITY,               /**< Poblacion: 10.000. */
    MP_MESSAGE_REACHED_CAPITAL,            /**< Poblacion: 50.000. */
    MP_MESSAGE_REACHED_METROPOLIS,         /**< Poblacion: 100.000. */
    MP_MESSAGE_REACHED_MEGALOPOLIS,        /**< Poblacion: 500.000. */
    MP_MESSAGE_NOT_ENOUGH_POWER,           /**< Apagones: otra central. */
    MP_MESSAGE_HEAVY_TRAFFIC,              /**< Trafico intenso. */
    MP_MESSAGE_FLOODING_REPORTED,          /**< Inundacion. */
    MP_MESSAGE_NUCLEAR_MELTDOWN,           /**< Fundido de una central nuclear. */
    MP_MESSAGE_RIOTS_REPORTED,             /**< Disturbios. */
    MP_MESSAGE_STARTED_NEW_CITY,           /**< Nueva ciudad. */
    MP_MESSAGE_LOADED_SAVED_CITY,          /**< Ciudad cargada. */
    MP_MESSAGE_SCENARIO_WON,               /**< Escenario ganado. */
    MP_MESSAGE_SCENARIO_LOST,              /**< Escenario perdido. */
    MP_MESSAGE_ABOUT_MICROPOLIS,           /**< Sobre Micropolis. */
    MP_MESSAGE_SCENARIO_DULLSVILLE,        /**< Escenario Dullsville. */
    MP_MESSAGE_SCENARIO_SAN_FRANCISCO,     /**< Escenario San Francisco. */
    MP_MESSAGE_SCENARIO_HAMBURG,           /**< Escenario Hamburgo. */
    MP_MESSAGE_SCENARIO_BERN,              /**< Escenario Berna. */
    MP_MESSAGE_SCENARIO_TOKYO,             /**< Escenario Tokio. */
    MP_MESSAGE_SCENARIO_DETROIT,           /**< Escenario Detroit. */
    MP_MESSAGE_SCENARIO_BOSTON,            /**< Escenario Boston. */
    MP_MESSAGE_SCENARIO_RIO_DE_JANEIRO,    /**< Escenario Rio de Janeiro. */

    MP_MESSAGE_LAST = 57 /**< Ultimo aviso valido (text.h:155). */
};

#ifdef __cplusplus
}
#endif

#endif /* MP_TYPES_H */
