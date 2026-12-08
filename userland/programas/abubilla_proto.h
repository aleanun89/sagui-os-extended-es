// SPDX-License-Identifier: GPL-3.0-only
/* abubilla_proto.h - el modelo común de Abubilla y la capa de protocolos (D542).
 *
 * Abubilla habla con una «cuenta»: un protocolo (Matrix hoy; XMPP y quizá IRC después) más lo que ese protocolo
 * necesita. El programa solo conoce este modelo (salas, mensajes) y la tabla de funciones protocolo_t; cada protocolo
 * vive en su cabecera (abubilla_matrix.h) y empuja lo que llega por las llamadas de retorno de abcb_t. Así XMPP entra
 * como otra tabla protocolo_t sin tocar la interfaz, y el cifrado de extremo a extremo (vodozemac) como un envoltorio
 * dentro de la tabla de Matrix (enviar_texto / sincronizar cifran y descifran).
 *
 * Todo el texto del programa es Latin-1 (como el resto de SaguiOS): los protocolos convierten de y a UTF-8. */
#ifndef ABUBILLA_PROTO_H
#define ABUBILLA_PROTO_H
#include "sagui.h"

#define AB_ID      112     /* ids de sala, evento y usuario (los de Matrix son cortos; el resto se corta) */
#define AB_NOMBRE  64
#define AB_URL     200

enum { MT_TEXTO, MT_AVISO, MT_IMAGEN, MT_FICHERO, MT_CIFRADO, MT_SISTEMA, MT_ZUMBIDO };

/* Estado de presencia (de uno mismo y de los contactos): en Matrix online / unavailable / offline. «Ocupado» es local: viaja como «unavailable». */
enum { PR_DESCONECTADO, PR_DISPONIBLE, PR_AUSENTE, PR_OCUPADO };

/* Progreso de una subida (0-100; -1 = ninguna): lo mueve el protocolo y lo dibuja la ventana. */
extern volatile int ab_subida_pct;

typedef struct {
    char  id[AB_ID];          /* id del evento ("" = enviado por nosotros y aún sin confirmar) */
    char  rem[AB_ID];         /* quién lo envía (id de usuario) */
    char  nombre[AB_NOMBRE];  /* su nombre para mostrar */
    int   tipo;               /* MT_* */
    bool  propio;
    bool  editado;
    char *texto;              /* Latin-1; en las imágenes y ficheros, la leyenda o el nombre */
    char  fichero[96];        /* nombre del fichero (imágenes y ficheros) */
    char  url[AB_URL];        /* mxc://... */
    unsigned tam;
    char  mime[48];
    char  resp[AB_ID];        /* id del evento al que responde ("" = no responde) */
} abmsg_t;

/* Estados de la conexión. */
enum { AB_CONECTANDO, AB_EN_LINEA, AB_SIN_RED, AB_CADUCADA };

/* Lo que el protocolo cuenta al programa. Todas se llaman desde el hilo de sincronización o el de acciones. */
typedef struct {
    void (*sala)(void *ctx, const char *id, const char *nombre, int directa, int cifrada, int invitacion, int no_leidos, const char *contacto);   /* -1 = sin cambio; contacto = el otro de una directa */
    void (*presencia)(void *ctx, const char *usuario, int estado, const char *mensaje);
    void (*favorita)(void *ctx, const char *sala, int si);
    void (*mensaje)(void *ctx, const char *sala, const abmsg_t *m, int nuevo);        /* nuevo: llegó en vivo (suena); 0 = historia */
    void (*edicion)(void *ctx, const char *sala, const char *evento, const char *texto);
    void (*escribiendo)(void *ctx, const char *sala, const char *quienes);            /* "" = nadie */
    void (*recibo)(void *ctx, const char *sala, const char *evento, const char *quien);
    void (*salio)(void *ctx, const char *sala);
    void (*estado)(void *ctx, int estado, const char *texto);
    void (*sincronizado)(void *ctx);                                                  /* acabó la primera sincronización */
} abcb_t;

typedef struct protocolo {
    const char *id;           /* "matrix" */
    /* Abre la sesión; deja el token en el llavero y la cuenta en el fichero de cuentas la hace el programa con lo que devuelve. */
    int (*iniciar_sesion)(void *cta, const char *servidor, const char *usuario, const char *clave, char *err, int max);
    int (*cerrar_sesion)(void *cta);
    /* Un ciclo de sincronización (puede esperar hasta 30 s en el servidor); 0 = bien, < 0 = fallo de red, -2 = sesión caducada. */
    int (*sincronizar)(void *cta, const abcb_t *cb, void *ctx);
    int (*enviar_texto)(void *cta, const char *sala, const char *texto, const char *resp, char *err, int max);
    int (*enviar_fichero)(void *cta, const char *sala, const char *ruta, char *err, int max);
    int (*descargar)(void *cta, const char *url, int miniatura, const char *destino, char *err, int max);
    int (*unirse)(void *cta, const char *sala_o_alias, char *err, int max);
    int (*crear_sala)(void *cta, const char *nombre, char *err, int max);
    int (*salir_sala)(void *cta, const char *sala, char *err, int max);
    int (*escribiendo)(void *cta, const char *sala, int si);
    int (*leido)(void *cta, const char *sala, const char *evento);
    int (*presencia)(void *cta, int estado, const char *mensaje);   /* la de uno mismo */
    int (*favorita)(void *cta, const char *sala, int si);
    int (*zumbido)(void *cta, const char *sala);
} protocolo_t;

#endif
