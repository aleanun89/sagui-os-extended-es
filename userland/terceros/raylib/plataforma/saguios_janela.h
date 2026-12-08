// SPDX-License-Identifier: GPL-3.0-only
/* saguios_janela.h - la ventana y la entrada de la libsagui para la plataforma PLATFORM_SAGUIOS de raylib (D639).
 * Las cabeceras de la libsagui y las de raylib definen nombres que chocan (Color, Rectangle, Image...): por eso todo lo
 * que toca jan_t y evento_t vive en saguios_janela.c y rcore_saguios.c solo ve punteros opacos y esta estructura. */
#ifndef SAGUIOS_JANELA_H_
#define SAGUIOS_JANELA_H_

/* Tipos de evento que devuelve sgr_evento. */
#define SGR_MOVER     1   /* x, y: posición en la ventana */
#define SGR_BOTAO_ABAIXO 2   /* botao: 0 izquierdo, 1 derecho, 2 central */
#define SGR_BOTAO_ACIMA  3
#define SGR_CARACTER  4   /* tecla: carácter (Latin-1 = punto de código); tecla 0x100 y más: teclas especiales (se ignoran) */
#define SGR_FECHAR    5
#define SGR_TAMANHO   6   /* x, y: nuevo tamaño (ya aplicado: sgr_tamanho da el mismo) */
#define SGR_RODA      7   /* y: muescas, positivo hacia arriba (como raylib) */
#define SGR_MOVER_CRU 8   /* con el ratón capturado: x, y = desplazamiento */
#define SGR_CAPTURA_SOLTA 9
#define SGR_RODA_H    10  /* x: muescas, positivo hacia la derecha */

typedef struct {
    int      tipo;
    int      x, y;
    int      botao;
    unsigned tecla;
} sgr_ev_t;

void *sgr_abrir(const char *titulo, int largura, int altura, int redimensionavel);
void  sgr_fechar(void *j);
void  sgr_mostrar(void *j);
void  sgr_tamanho(void *j, int *largura, int *altura);
int   sgr_evento(void *j, sgr_ev_t *e);                  /* 1 = hay evento; 0 = no hay más */
int   sgr_teclas(unsigned char mapa[32]);                /* teclas pulsadas (conjunto 1 de códigos de rastreo; 0x80 | c = extendidas); 1 = ventana con foco */
int   sgr_tela_cheia(void *j, int ligar);                /* 1 = lograda; el tamaño nuevo llega por sgr_tamanho */
void  sgr_cursor_visivel(void *j, int visivel);
void  sgr_captura(void *j, int ligar);                   /* captura del ratón (DisableCursor) */
unsigned sgr_ms(void);
void  sgr_dormir(unsigned ms);
void  sgr_copiar_texto(const char *t);
const char *sgr_colar_texto(void);                       /* buffer propio, válido hasta la siguiente llamada */

/* Audio (D639): la salida de sonido del sistema para el dispositivo de miniaudio (backend nulo con la escritura de SaguiOS, ver
 * fuentes/external/miniaudio.h). Abre la tarjeta la primera vez; sin tarjeta, tira el audio. f32 = 1 si los datos son float. */
void  sgr_audio_saida(int f32, unsigned canais, unsigned taxa, const void *dados, unsigned frames);
void  sgr_audio_fim(void);

#endif
