/* SPDX-License-Identifier: GPL-3.0-only */
/* mp_ext.h
 *
 * Micropolis para SaguiOS (D664) -- módulos de ampliación del motor.
 *
 * Los módulos amplían la simulación sin tocar el modo clásico:
 *
 *   - MPX_CARRETERAS  tipos de vía (calle, avenida, autovía) con distinta capacidad, coste, velocidad y contaminación;
 *   - MPX_CONTROL     control de tráfico en los cruces (semáforos y rotondas);
 *   - MPX_AGUA        red de agua en el subsuelo (tuberías, bombas, depósitos y depuradoras): sin agua las zonas
 *                     crecen menos;
 *   - MPX_TRANSPORTE  transporte público: autobús y tranvía en la superficie y metro en el subsuelo, con paradas y
 *                     líneas que quitan coches de las calles y dan valor al suelo;
 *   - MPX_IMPUESTOS   (D666) un impuesto para cada sector: residencial, comercial e industrial, cada uno con su efecto
 *                     en la demanda de su zona y su parte de la recaudación;
 *   - MPX_SOLAR       (D669) centrales solares de 3x3: electricidad sin humo, menos que el carbón y según la estación;
 *   - MPX_EDUCACION   (D674) colegios, institutos, universidad, bibliotecas y pistas deportivas: más crecimiento y
 *                     valor del suelo en las viviendas de alrededor, «educación media» de la ciudad que, alta, atrae
 *                     industria limpia (más demanda industrial, menos humo); las pistas suman turismo;
 *   - MPX_APARCAMIENTOS (D674) aparcamientos: menos tráfico de los comercios e industrias de alrededor;
 *   - MPX_TURISMO     (D666) atractivo de la ciudad (parques, costa, estadios, aeropuerto, valor del suelo; el crimen y la
 *                     contaminación lo bajan), visitantes desde la propia ciudad y los vecinos conectados, hoteles (zonas
 *                     comerciales marcadas como hotel) con su ocupación, tasa hotelera y valor del suelo alrededor.
 *
 * REGLA: con los módulos apagados (`sim->ext == NULL`, lo normal) el motor es el original bit a bit. Todos los
 * ganchos del motor (ver la lista al final) empiezan por `if (sim->ext)` y no consumen el generador aleatorio del
 * motor cuando no hay módulos; el banco diferencial (`tests/diff_test.c`, `tests/dorado/`) lo vigila.
 *
 * Los datos de los módulos viven en capas propias, nunca en el mapa de tiles del motor: el mapa sigue teniendo los
 * mismos 1024 tiles y la simulación clásica los interpreta igual.
 *
 *   - superficie (`via`): un byte por casilla sobre las carreteras del motor (tipo de vía, control del cruce,
 *     paradas, vía de tranvía);
 *   - subsuelo (`sub`): un byte por casilla (tubería, túnel de metro y edificio subterráneo).
 *
 * FICHERO: una ciudad con módulos se guarda como la clásica (27.120 bytes, idénticos) seguida de un bloque «MPXT»
 * (ver mp_ext.c). El cargador del port acepta los dos tamaños; una ciudad clásica se carga y se guarda igual que antes.
 */

#ifndef MP_EXT_H
#define MP_EXT_H

#include "mp_sim.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Módulos (bits). */
enum {
    MPX_CARRETERAS = 1,
    MPX_CONTROL = 2,
    MPX_AGUA = 4,
    MPX_TRANSPORTE = 8,
    MPX_IMPUESTOS = 16,     /* D666: un impuesto para cada sector (residencial, comercial, industrial) */
    MPX_TURISMO = 32,       /* D666: visitantes, hoteles, tasa hotelera y valor del suelo */
    MPX_SOLAR = 64,         /* D669: centrales solares */
    MPX_EDUCACION = 128,    /* D674: colegios, institutos, universidad, bibliotecas y pistas deportivas */
    MPX_APARCAMIENTOS = 256, /* D674: aparcamientos */
    MPX_TODOS = 511
};

/* Capa de superficie (sobre las carreteras del motor). */
#define MPX_V_TIPO      0x03u    /* 0 calle, 1 avenida, 2 autovía */
#define MPX_V_CONTROL   0x0cu    /* 0 nada, 4 semáforo, 8 rotonda */
#define MPX_V_SEMAFORO  0x04u
#define MPX_V_ROTONDA   0x08u
#define MPX_V_BUS       0x10u    /* parada de autobús */
#define MPX_V_TRANVIA   0x20u    /* vía de tranvía */
#define MPX_V_PTRANVIA  0x40u    /* parada de tranvía (sobre la vía) */
#define MPX_V_ETREN     0x80u    /* estación de tren (D665: sobre una vía del tren, no sobre una carretera) */

enum { MPX_CALLE = 0, MPX_AVENIDA = 1, MPX_AUTOVIA = 2 };

/* Capa del subsuelo. */
#define MPX_S_TUBO      0x01u    /* tubería de agua */
#define MPX_S_TUNEL     0x02u    /* túnel del metro */
#define MPX_S_EDIF      0x70u    /* edificio (valor >> 4) */
#define MPX_S_EDIF_SH   4

enum { MPX_E_NADA = 0, MPX_E_BOMBA, MPX_E_DEPOSITO, MPX_E_DEPURADORA, MPX_E_ESTACION, MPX_E_N };

/* D669: presencia en la superficie de los edificios del subsuelo.
 *
 * Bomba, depósito, depuradora y estación de metro ocupan su casilla en la superficie como un edificio: el mapa del
 * motor lleva allí una casilla propia (sin uso en el original: el atlas la pinta como tierra) con los bits de
 * nivelable, inflamable y conductor. El motor la trata entonces como cualquier edificio sin tocar su código: no se
 * construye encima (pide nivelar y la nivelación automática no la quita), la excavadora la derriba, el fuego y la
 * inundación la alcanzan y la corriente pasa por ella. Si la casilla deja de ser la suya, el edificio de abajo se
 * pierde (con aviso). La estación también puede abrir su boca en la acera de una calle (la calle sigue siéndolo).
 * Túneles y tuberías solo existen bajo tierra y no ocupan nada arriba.
 * `MPX_S_SUPERF` marca los edificios con presencia vigilada; los de ficheros anteriores no la llevan (siguen como
 * antes) hasta que su casilla está libre y tiene calle al lado: entonces se adoptan. */
#define MPX_S_SUPERF    0x80u
#define MPX_T_AGUA      1019     /* bomba, depósito o depuradora */
#define MPX_T_METRO     1020     /* estación de metro en un solar */
#define MPX_T_SOLAR     1021     /* las nueve casillas de una central solar */
#define MPX_T_EDIF      1022     /* D674: las casillas de un edificio de la educación o de un aparcamiento */
#define MPX_T_BITS      (MP_BULLBIT | MP_BURNBIT | MP_CONDBIT)

/* D669: avisos de los módulos al jugador (el cliente los saca con `mp_ext_aviso`). */
enum {
    MPX_AV_NADA = 0,
    MPX_AV_DERRIBADO,        /* dato: MPX_E_* derribado por la excavadora o lo que ocupó su casilla */
    MPX_AV_QUEMADO,          /* dato: MPX_E_* perdido por el fuego o el agua */
    MPX_AV_SIN_CALLE,        /* dato: MPX_E_*: sin calle al lado no funciona */
    MPX_AV_BOMBA_SIN_LUZ,    /* bomba sin corriente cerca */
    MPX_AV_RED_SIN_BOMBA,    /* dato: zonas con tubería en una red sin bomba (tramo cortado) */
    MPX_AV_FALTA_AGUA,       /* dato: zonas sin agua por falta de bombas */
    MPX_AV_ESTACION_SOLA,    /* estación sin túnel a otra estación */
    MPX_AV_SOLAR_PERDIDA,    /* central solar derribada o quemada */
    MPX_AV_EDIF_PERDIDO,     /* D674: dato: MPX_ED_* | 256 si se derribó (sin él, fuego o agua) */
    MPX_AV_EDIF_SIN_CALLE,   /* D674: dato: MPX_ED_* sin calle al lado */
    MPX_AV_EDIF_SIN_LUZ,     /* D674: dato: MPX_ED_* sin corriente */
    MPX_AV_EDU_BAJA,         /* D674: dato: educación media (baja) | (tipo a construir + 1) << 8 (D674b); x, y: el barrio que más pide un colegio o -1 */
    MPX_AV_N
};

typedef struct MpxAviso {
    int16_t codigo, x, y, dato;
} MpxAviso;

#define MPX_MAX_AVISOS 16
#define MPX_MAX_SOLARES 64

/* D674: edificios de varias casillas en la superficie (educación y aparcamientos). */
enum { MPX_ED_COLEGIO = 0, MPX_ED_INSTITUTO, MPX_ED_UNIVERSIDAD, MPX_ED_BIBLIOTECA, MPX_ED_PISTAS, MPX_ED_APARCAMIENTO,
       MPX_ED_N };
#define MPX_MAX_EDIF 160
#define MPX_EDIF_CALLE    1u     /* tiene calle al lado */
#define MPX_EDIF_LUZ      2u     /* le llega la corriente (o no la necesita) */
#define MPX_EDIF_FUNCIONA 4u     /* las dos cosas y su módulo activo */

/** D674: un edificio de la educación o un aparcamiento: (x, y) es su esquina noroeste. */
typedef struct MpxEdif {
    int16_t x, y;
    uint8_t tipo;           /**< MPX_ED_*. */
    uint8_t estado;         /**< Calculado: MPX_EDIF_*. */
} MpxEdif;

/** D669: una central solar (centro de sus 3x3 casillas). */
typedef struct MpxSolar {
    int16_t x, y;
    int16_t produccion;     /**< Calculado: lo que da este mes (casillas que puede alimentar). */
} MpxSolar;

/* Herramientas de los módulos (fuera del rango de las del motor, MP_TOOL_*). */
enum {
    MPX_H_PRIMERA = 100,
    MPX_H_AVENIDA = MPX_H_PRIMERA,
    MPX_H_AUTOVIA,
    MPX_H_SEMAFORO,
    MPX_H_ROTONDA,
    MPX_H_PARADA_BUS,
    MPX_H_TRANVIA,
    MPX_H_PARADA_TRANVIA,
    MPX_H_TUBERIA,
    MPX_H_BOMBA,
    MPX_H_DEPOSITO,
    MPX_H_DEPURADORA,
    MPX_H_TUNEL,
    MPX_H_ESTACION,
    MPX_H_EXCAVAR,          /* quita lo del subsuelo */
    MPX_H_QUITAR,           /* quita lo de los módulos en la superficie (deja la carretera como calle) */
    MPX_H_EST_TREN,         /* D665: estación de tren sobre la vía */
    MPX_H_HOTEL,            /* D666: hotel (zona comercial de 3x3 marcada como hotel) */
    MPX_H_SOLAR,            /* D669: central solar de 3x3 */
    MPX_H_COLEGIO,          /* D674: educación (huella según mp_ext_edif_medida) */
    MPX_H_INSTITUTO,
    MPX_H_UNIVERSIDAD,
    MPX_H_BIBLIOTECA,
    MPX_H_PISTAS,
    MPX_H_APARCAMIENTO,     /* D674: aparcamiento */
    MPX_H_ULTIMA
};

/* Modos de transporte público (D665: el tren, el cuarto). */
enum { MPX_BUS = 0, MPX_TRANVIA_M = 1, MPX_METRO = 2, MPX_TREN = 3, MPX_NMODOS = 4 };

#define MPX_MAX_PARADAS 256

/** Una parada o estación de transporte público (se recalculan en cada ciclo). */
typedef struct MpxParada {
    int16_t x, y;
    int16_t comp;           /**< Componente conexa de su red (-1 si no tiene). */
    int16_t linea;          /**< D665: línea que la sirve (la de más capacidad si son varias) o -1. */
    int16_t activa;         /**< Su línea funciona (dos paradas conectadas y algún vehículo). */
    int16_t plazas;         /**< Viajes que aún admite en este ciclo. */
    int16_t destinos;       /**< D669: tipos de zona que tiene cerca (bit 1 << MP_ZT_*). */
} MpxParada;

/* ---- D665: flota y líneas ----
 *
 * Cada modo tiene tres modelos de vehículo (catálogo fijo, `mp_ext_modelo`) con su precio, plazas, velocidad y coste
 * mensual. Una línea la crea el jugador: un modo, un modelo, cuántos vehículos, la tarifa y sus paradas (en orden).
 * Funciona si tiene dos paradas de su modo en la misma red y algún vehículo. */
#define MPX_MODELOS_POR_MODO 3
#define MPX_MAX_LINEAS 32
#define MPX_LINEA_PARADAS 16
#define MPX_RUTA_MAX 640        /**< Casillas de la ruta dibujada de una línea (D674b). */
#define MPX_MAX_VEHICULOS 40

typedef struct MpxModelo {
    const char *nombre;
    int modo;
    int precio;             /**< Comprar un vehículo. */
    int plazas;
    int velocidad;          /**< 1 lenta, 2 normal, 3 rápida. */
    int coste_mes;          /**< Lo que cuesta cada vehículo al mes (personal, energía, mantenimiento). */
    const char *nota;
} MpxModelo;

enum { MPX_TARIFA_BARATA = 0, MPX_TARIFA_NORMAL, MPX_TARIFA_CARA, MPX_NTARIFAS };

typedef struct MpxLinea {
    uint8_t usada;
    uint8_t modo;
    uint8_t modelo;         /**< 0..2 dentro del modo. */
    uint8_t tarifa;
    uint8_t vehiculos;
    uint8_t color;          /**< Índice de la paleta de líneas. */
    uint8_t n_paradas;
    uint8_t numero;         /**< El número que se ve («Bus 3»). */
    int16_t px[MPX_LINEA_PARADAS], py[MPX_LINEA_PARADAS];
    /* --- calculado (no se guarda) --- */
    int16_t validas;        /**< Paradas que existen y están en la misma red que la primera. */
    int16_t activa;
    int16_t plazas_ciclo;   /**< Capacidad por ciclo de toda la línea. */
    int16_t frecuencia;     /**< 0..100: vehículos y velocidad frente a la longitud. */
    int16_t reparto;        /**< % de los viajes de las zonas servidas que la usan. */
    int16_t zonas;          /**< Centros de zona que sirve. */
    int16_t destinos[3];    /**< D669: paradas válidas con cada tipo de zona cerca (por MP_ZT_*). */
    int32_t viajes, viajes_mes, viajes_ano; /**< Mes en curso, último mes completo y último año. */
    int32_t ingresos_ano;   /**< Billetes del año en curso. */
    /* D674b: la ruta por la red (carretera, vía o túnel) de una parada a la siguiente, casilla a casilla; las
     * paradas sin camino entre ellas no la dibujan. Cada casilla es x * MP_WORLD_H + y; 0xffff separa tramos. */
    int16_t ruta_n;
    uint16_t ruta[MPX_RUTA_MAX];
} MpxLinea;

/* ---- vecinos por borde ----
 *
 * Cada borde del mapa es una ciudad vecina ficticia. Lo comparten todas las conexiones con el exterior: las
 * carreteras, las vías del tren y los túneles del metro que llegan al borde (se cuentan en cada ciclo) y, en el
 * futuro, el turismo (rutas de visitantes) y el comercio de recursos (importaciones y exportaciones). El nombre y la
 * población se fijan al activar los módulos y se guardan con la ciudad. */
enum { MPX_BORDE_N = 0, MPX_BORDE_E, MPX_BORDE_S, MPX_BORDE_O, MPX_NBORDES };
enum { MPX_CONEX_CARRETERA = 0, MPX_CONEX_TREN, MPX_CONEX_METRO, MPX_CONEX_TUBERIA, MPX_NCONEX };

typedef struct MpxVecino {
    char nombre[24];
    int32_t poblacion;                  /**< Ficticia; la usarán turismo y comercio. */
    int16_t conexiones[MPX_NCONEX];     /**< Casillas del borde con cada tipo de conexión (calculado). */
    int32_t reservado[4];               /**< Para turismo y comercio (sección «VECI», versión 1). */
} MpxVecino;

/* ---- D666: impuestos por sector y turismo ---- */
enum { MPX_SECTOR_RES = 0, MPX_SECTOR_COM, MPX_SECTOR_IND, MPX_NSECTORES };
#define MPX_MAX_HOTELES 160
#define MPX_TASA_MAX 20

typedef struct MpxHotel {
    int16_t x, y;           /**< Centro de la zona comercial. */
    /* --- calculado --- */
    int16_t plazas;         /**< Según lo que ha crecido la zona (0 si está vacía o sin corriente). */
    int16_t ocupadas;       /**< Plazas ocupadas de media en el último mes. */
} MpxHotel;

/** Estado de los módulos. Lo crea `mp_ext_activar` y cuelga de `sim->ext`. */
typedef struct MpExt {
    uint32_t modulos;                         /**< MPX_* activos. */
    uint8_t via[MP_WORLD_MAX_TILES];     /**< Superficie (x * MP_WORLD_H + y, como el mapa del motor). */
    uint8_t sub[MP_WORLD_MAX_TILES];     /**< Subsuelo. */
    MpxVecino vecinos[MPX_NBORDES];

    /* --- calculado en cada ciclo (no se guarda) --- */
    uint8_t agua[MP_WORLD_MAX_TILES];    /**< 0 seco, 1 red con agua, 2 regado (cerca de una tubería con agua),
                                                   3 tubería o edificio sin agua. */
    uint8_t zona_agua[MP_WORLD_MAX_TILES]; /**< Centros de zona: 0 sin agua, 1 con agua depurada, 2 sin depurar. */
    int16_t cob[MP_WORLD_MAX_TILES];     /**< Parada que da servicio a la casilla (modo << 12 | índice) o -1. */
    MpxParada paradas[MPX_NMODOS][MPX_MAX_PARADAS];
    int16_t n_paradas[MPX_NMODOS];
    int16_t n_lineas[MPX_NMODOS];             /**< Líneas que funcionan de cada modo. */
    MpxLinea lineas[MPX_MAX_LINEAS];          /**< D665 (se guardan en la sección «LINE»). */
    int16_t lineas_migrar;                    /**< Ciudad anterior a las líneas: crearlas de sus paradas. */
    int32_t transporte_coste_ano;             /**< Lo que cuesta la flota al año (calculado). */
    int32_t transporte_ingresos;              /**< Billetes del último año cobrado. */

    /* --- agua: balance del último ciclo --- */
    int32_t agua_produccion;                  /**< Lo que dan las bombas con corriente. */
    int32_t agua_demanda;                     /**< Lo que piden las zonas conectadas. */
    int32_t agua_servida;                     /**< Lo servido a las zonas. */
    int32_t agua_depurada;                    /**< Capacidad de las depuradoras conectadas. */
    int32_t deposito_cap;                     /**< Capacidad de los depósitos conectados. */
    int32_t deposito_nivel;                   /**< Agua guardada en los depósitos (se guarda en el fichero). */
    int32_t zonas_con_agua, zonas_sin_agua;

    /* --- transporte: viajes --- */
    int32_t viajes[MPX_NMODOS];               /**< Viajes del mes en curso. */
    int32_t viajes_mes[MPX_NMODOS];           /**< Viajes del último mes completo. */
    int32_t viajes_total;                     /**< Desde que se activó el módulo (se guarda). */
    int32_t viajes_coche;                     /**< Viajes en coche del mes en curso. */
    int32_t coche_mes;

    /* --- economía --- */
    int32_t mantenimiento;                    /**< Coste anual de lo construido con los módulos. */
    int32_t ultimo_cobro;                     /**< Lo cobrado el último año. */

    /* --- estado interno --- */
    uint32_t azar;                            /**< Generador propio (no toca el del motor). */
    int32_t credito_paso;                     /**< Velocidad de las vías rápidas en `tryDrive`. */
    int16_t mes_ant;
    int16_t recalcular;                       /**< Tras cargar: rehacer las redes con la electricidad ya calculada. */

    /* --- D666: impuestos por sector (se guardan en «IMPU») --- */
    int16_t tasa[MPX_NSECTORES];              /**< 0..MPX_TASA_MAX, en %. */

    /* --- D666: turismo (se guarda en «HOTL») --- */
    int16_t tasa_hotel;                       /**< Tasa hotelera, 0..MPX_TASA_MAX, en %. */
    int16_t n_hoteles;
    MpxHotel hoteles[MPX_MAX_HOTELES];
    int32_t tur_visitantes_ano;               /**< Pernoctaciones del año en curso. */
    /* calculado en cada ciclo */
    int16_t tur_atractivo;                    /**< 0..100. */
    int16_t tur_ocupacion;                    /**< % de las plazas ocupadas. */
    int32_t tur_demanda;                      /**< Visitantes que querrían dormir en la ciudad (al mes). */
    int32_t tur_plazas, tur_ocupadas;         /**< Plazas hoteleras y ocupadas (al mes). */
    int32_t tur_ingreso_ano;                  /**< Lo que da la tasa hotelera al año, al ritmo de ahora. */
    int32_t tur_gasto_ano;                    /**< Lo que gastan los visitantes en el comercio al año (estimado). */
    int16_t tur_parques, tur_costa, tur_estadios, tur_aeropuertos, tur_puertos; /**< Lo que se cuenta como atractivo. */

    /* --- D669: avisos al jugador (cola) y cuándo se dio por última vez cada aviso de estado --- */
    MpxAviso avisos[MPX_MAX_AVISOS];
    int16_t n_avisos;
    int32_t aviso_cuando[MPX_AV_N];
    int32_t viajes_sin_destino;               /**< Viajes que no hicieron en transporte público porque su línea no
                                                   lleva a ninguna zona del tipo que buscaban (mes en curso). */
    int32_t sin_destino_mes;                  /**< Lo mismo, del último mes completo. */

    /* --- D669: centrales solares (se guardan en «SOLA») --- */
    int16_t n_solares;
    MpxSolar solares[MPX_MAX_SOLARES];
    int32_t solar_produccion;                 /**< Lo que dan todas este mes (calculado). */

    /* --- D674: educación y aparcamientos (se guardan en «EDUC» y «APAR») --- */
    int16_t n_edif;
    MpxEdif edif[MPX_MAX_EDIF];
    /* calculado en cada ciclo */
    uint8_t edu[MP_WORLD_MAX_TILES];          /**< Bits 1 << MPX_ED_* de los edificios que funcionan y cubren la casilla. */
    int16_t edu_indice;                       /**< Educación media de la ciudad, 0..100. */
    int16_t edu_cob[4];                       /**< % de residentes con plaza en colegio, instituto, universidad, biblioteca. */
    int32_t edu_residentes;                   /**< Residentes de las zonas residenciales (como la población del motor). */
    int16_t edu_funcionan, edu_pistas, n_aparca;  /**< Edificios que funcionan (educación, pistas, aparcamientos). */
    int16_t edu_mas_industria;                /**< Lo que suma a la válvula industrial en cada ajuste (0..80). */
    int16_t edu_menos_humo;                   /**< % de humo menos junto a la industria (0..30). */
    int16_t edu_humo_quitado;                 /**< % del humo de las zonas industriales quitado en el último barrido. */
    int16_t aparca_pct;                       /**< % del tráfico que suma el viaje en curso (100 o menos junto a un aparcamiento). */
    int16_t edu_mes_ant;
    int32_t aparca_viajes, aparca_mes;        /**< Viajes que aparcaron (mes en curso y último mes). */
} MpExt;

/* ---- registro de módulos ----
 *
 * Cada módulo se describe con una entrada de la tabla `mp_ext_tabla` (mp_ext.c): un módulo nuevo (p. ej. turismo o
 * comercio) añade su bit, su fichero mp_ext_<nombre>.c con su `MpxModulo`, y su fila en la tabla. El núcleo (bit 0,
 * siempre activo) guarda las capas comunes (superficie, subsuelo, vecinos). */

/** Escritor de secciones del bloque de guardado (opaco). */
typedef struct MpxEscritor MpxEscritor;
/** Escribe una sección «etiqueta» (4 letras) con su versión. 1 = bien. */
int mpx_seccion(MpxEscritor *w, const char *etiqueta, uint16_t version, const void *datos, uint32_t len);

/** Capa del minimapa que aporta un módulo: `valor` da 0..255 (o -1: se ve la ciudad atenuada). */
typedef struct MpxCapa {
    const char *nombre;
    const char *bajo, *alto;            /**< Textos de los extremos de la leyenda. */
    uint32_t c0, c1, c2;                /**< Rampa de color (0xRRGGBB). */
    int (*valor)(const MpSim *sim, int x, int y);
} MpxCapa;

typedef struct MpxModulo {
    uint32_t bit;                       /**< MPX_*; 0 = núcleo común. */
    const char *clave;                  /**< Para `--modulos` («agua»). */
    const char *nombre;                 /**< Para la interfaz («Red de agua»). */
    const char *descripcion;
    void (*iniciar)(MpSim *sim);                    /**< Al activarlo (puede ser NULL). */
    void (*fase)(MpSim *sim, int fase);             /**< Tras cada fase del ciclo del motor (0..15). */
    void (*tras_suelo)(MpSim *sim);                 /**< Tras el escaneo de contaminación y valor del suelo. */
    int  (*guardar)(MpSim *sim, MpxEscritor *w);    /**< Escribe sus secciones (1 = bien). */
    /** Lee una sección; devuelve 1 si era suya. Las secciones que ningún módulo reconoce se saltan. */
    int  (*cargar)(MpSim *sim, const char *etiqueta, uint16_t version, const uint8_t *datos, uint32_t len);
    const MpxCapa *capas;               /**< Capas del minimapa (la lista acaba en nombre NULL) o NULL. */
} MpxModulo;

extern const MpxModulo *const mp_ext_tabla[];
extern const int mp_ext_n_modulos;

/** Capas del minimapa de los módulos activos: la i-ésima (NULL si no hay tantas). */
const MpxCapa *mp_ext_capa(const MpSim *sim, int i);

/* ---- ciclo de vida ---- */

/** Activa los módulos `modulos` (MPX_*) en la ciudad (crea `sim->ext` si no existe). 0 = bien. */
int  mp_ext_activar(MpSim *sim, uint32_t modulos);
/** Quita los módulos y vuelve al modo clásico. */
void mp_ext_desactivar(MpSim *sim);
/** Los módulos activos (0 en el modo clásico). */
uint32_t mp_ext_modulos(const MpSim *sim);
static inline MpExt *mp_ext(const MpSim *sim) { return (MpExt *)sim->ext; }

/** Lee «carreteras,control,agua,transporte» o «todos» o «ninguno». */
uint32_t mp_ext_de_texto(const char *s);

/* ---- fichero ---- */

/** Cabecera del bloque de los módulos (ver el formato en mp_ext.c). */
#define MPX_BLOQUE_MAGIA "MPXT"
#define MPX_BLOQUE_VERSION 2

/** ¿El fichero abierto (FILE *, de `size` bytes) es una ciudad clásica con el bloque de los módulos detrás? Deja el
 *  fichero al principio. */
int  mp_ext_fichero_ampliado(void *f, long size, long tam_clasico);
/** Tras leer la ciudad clásica de f (FILE *): si `hay_bloque`, lee el bloque de los módulos y los activa; si no, quita
 *  los módulos (una ciudad clásica o un escenario se cargan en modo clásico). Siempre 1 (un bloque dañado se ignora y
 *  la ciudad queda en modo clásico). */
int  mp_ext_cargar(MpSim *sim, void *f, int hay_bloque);
/** Tras escribir la ciudad clásica en f (FILE *): añade el bloque de los módulos si la ciudad los tiene. 1 = bien. */
int  mp_ext_guardar(MpSim *sim, void *f);

/* ---- herramientas ---- */

/** Aplica una herramienta de los módulos. Devuelve MP_TOOLRESULT_*. */
int  mp_ext_herramienta(MpSim *sim, int tool, int x, int y);
/** Arrastre en línea (como `mp_tool_drag`) para las herramientas lineales. */
void mp_ext_arrastrar(MpSim *sim, int tool, int x0, int y0, int x1, int y1);
/** Coste de construcción de la herramienta (por casilla). */
int  mp_ext_coste(int tool);
/** ¿La herramienta es del subsuelo? */
int  mp_ext_es_subsuelo(int tool);
/** ¿Se puede arrastrar (vías, tuberías, túneles)? */
int  mp_ext_arrastrable(int tool);
/** ¿Qué módulo necesita la herramienta? */
uint32_t mp_ext_modulo_de(int tool);

/* ---- consultas para el cliente ---- */

/** ¿La casilla es una carretera del motor (calle, puente o cruce con cable)? */
int  mp_ext_es_carretera(const MpSim *sim, int x, int y);
/** Tipo de vía de la casilla (MPX_CALLE si no hay módulos o no es carretera). */
int  mp_ext_tipo_via(const MpSim *sim, int x, int y);
/** Número de carreteras vecinas (N, E, S, O); `mascara` (si no es NULL) recibe 1 N, 2 E, 4 S, 8 O. */
int  mp_ext_vecinas(const MpSim *sim, int x, int y, int *mascara);
uint8_t mp_ext_via(const MpSim *sim, int x, int y);
uint8_t mp_ext_sub(const MpSim *sim, int x, int y);
int  mp_ext_agua(const MpSim *sim, int x, int y);
/* ---- D665: flota y líneas ---- */

/** Modelo `m` (0..2) del modo `modo`, o NULL. */
const MpxModelo *mp_ext_modelo(int modo, int m);
/** Nombre del modo («Autobús», «Tranvía», «Metro», «Tren»). */
const char *mp_ext_nombre_modo(int modo);
/** Crea una línea vacía del modo (con su número y color); devuelve su índice o -1 si no caben más. */
int  mp_ext_linea_nueva(MpSim *sim, int modo);
/** Borra la línea y vende sus vehículos (devuelve el 50 %). */
void mp_ext_linea_borrar(MpSim *sim, int l);
/** Añade la parada (x, y) al final de la línea o la quita si ya estaba. 1 añadida, 0 quitada, -1 no es una parada
 *  de su modo (o la línea está llena). */
int  mp_ext_linea_parada(MpSim *sim, int l, int x, int y);
/** Compra (`n` > 0) o vende (`n` < 0) vehículos. Devuelve MP_TOOLRESULT_*. */
int  mp_ext_linea_vehiculos(MpSim *sim, int l, int n);
/** Cambia el modelo: vende los vehículos (50 %) y compra los mismos del modelo nuevo. MP_TOOLRESULT_*. */
int  mp_ext_linea_modelo(MpSim *sim, int l, int m);
/** Crea líneas para las paradas que no tienen (una por red con dos paradas libres o más), con dos vehículos del
 *  modelo básico si hay fondos. Devuelve cuántas creó. */
int  mp_ext_lineas_automaticas(MpSim *sim);
/** ¿Es (x, y) una parada o estación del modo? */
int  mp_ext_es_parada(const MpSim *sim, int modo, int x, int y);
/** Línea que sirve la casilla (-1 si ninguna). */
int  mp_ext_linea_de(const MpSim *sim, int x, int y);

/** Modo (MPX_BUS...) de la parada que sirve la casilla, o -1. */
int  mp_ext_cobertura(const MpSim *sim, int x, int y);

/* ---- D666: impuestos por sector y turismo ---- */

/** Nombre del sector («Residencial», «Comercial», «Industrial»). */
const char *mp_ext_nombre_sector(int sector);
/** Cambia el impuesto de un sector (0..MPX_TASA_MAX) y recalcula el impuesto medio de la ciudad (`city_tax`). */
void mp_ext_poner_tasa(MpSim *sim, int sector, int tasa);
/** Cambia la tasa hotelera (0..MPX_TASA_MAX). */
void mp_ext_poner_tasa_hotel(MpSim *sim, int tasa);
/** Lo que se recaudará en impuestos este año (sin el multiplicador de la dificultad), por sector si `por_sector` no es
 *  NULL (tres sectores y la tasa hotelera). `t_clasico` es lo que daría el impuesto único. */
int32_t mp_ext_recaudacion(const MpSim *sim, int32_t t_clasico, int32_t por_sector[MPX_NSECTORES + 1]);
/** ¿Hay un hotel con centro en (x, y)? Devuelve su índice o -1. */
int  mp_ext_hotel_en(const MpSim *sim, int x, int y);
/** Índice del hotel cuya zona de 3x3 contiene (x, y), o -1. */
int  mp_ext_hotel_de(const MpSim *sim, int x, int y);

/* ---- D669: superficie, avisos, consejos y centrales solares ---- */

/** ¿Tiene (x, y) una calle (o carretera) al lado, o es ella misma una calle? */
int  mp_ext_acceso(const MpSim *sim, int x, int y);
/** ¿Funciona el edificio del subsuelo de la casilla i? (con presencia en la superficie, si tiene calle al lado). */
int  mp_ext_edificio_funciona(const MpSim *sim, int i);
/** Saca el aviso más antiguo de la cola (1) o 0 si no hay. */
int  mp_ext_aviso(MpSim *sim, MpxAviso *a);
/** Añade un aviso a la cola; si `estado`, no lo repite en medio año de la ciudad (avisos de estado). */
void mpx_avisar(MpSim *sim, int codigo, int x, int y, int dato, int estado);
/** Consejo número i (0, 1...) para el jugador sobre lo que falta en las redes, con la casilla a la que lleva; NULL
 *  si no hay más. El texto vale hasta la siguiente llamada. */
const char *mp_ext_consejo(MpSim *sim, int i, int *x, int *y);
/** Índice de la central solar cuyas 3x3 casillas contienen (x, y), o -1. */
int  mp_ext_solar_de(const MpSim *sim, int x, int y);
/** Lo que da una central solar en el mes `mes` (0..11). */
int  mp_ext_solar_mes(int mes);

/* ---- D674: educación y aparcamientos ---- */

/** Huella (ancho y alto en casillas) del edificio MPX_ED_*. */
void mp_ext_edif_medida(int tipo, int *w, int *h);
/** MPX_ED_* que pone la herramienta, o -1 si no es de estas. */
int  mp_ext_edif_tipo(int tool);
/** Nombre del edificio («Colegio»...). */
const char *mp_ext_nombre_edif(int tipo);
/** Coste de construir y radio que cubre el edificio MPX_ED_*. */
int  mp_ext_edif_coste(int tipo);
int  mp_ext_edif_radio(int tipo);
/** Pone el edificio con el clic en (cx, cy) (su centro, como las zonas). MP_TOOLRESULT_*. */
int  mp_ext_poner_edif(MpSim *sim, int tipo, int cx, int cy);
/** Índice del edificio que ocupa (x, y), o -1. */
int  mp_ext_edif_de(const MpSim *sim, int x, int y);
/** Mantenimiento anual de estos edificios. */
int  mp_ext_edif_mantenimiento(const MpSim *sim);
/** Pistas deportivas que funcionan (para el turismo). */
int  mp_ext_pistas(const MpSim *sim);

/* ---- ganchos del motor (solo con `sim->ext`) ----
 *
 *   mp_sim.c       mp_simulate(): mp_ext_fase() al final de cada fase; mp_sim_free(): mp_ext_desactivar().
 *   mp_zone.c      doResidential/doCommercial/doIndustrial: mp_ext_ajuste_zona() tras la penalización por falta
 *                  de corriente.
 *   mp_traffic.c   findPerimeterRoad: mp_ext_sin_acceso(); makeTraffic: mp_ext_viaje_publico(); tryDrive:
 *                  mp_ext_paso(); tryGo: mp_ext_direccion(); addToTrafficDensityMap: mp_ext_incremento_trafico().
 *   mp_scan.c      al final de pollutionTerrainLandValueScan: mp_ext_tras_suelo().
 *   mp_simulate.c  setValves: mp_ext_tasas() (D666: el impuesto de cada sector en su válvula); collectTax:
 *                  mp_ext_recaudacion() (D666: impuestos por sector y tasa hotelera).
 *   mp_power.c     doPowerScan: mp_ext_energia() (D669: las centrales solares entran en la red y suman potencia).
 *   mp_message.c   sendMessages: mp_ext_centrales() (D669: con centrales solares no se pide una central).
 *   mp_simulate.c  setValves: mp_ext_demanda_industria() (D674: la educación media atrae industria limpia).
 *   mp_fileio.c    loadFileDir: acepta el tamaño ampliado (mp_ext_fichero_ampliado) y llama a mp_ext_cargar();
 *                  saveFile: mp_ext_guardar() tras la parte clásica.
 */
void    mp_ext_fase(MpSim *sim, int fase);
int16_t mp_ext_ajuste_zona(MpSim *sim, const MpPosition *pos, int16_t zscore, int tipo);
int     mp_ext_sin_acceso(const MpSim *sim, int x, int y);
int     mp_ext_viaje_publico(MpSim *sim, const MpPosition *zona, int32_t destino);
int     mp_ext_paso(MpSim *sim, const MpPosition *pos);
int32_t mp_ext_direccion(MpSim *sim, const MpPosition *pos, int32_t dir_last, const int32_t dirs[4]);
int     mp_ext_incremento_trafico(MpSim *sim, const MpPosition *pos);
void    mp_ext_tras_suelo(MpSim *sim);
/** D666: si el módulo de impuestos está activo, deja en `tasas` el impuesto de cada sector y devuelve 1. */
int     mp_ext_tasas(const MpSim *sim, int16_t tasas[MPX_NSECTORES]);
/** D669: mete las centrales solares en la pila eléctrica y devuelve la potencia que suman (0 sin el módulo). */
int32_t mp_ext_energia(MpSim *sim);
/** D669: centrales solares enteras (cuentan como centrales para los avisos del motor). */
int     mp_ext_centrales(const MpSim *sim);
/** D674: lo que la educación media suma a la válvula industrial en setValves (0 sin el módulo). */
int     mp_ext_demanda_industria(const MpSim *sim);

/* ---- internos (mp_ext_*.c) ---- */
extern const MpxModulo mpx_mod_nucleo, mpx_mod_carreteras, mpx_mod_control, mpx_mod_agua, mpx_mod_transporte;
extern const MpxModulo mpx_mod_impuestos, mpx_mod_turismo, mpx_mod_solar, mpx_mod_educacion, mpx_mod_aparcamientos;
/** D674: término de la educación en el zscore de las zonas residenciales. */
int16_t mpx_educacion_zona(MpSim *sim, const MpPosition *pos, int16_t zscore, int tipo);
/** D674: consejos de la educación y los aparcamientos (sigue la cuenta `k` de mp_ext_consejo). */
const char *mpx_consejo_educacion(MpSim *sim, int i, int *k, int *cx, int *cy, char *texto, int n);
/** D674: la zona residencial que más pide un colegio. */
int  mpx_falta_colegio(const MpSim *sim, int *bx, int *by);
/** D674: el viaje que empieza en `zona` (mira si tiene un aparcamiento cerca) y lo que suma cada paso con él. */
void mpx_aparcamiento_viaje(MpSim *sim, const MpPosition *zona);
int  mpx_aparcamiento_trafico(const MpSim *sim, int inc);
/** D669: la central solar (tool MPX_H_SOLAR) con centro en (x, y); MP_TOOLRESULT_*. */
int  mp_ext_poner_solar(MpSim *sim, int x, int y, int coste);
/** D669: deja libre (x, y) para un edificio: tierra, o lo que la nivelación automática quita (árboles, escombros).
 *  Devuelve MP_TOOLRESULT_OK y suma a *coste lo de nivelar, o NEED_BULLDOZE / FAILED. No cambia nada. */
int  mpx_casilla_libre(const MpSim *sim, int x, int y, int *coste);
/** D669: comprueba en cada ciclo que los edificios del subsuelo siguen en su casilla de la superficie. */
void mpx_vigilar_superficie(MpSim *sim);
/** D669: ¿hay corriente a 2 casillas o menos de (x, y)? (lo que necesita una bomba). */
int  mpx_corriente_cerca(const MpSim *sim, int x, int y);
/** D666: el hotel (tool MPX_H_HOTEL) en (x, y), centro de la zona; MP_TOOLRESULT_*. */
int  mp_ext_poner_hotel(MpSim *sim, int x, int y, int coste);
void mp_ext_redes_agua(MpSim *sim);
void mp_ext_redes_transporte(MpSim *sim);
void mp_ext_vecinos(MpSim *sim);
int  mp_ext_mantenimiento(const MpSim *sim);
uint32_t mp_ext_azar(MpExt *e);
/** Lectura de enteros little-endian de una sección. */
uint32_t mpx_u32(const uint8_t *p);

#ifdef __cplusplus
}
#endif

#endif /* MP_EXT_H */
