/* strings_es.c
 *
 * Micropolis para SaguiOS (D660) -- textos de la interfaz en español (UTF-8: SDL_ttf lo espera así).
 */

#include "ui.h"
#include "mp_ext.h"
#include "mp_message.h"
#include "mp_idioma.h"

static const char *const avisos[MP_MESSAGE_LAST + 1] = {
    "",
    N_("Hacen falta más zonas residenciales"),
    N_("Hacen falta más zonas comerciales"),
    N_("Hacen falta más zonas industriales"),
    N_("Hacen falta más carreteras"),
    N_("Hacen falta más vías de tren"),
    N_("Sin electricidad: construye una central"),
    N_("Los vecinos piden un estadio"),
    N_("La industria necesita un puerto"),
    N_("El comercio necesita un aeropuerto"),
    N_("La contaminación es muy alta"),
    N_("El crimen es muy alto"),
    N_("Atascos de tráfico"),
    N_("Los vecinos piden un parque de bomberos"),
    N_("Los vecinos piden una comisaría"),
    N_("Apagones: revisa la red eléctrica"),
    N_("Los impuestos son demasiado altos"),
    N_("Las carreteras se deterioran: faltan fondos"),
    N_("Los bomberos necesitan más fondos"),
    N_("La policía necesita más fondos"),
    N_("¡Incendio!"),
    N_("¡Un monstruo ataca la ciudad!"),
    N_("¡Un tornado azota la ciudad!"),
    N_("¡Terremoto!"),
    N_("Se ha estrellado un avión"),
    N_("Se ha hundido un barco"),
    N_("Ha chocado un tren"),
    N_("Se ha estrellado un helicóptero"),
    N_("Desempleo alto: faltan industrias y comercios"),
    N_("La ciudad se ha quedado sin dinero"),
    N_("¡Bombardeo!"),
    N_("Hacen falta más parques"),
    N_("Explosión"),
    N_("Fondos insuficientes"),
    N_("Nivela el terreno primero"),
    N_("La ciudad es ya un pueblo (2.000 habitantes)"),
    N_("Enhorabuena: ya es una ciudad (10.000)"),
    N_("Enhorabuena: ya es una capital (50.000)"),
    N_("Enhorabuena: ya es una metrópolis (100.000)"),
    N_("Enhorabuena: ya es una megalópolis (500.000)"),
    N_("No hay energía suficiente: otra central"),
    N_("Tráfico intenso"),
    N_("Inundación"),
    N_("¡Fusión del reactor nuclear!"),
    N_("Disturbios en la ciudad"),
    N_("Nueva ciudad"),
    N_("Ciudad cargada"),
    N_("¡Escenario superado!"),
    N_("Escenario perdido"),
    N_("Micropolis, de Will Wright"),
    N_("Escenario: Dullsville, 1900"),
    N_("Escenario: San Francisco, 1906 (terremoto)"),
    N_("Escenario: Hamburgo, 1944 (bombardeo)"),
    N_("Escenario: Berna, 1965 (tráfico)"),
    N_("Escenario: Tokio, 1957 (monstruo)"),
    N_("Escenario: Detroit, 1972 (crimen)"),
    N_("Escenario: Boston, 2010 (fusión nuclear)"),
};

const char *es_aviso(int num)
{
    return (num >= 1 && num <= MP_MESSAGE_LAST) ? TR(avisos[num]) : "";
}

const char *es_clase(int c)
{
    static const char *const n[] = { N_("Aldea"), N_("Pueblo"), N_("Ciudad"), N_("Capital"),
                                     N_("Metrópolis"), N_("Megalópolis") };
    return (c >= 0 && c < 6) ? TR(n[c]) : "?";
}

const char *es_problema(int p)
{
    static const char *const n[] = { N_("Crimen"), N_("Contaminación"), N_("Coste de la vivienda"),
                                     N_("Impuestos"), N_("Tráfico"), N_("Desempleo"), N_("Incendios") };
    return (p >= 0 && p < 7) ? TR(n[p]) : "?";
}

const char *es_escenario(int n)
{
    static const char *const s[] = { "", N_("Dullsville (1900)"), N_("San Francisco (1906)"),
                                     N_("Hamburgo (1944)"), N_("Berna (1965)"), N_("Tokio (1957)"),
                                     N_("Detroit (1972)"), N_("Boston (2010)"), N_("Río de Janeiro (2047)") };
    return (n >= 1 && n <= 8) ? TR(s[n]) : "";
}

const char *es_capa(int c)
{
    static const char *const s[CAPA_N] = { N_("Ciudad"), N_("Residencial"), N_("Comercial"), N_("Industrial"),
                                           N_("Energía"), N_("Tráfico"), N_("Contaminación"), N_("Crimen"),
                                           N_("Valor del suelo"), N_("Población") };
    return (c >= 0 && c < CAPA_N) ? TR(s[c]) : "";
}

const char *es_herramienta(int tool)
{
    switch (tool) {
        case MP_TOOL_QUERY: return TR("Consultar");
        case MP_TOOL_BULLDOZER: return TR("Bulldozer");
        case MP_TOOL_RESIDENTIAL: return TR("Zona residencial");
        case MP_TOOL_COMMERCIAL: return TR("Zona comercial");
        case MP_TOOL_INDUSTRIAL: return TR("Zona industrial");
        case MP_TOOL_ROAD: return TR("Carretera");
        case MP_TOOL_RAILROAD: return TR("Vía de tren");
        case MP_TOOL_SEAPORT: return TR("Puerto");
        case MP_TOOL_AIRPORT: return TR("Aeropuerto");
        case MP_TOOL_WIRE: return TR("Línea eléctrica");
        case MP_TOOL_COALPOWER: return TR("Central de carbón");
        case MP_TOOL_NUCLEARPOWER: return TR("Central nuclear");
        case MP_TOOL_POLICESTATION: return TR("Comisaría");
        case MP_TOOL_FIRESTATION: return TR("Parque de bomberos");
        case MP_TOOL_HOSPITAL: return TR("Hospital");
        case MP_TOOL_CHURCH: return TR("Iglesia");
        case MP_TOOL_STADIUM: return TR("Estadio");
        case MP_TOOL_PARK: return TR("Parque");
        case MP_TOOL_FOREST: return TR("Plantar árboles");
        case MPX_H_AVENIDA: return TR("Avenida");
        case MPX_H_AUTOVIA: return TR("Autovía");
        case MPX_H_SEMAFORO: return TR("Semáforos");
        case MPX_H_ROTONDA: return TR("Rotonda");
        case MPX_H_QUITAR: return TR("Quitar mejoras");
        case MPX_H_PARADA_BUS: return TR("Parada de autobús");
        case MPX_H_TRANVIA: return TR("Vía de tranvía");
        case MPX_H_PARADA_TRANVIA: return TR("Parada de tranvía");
        case MPX_H_TUBERIA: return TR("Tubería");
        case MPX_H_BOMBA: return TR("Bomba de agua");
        case MPX_H_DEPOSITO: return TR("Depósito");
        case MPX_H_DEPURADORA: return TR("Depuradora");
        case MPX_H_TUNEL: return TR("Túnel de metro");
        case MPX_H_ESTACION: return TR("Estación de metro");
        case MPX_H_EST_TREN: return TR("Estación de tren");
        case MPX_H_HOTEL: return TR("Hotel");
        case MPX_H_SOLAR: return TR("Central solar");
        case MPX_H_COLEGIO: return TR("Colegio");
        case MPX_H_INSTITUTO: return TR("Instituto");
        case MPX_H_UNIVERSIDAD: return TR("Universidad");
        case MPX_H_BIBLIOTECA: return TR("Biblioteca");
        case MPX_H_PISTAS: return TR("Pistas deportivas");
        case MPX_H_APARCAMIENTO: return TR("Aparcamiento");
        case MPX_H_EXCAVAR: return TR("Excavar");
        default: return "?";
    }
}

/** Una línea que explica para qué sirve cada herramienta (globo de ayuda del panel izquierdo). */
const char *es_herramienta_desc(int tool)
{
    switch (tool) {
        case MP_TOOL_QUERY: return TR("Mira qué hay en una casilla");
        case MP_TOOL_BULLDOZER: return TR("Derriba y despeja el terreno");
        case MP_TOOL_RESIDENTIAL: return TR("Viviendas: aquí vive la gente");
        case MP_TOOL_COMMERCIAL: return TR("Tiendas y oficinas");
        case MP_TOOL_INDUSTRIAL: return TR("Fábricas: dan trabajo y contaminan");
        case MP_TOOL_ROAD: return TR("Une las zonas; arrastra para trazar");
        case MP_TOOL_RAILROAD: return TR("Transporte sin atascos");
        case MP_TOOL_SEAPORT: return TR("Hace crecer la industria (en la costa)");
        case MP_TOOL_AIRPORT: return TR("Hace crecer el comercio");
        case MP_TOOL_WIRE: return TR("Lleva la electricidad a las zonas");
        case MP_TOOL_COALPOWER: return TR("Barata, pero contamina");
        case MP_TOOL_NUCLEARPOWER: return TR("Mucha energía; riesgo de fusión");
        case MP_TOOL_POLICESTATION: return TR("Baja el crimen a su alrededor");
        case MP_TOOL_FIRESTATION: return TR("Apaga los incendios cercanos");
        case MP_TOOL_HOSPITAL: return TR("Servicio de salud");
        case MP_TOOL_CHURCH: return TR("Lugar de culto");
        case MP_TOOL_STADIUM: return TR("Los vecinos lo piden al crecer");
        case MP_TOOL_PARK: return TR("Sube el valor del suelo");
        case MP_TOOL_FOREST: return TR("Planta árboles");
        case MPX_H_AVENIDA: return TR("Más capacidad y velocidad; arrastra sobre la calle");
        case MPX_H_AUTOVIA: return TR("Mucha capacidad; las zonas no salen a ella");
        case MPX_H_SEMAFORO: return TR("En un cruce: menos atascos");
        case MPX_H_ROTONDA: return TR("En un cruce: aún menos atascos y humo");
        case MPX_H_QUITAR: return TR("Deja la carretera como calle");
        case MPX_H_PARADA_BUS: return TR("Luego, en Transporte, crea una línea con sus paradas");
        case MPX_H_TRANVIA: return TR("Vía sobre la calle; arrastra para tenderla");
        case MPX_H_PARADA_TRANVIA: return TR("Sobre la vía: dos o más forman una línea");
        case MPX_H_TUBERIA: return TR("Lleva el agua a las zonas de encima y al lado");
        case MPX_H_BOMBA: return TR("Ocupa la casilla de arriba; calle al lado y corriente cerca; junto al agua da más");
        case MPX_H_DEPOSITO: return TR("Guarda el agua que sobra; ocupa la casilla de arriba y necesita calle");
        case MPX_H_DEPURADORA: return TR("Sin ella el agua contamina; ocupa la casilla de arriba y necesita calle");
        case MPX_H_TUNEL: return TR("Une las estaciones; arrastra para excavarlo");
        case MPX_H_ESTACION: return TR("En una calle o un solar junto a ella; únelas con túneles");
        case MPX_H_EST_TREN: return TR("Sobre la vía del tren; la línea se crea en Transporte");
        case MPX_H_HOTEL: return TR("Aloja visitantes: crece si vienen más de los que caben; necesita corriente y calle");
        case MPX_H_EXCAVAR: return TR("Quita lo que hay en el subsuelo (y su edificio de arriba)");
        case MPX_H_SOLAR: return TR("3x3, sin humo; menos que el carbón y más en verano");
        case MPX_H_COLEGIO: return TR("Viviendas cercanas más atractivas; calle al lado y corriente");
        case MPX_H_INSTITUTO: return TR("Sube la educación media; calle al lado y corriente");
        case MPX_H_UNIVERSIDAD: return TR("Mucha educación media: atrae industria limpia");
        case MPX_H_BIBLIOTECA: return TR("Barata; suma a la educación media");
        case MPX_H_PISTAS: return TR("Viviendas cercanas más atractivas y más turismo");
        case MPX_H_APARCAMIENTO: return TR("Junto a comercios e industrias: la mitad de su tráfico");
        default: return "";
    }
}
