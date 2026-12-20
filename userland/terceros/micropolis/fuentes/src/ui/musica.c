/* SPDX-License-Identifier: GPL-3.0-only */
/* musica.c
 *
 * Micropolis para SaguiOS (D669) -- música de fondo: piezas MIDI libres (dominio público, ver datos/musica/CREDITOS.txt)
 * con el sintetizador de la libsagui (audio_midi.c), en orden aleatorio.
 *
 *   - La lista sale de <datos>/musica/lista.txt (un fichero por línea; «#» comenta), así se pueden añadir piezas sin
 *     tocar el programa.
 *   - El orden lo baraja un generador propio sembrado con el reloj: nunca el del motor (la simulación no cambia).
 *   - Entre pieza y pieza, unos segundos de silencio; no se repite la última al barajar de nuevo.
 *   - Volumen 0..10 y apagado en los Ajustes (ajustes.txt: musica=, volumen_musica=).
 *   - El sintetizador corre en la llamada de la tarjeta de sonido: cada cambio de pieza va con el cerrojo del
 *     dispositivo, como en Tzar (D417). Sin tarjeta de sonido (o sin sintetizador en esta compilación: el cliente del
 *     PC y el de Android no lo enlazan salvo con MP_MIDI) no suena nada y el juego sigue igual.
 */

#include "ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(SAGUI_MICROPOLIS) || defined(MP_MIDI)
#include "audio_midi.h"
#define CON_MIDI 1
#else
#define CON_MIDI 0
#endif

#define MAX_PIEZAS 32
#define PAUSA_MS 4000

static struct {
    char nombres[MAX_PIEZAS][64];
    int n;
    int orden[MAX_PIEZAS], pos;
    char dir[200];
    uint32_t semilla;
    SDL_AudioDeviceID dev;
    int volumen;                 /* 0..10 */
    volatile int acabada;        /* la pieza terminó (lo pone la llamada de la tarjeta) */
    Uint32 pausa_hasta;
    int ultima;
#if CON_MIDI
    midi_t *midi;
    uint8_t *datos;
#endif
} M;

static uint32_t azar(void)
{
    M.semilla = M.semilla * 1664525u + 1013904223u;
    return M.semilla >> 8;
}

/* Fisher-Yates con el generador propio; la primera nueva no es la última que sonó. */
static void barajar(void)
{
    int i;
    for (i = 0; i < M.n; i++) M.orden[i] = i;
    for (i = M.n - 1; i > 0; i--) {
        int j = (int)(azar() % (uint32_t)(i + 1)), t = M.orden[i];
        M.orden[i] = M.orden[j];
        M.orden[j] = t;
    }
    if (M.n > 1 && M.orden[0] == M.ultima) {
        int t = M.orden[0];
        M.orden[0] = M.orden[M.n - 1];
        M.orden[M.n - 1] = t;
    }
    M.pos = 0;
}

#if CON_MIDI
static void llamada(void *ud, Uint8 *flujo, int len)
{
    int16_t *pcm = (int16_t *)flujo;
    unsigned cuadros = (unsigned)len / 4, hechos = 0;
    (void)ud;
    if (M.midi != NULL && !M.acabada) {
        int r = midi_ler(M.midi, pcm, cuadros);
        if (r <= 0) M.acabada = 1;
        else hechos = (unsigned)r;
    }
    if (hechos < cuadros) memset(pcm + hechos * 2, 0, (cuadros - hechos) * 4);
    if (M.volumen < 10) {
        unsigned i;
        for (i = 0; i < hechos * 2; i++) pcm[i] = (int16_t)(pcm[i] * M.volumen / 10);
    }
}

static uint8_t *leer_fichero(const char *ruta, uint32_t *n)
{
    FILE *f = fopen(ruta, "rb");
    uint8_t *d;
    long t;
    if (f == NULL) return NULL;
    fseek(f, 0, SEEK_END);
    t = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (t <= 0 || t > (1L << 20) || (d = (uint8_t *)malloc((size_t)t)) == NULL) {
        fclose(f);
        return NULL;
    }
    if (fread(d, 1, (size_t)t, f) != (size_t)t) {
        free(d);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *n = (uint32_t)t;
    return d;
}

/* Cambia la pieza que suena (NULL: ninguna). */
static void poner(midi_t *nuevo, uint8_t *datos)
{
    midi_t *viejo;
    uint8_t *vd;
    SDL_LockAudioDevice(M.dev);
    viejo = M.midi;
    vd = M.datos;
    M.midi = nuevo;
    M.datos = datos;
    M.acabada = nuevo == NULL;
    SDL_UnlockAudioDevice(M.dev);
    if (viejo) midi_fechar(viejo);
    free(vd);
}

static void siguiente(void)
{
    int intentos;
    for (intentos = 0; intentos < M.n; intentos++) {
        char ruta[300];
        uint32_t n = 0;
        uint8_t *d;
        int k, erro = 0;
        midi_t *m;
        if (M.pos >= M.n) barajar();
        k = M.orden[M.pos++];
        snprintf(ruta, sizeof(ruta), "%s/%s", M.dir, M.nombres[k]);
        if ((d = leer_fichero(ruta, &n)) == NULL) continue;
        m = midi_abrir_memoria(d, n, &erro);         /* copia los datos */
        free(d);
        if (m == NULL) {
            fprintf(stderr, "micropolis: %s no es un MIDI válido (%d)\n", ruta, erro);
            continue;
        }
        M.ultima = k;
        printf("micropolis: musica %s\n", M.nombres[k]);
        poner(m, NULL);
        return;
    }
    poner(NULL, NULL);
}
#endif

void musica_iniciar(App *a)
{
    char ruta[260], l[128];
    FILE *f;

    memset(&M, 0, sizeof(M));
    M.ultima = -1;
    M.volumen = a->mus_vol;
    if (!CON_MIDI || !a->mus_on || a->sin_musica) return;
    snprintf(M.dir, sizeof(M.dir), "%s/musica", a->dir_datos);
    snprintf(ruta, sizeof(ruta), "%s/lista.txt", M.dir);
    f = fopen(ruta, "r");
    if (f == NULL) return;
    while (M.n < MAX_PIEZAS && fgets(l, sizeof(l), f) != NULL) {
        int k = (int)strlen(l);
        while (k > 0 && (l[k - 1] == '\n' || l[k - 1] == '\r' || l[k - 1] == ' ')) l[--k] = 0;
        if (k == 0 || l[0] == '#' || k >= (int)sizeof(M.nombres[0])) continue;
        snprintf(M.nombres[M.n++], sizeof(M.nombres[0]), "%s", l);
    }
    fclose(f);
    if (M.n == 0) return;
    M.semilla = SDL_GetTicks() * 2654435761u + 669u;
    barajar();
#if CON_MIDI
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) {
        SDL_AudioSpec quer, tem;
        SDL_zero(quer);
        quer.freq = MIDI_TAXA;
        quer.format = AUDIO_S16SYS;
        quer.channels = 2;
        quer.samples = 2048;
        quer.callback = llamada;
        M.dev = SDL_OpenAudioDevice(NULL, 0, &quer, &tem, 0);
        if (M.dev && (tem.freq != MIDI_TAXA || tem.format != AUDIO_S16SYS || tem.channels != 2)) {
            SDL_CloseAudioDevice(M.dev);
            M.dev = 0;
        }
    }
    if (M.dev == 0) {
        fprintf(stderr, "micropolis: sin tarjeta de sonido: no hay música\n");
        return;
    }
    M.acabada = 1;
    M.pausa_hasta = SDL_GetTicks() + 1500;        /* un respiro al empezar */
    SDL_PauseAudioDevice(M.dev, 0);
#endif
}

void musica_tic(App *a)
{
#if CON_MIDI
    if (M.dev == 0) return;
    M.volumen = a->mus_vol;
    if (!a->mus_on) {
        if (M.midi != NULL) poner(NULL, NULL);
        return;
    }
    if (M.acabada) {
        Uint32 ahora = SDL_GetTicks();
        if (M.pausa_hasta == 0) M.pausa_hasta = ahora + PAUSA_MS;
        if ((int32_t)(ahora - M.pausa_hasta) >= 0) {
            M.pausa_hasta = 0;
            siguiente();
        }
    }
#else
    (void)a;
#endif
}

/* Se enciende desde los Ajustes en una sesión que empezó con la música apagada. */
void musica_encender(App *a)
{
#if CON_MIDI
    if (M.dev == 0 && !a->sin_musica) musica_iniciar(a);
#else
    (void)a;
#endif
}

void musica_cerrar(void)
{
#if CON_MIDI
    if (M.dev) {
        SDL_CloseAudioDevice(M.dev);
        M.dev = 0;
    }
    if (M.midi) midi_fechar(M.midi);
    free(M.datos);
    M.midi = NULL;
    M.datos = NULL;
#endif
}

int musica_piezas(void)
{
    return M.n;
}
