/* herramientas.c
 *
 * Micropolis para SaguiOS (D660) -- tabla de herramientas del panel izquierdo (grupos, teclas, iconos y tamaño).
 */

#include "ui.h"
#include "mp_idioma.h"
#include "mp_ext.h"
#include "mp_tool.h"

/* Las mayúsculas acentuadas de estas etiquetas se dibujan con ui_texto_mayus (D674b): la SDL_ttf recorta el acento. */
const char *const herr_grupos[] = { N_("HERRAMIENTAS"), N_("ZONAS"), N_("TRANSPORTE"), N_("ELECTRICIDAD"), N_("SERVICIOS"), N_("PARQUES"),
                                    N_("CARRETERAS Y CRUCES"), N_("TRANSPORTE COLECTIVO"), N_("SUBSUELO"), N_("AGUA"), N_("METRO"), N_("TURISMO"),
                                    N_("EDUCACIÓN"),
                                    NULL };

const HerrDef herr_tabla[] = {
    { MP_TOOL_QUERY,         0, SDLK_q, ICO_CONSULTA,   1 },
    { MP_TOOL_BULLDOZER,     0, SDLK_b, ICO_BULLDOZER,  1 },
    { MP_TOOL_RESIDENTIAL,   1, SDLK_r, ICO_RES,        3 },
    { MP_TOOL_COMMERCIAL,    1, SDLK_c, ICO_COM,        3 },
    { MP_TOOL_INDUSTRIAL,    1, SDLK_i, ICO_IND,        3 },
    { MP_TOOL_ROAD,          2, SDLK_t, ICO_CARRETERA,  1 },
    { MP_TOOL_RAILROAD,      2, SDLK_v, ICO_VIA,        1 },
    { MP_TOOL_SEAPORT,       2, SDLK_o, ICO_PUERTO,     4 },
    { MP_TOOL_AIRPORT,       2, SDLK_a, ICO_AEROPUERTO, 6 },
    { MP_TOOL_WIRE,          3, SDLK_e, ICO_CABLE,      1 },
    { MP_TOOL_COALPOWER,     3, SDLK_u, ICO_CARBON,     4 },
    { MP_TOOL_NUCLEARPOWER,  3, SDLK_x, ICO_NUCLEAR,    4 },
    { MP_TOOL_POLICESTATION, 4, SDLK_p, ICO_POLICIA,    3 },
    { MP_TOOL_FIRESTATION,   4, SDLK_f, ICO_BOMBEROS,   3 },
    { MP_TOOL_HOSPITAL,      4, SDLK_h, ICO_HOSPITAL,   3 },
    { MP_TOOL_CHURCH,        4, SDLK_g, ICO_IGLESIA,    3 },
    { MP_TOOL_STADIUM,       4, SDLK_s, ICO_ESTADIO,    4 },
    { MP_TOOL_PARK,          5, SDLK_k, ICO_PARQUE,     1 },
    { MP_TOOL_FOREST,        5, SDLK_y, ICO_ARBOLES,    1 },
};

const int herr_n = (int)(sizeof(herr_tabla) / sizeof(herr_tabla[0]));

/* Las de los módulos de ampliación (D664): solo salen si la ciudad tiene el módulo; las del subsuelo, en su vista. */
static const HerrDef herr_ext[] = {
    { MPX_H_AVENIDA,        6, SDLK_n, ICO_AVENIDA,        1 },
    { MPX_H_AUTOVIA,        6, SDLK_m, ICO_AUTOVIA,        2 },   /* D665: dos casillas de ancho */
    { MPX_H_SEMAFORO,       6, SDLK_l, ICO_SEMAFORO,       1 },
    { MPX_H_ROTONDA,        6, SDLK_j, ICO_ROTONDA,        1 },
    { MPX_H_QUITAR,         6, 0,      ICO_QUITAR,         1 },
    { MPX_H_APARCAMIENTO,   6, 0,      ICO_APARCAMIENTO,   3 },   /* D674: 3x2 */
    { MPX_H_PARADA_BUS,     7, SDLK_z, ICO_PARADA_BUS,     1 },
    { MPX_H_TRANVIA,        7, SDLK_w, ICO_TRANVIA,        1 },
    { MPX_H_PARADA_TRANVIA, 7, SDLK_d, ICO_PARADA_TRANVIA, 1 },
    { MPX_H_EST_TREN,       7, 0,      ICO_EST_TREN,       1 },   /* D665 */
    { MPX_H_HOTEL,         11, 0,      ICO_HOTEL,          3 },   /* D666 */
    { MPX_H_COLEGIO,       12, 0,      ICO_COLEGIO,        3 },   /* D674: 3x2 */
    { MPX_H_INSTITUTO,     12, 0,      ICO_INSTITUTO,      3 },   /* 3x2 */
    { MPX_H_UNIVERSIDAD,   12, 0,      ICO_UNIVERSIDAD,    4 },   /* 4x3 */
    { MPX_H_BIBLIOTECA,    12, 0,      ICO_BIBLIOTECA,     2 },
    { MPX_H_PISTAS,        12, 0,      ICO_PISTAS,         2 },
};
/* D669: la central solar va en el grupo de la electricidad, tras la nuclear. */
static const HerrDef herr_solar = { MPX_H_SOLAR, 3, 0, ICO_SOLAR, 3 };
static const HerrDef herr_sub[] = {
    { MP_TOOL_QUERY,        8, SDLK_q, ICO_CONSULTA,       1 },
    { MPX_H_EXCAVAR,        8, SDLK_b, ICO_EXCAVAR,        1 },
    { MPX_H_TUBERIA,        9, SDLK_t, ICO_TUBERIA,        1 },
    { MPX_H_BOMBA,          9, SDLK_o, ICO_BOMBA,          1 },
    { MPX_H_DEPOSITO,       9, SDLK_d, ICO_DEPOSITO,       1 },
    { MPX_H_DEPURADORA,     9, SDLK_f, ICO_DEPURADORA,     1 },
    { MPX_H_TUNEL,         10, SDLK_n, ICO_TUNEL,          1 },
    { MPX_H_ESTACION,      10, SDLK_m, ICO_ESTACION,       1 },
};

int herr_lista(const App *a, HerrDef *out, int max)
{
    uint32_t m = mp_ext_modulos(a->sim);
    int i, n = 0;

    if (a->subsuelo && m) {
        for (i = 0; i < (int)(sizeof(herr_sub) / sizeof(herr_sub[0])) && n < max; i++) {
            uint32_t req = mp_ext_modulo_de(herr_sub[i].tool);
            if (req == 0 || (req & m)) out[n++] = herr_sub[i];
        }
        return n;
    }
    for (i = 0; i < herr_n && n < max; i++) {
        out[n++] = herr_tabla[i];
        if (herr_tabla[i].tool == MP_TOOL_NUCLEARPOWER && (m & MPX_SOLAR) && n < max) out[n++] = herr_solar;   /* D669 */
    }
    for (i = 0; i < (int)(sizeof(herr_ext) / sizeof(herr_ext[0])) && n < max; i++) {
        if (mp_ext_modulo_de(herr_ext[i].tool) & m) out[n++] = herr_ext[i];
    }
    return n;
}

int herr_lado(int tool)
{
    int i;
    for (i = 0; i < herr_n; i++) {
        if (herr_tabla[i].tool == tool) return herr_tabla[i].lado;
    }
    for (i = 0; i < (int)(sizeof(herr_ext) / sizeof(herr_ext[0])); i++) {
        if (herr_ext[i].tool == tool) return herr_ext[i].lado;
    }
    if (tool == MPX_H_SOLAR) return 3;
    return 1;
}

void herr_medida(int tool, int *w, int *h)
{
    int t = mp_ext_edif_tipo(tool);
    if (t >= 0) mp_ext_edif_medida(t, w, h);
    else *w = *h = herr_lado(tool);
}

int herr_coste(int tool)
{
    if (tool == MPX_H_AUTOVIA) return mp_ext_coste(tool) * 4;     /* un bloque de 2x2 */
    if (mp_ext_edif_tipo(tool) >= 0) return mp_ext_edif_coste(mp_ext_edif_tipo(tool));     /* D674 */
    return tool >= MPX_H_PRIMERA ? mp_ext_coste(tool) : mp_tool_cost(tool);
}
