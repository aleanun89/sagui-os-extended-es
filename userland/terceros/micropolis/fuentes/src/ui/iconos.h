/* iconos.h
 *
 * Micropolis para SaguiOS (D660) -- iconos vectoriales dibujados con pintura.c (sin SDL): los de las herramientas en
 * color y los de la interfaz en blanco (se tiñen al dibujarlos). Se diseñan en una rejilla de 32 y se pintan al lado
 * que se pida, con los bordes suavizados.
 */

#ifndef MP_ICONOS_H
#define MP_ICONOS_H

#include <stdint.h>

enum {
    /* herramientas (color) */
    ICO_CONSULTA, ICO_BULLDOZER, ICO_RES, ICO_COM, ICO_IND, ICO_CARRETERA, ICO_VIA, ICO_PUERTO, ICO_AEROPUERTO,
    ICO_CABLE, ICO_CARBON, ICO_NUCLEAR, ICO_POLICIA, ICO_BOMBEROS, ICO_HOSPITAL, ICO_IGLESIA, ICO_ESTADIO,
    ICO_PARQUE, ICO_ARBOLES,
    /* herramientas de los módulos de ampliación (D664, color) */
    ICO_AVENIDA, ICO_AUTOVIA, ICO_SEMAFORO, ICO_ROTONDA, ICO_PARADA_BUS, ICO_TRANVIA, ICO_PARADA_TRANVIA,
    ICO_TUBERIA, ICO_BOMBA, ICO_DEPOSITO, ICO_DEPURADORA, ICO_TUNEL, ICO_ESTACION, ICO_EXCAVAR, ICO_QUITAR,
    ICO_EST_TREN, ICO_HOTEL, ICO_SOLAR,
    ICO_COLEGIO, ICO_INSTITUTO, ICO_UNIVERSIDAD, ICO_BIBLIOTECA, ICO_PISTAS, ICO_APARCAMIENTO,   /* D674 */
    /* interfaz (blanco) */
    ICO_NUEVA, ICO_ABRIR, ICO_GUARDAR, ICO_ESCENARIOS, ICO_PRESUPUESTO, ICO_EVALUACION, ICO_AYUDA,
    ICO_PAUSA, ICO_PLAY1, ICO_PLAY2, ICO_PLAY3, ICO_CERRAR, ICO_MONEDA, ICO_PERSONAS, ICO_CALENDARIO,
    ICO_CAPAS, ICO_IZQ, ICO_DER, ICO_AVISO, ICO_INFO, ICO_MAS, ICO_MENOS, ICO_LUPA_MAS, ICO_LUPA_MENOS,
    ICO_SUBSUELO, ICO_SUPERFICIE, ICO_MARCA, ICO_AJUSTES, ICO_PANTALLA /* D674c */,
    ICO_N
};

#define ICO_PRIMERO_UI ICO_NUEVA

/** Pinta el icono id en px (lado x lado, ARGB; se borra a transparente antes). */
void icono_pintar(int id, uint32_t *px, int lado);

#endif /* MP_ICONOS_H */
