// SPDX-License-Identifier: GPL-3.0-only
/* lanzador_raylib.c - /apps/bin/raylib: la lista de los ejemplos oficiales de raylib (D639).
 * Una ventana con un botón por ejemplo; al pulsarlo se lanza /apps/bin/rl_<nombre> (los programas cargan sus recursos de
 * /apps/raylib). Se queda abierta para lanzar otro; Esc o cerrar la ventana salen. Con --lista escribe los nombres y sale
 * (para las pruebas). */
#include "sagui.h"
#include "gui.h"
#include <string.h>

typedef struct { const char *prog, *titulo; } ejemplo_t;

static const ejemplo_t ejemplos[] = {
    { "core_basic_window", "Ventana básica" },
    { "shapes_basic_shapes", "Figuras 2D" },
    { "shapes_colors_palette", "Paleta de colores" },
    { "shapes_bouncing_ball", "Pelota que rebota" },
    { "core_2d_camera", "Cámara 2D" },
    { "core_input_keys", "Teclado" },
    { "core_input_mouse", "Ratón" },
    { "core_window_letterbox", "Ventana redimensionable" },
    { "textures_logo_raylib", "Textura: logo" },
    { "textures_image_generation", "Imágenes generadas" },
    { "text_raylib_fonts", "Fuentes de mapa de bits" },
    { "text_format_text", "Texto con formato" },
    { "core_3d_camera_first_person", "Cámara 3D en primera persona" },
    { "models_geometric_shapes", "Formas 3D" },
    { "models_mesh_generation", "Mallas generadas" },
    { "models_rlgl_solar_system", "Sistema solar (rlgl)" },
    { "shaders_basic_lighting", "Sombreador: iluminación" },
    { "shaders_eratosthenes", "Sombreador: Eratóstenes" },
    { "shaders_mesh_instancing", "Instanciado de mallas" },
    { "audio_raw_stream", "Sonido: flujo en bruto" },
    { "audio_sound_loading", "Sonido: efectos (WAV y OGG)" },
    { "audio_music_stream", "Música (MP3)" },
    { "controls_test_suite", "raygui: controles" },
};
#define N ((int)(sizeof ejemplos / sizeof ejemplos[0]))
enum { COLS = 2, BL = 250, BA = 26, MX = 14, TOP = 54 };

static void lanzar(const char *prog)
{
    char ruta[96] = "/apps/bin/rl_";
    strcat(ruta, prog);
    char *argv[] = { ruta, NULL };
    executar(ruta, argv);
}

int principal(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "--lista")) {
        for (int i = 0; i < N; i++) { escrever(SAIDA, ejemplos[i].prog, (unsigned)strlen(ejemplos[i].prog)); escrever(SAIDA, "\n", 1); }
        return 0;
    }
    int filas = (N + COLS - 1) / COLS;
    int larg = MX * 2 + COLS * BL + (COLS - 1) * 10, alt = TOP + filas * (BA + 6) + 16;
    jan_t *j = jan_abrir("raylib: ejemplos", larg, alt);
    if (!j)
        return 1;
    botao_t b[N];
    for (int i = 0; i < N; i++) {
        b[i].x = MX + (i / filas) * (BL + 10);
        b[i].y = TOP + (i % filas) * (BA + 6);
        b[i].l = BL; b[i].a = BA; b[i].texto = ejemplos[i].titulo; b[i].apertado = false;
    }
    g_retangulo(j, 0, 0, larg, alt, COR_FUNDO);
    rotulo(j, MX, 10, "raylib 5.5 (licencia zlib): ejemplos oficiales sobre SaguiGL", COR_TEXTO);
    rotulo(j, MX, 30, "Pulse uno para abrirlo; Esc cierra cada ejemplo.", COR_TEXTO_FRACO);
    for (int i = 0; i < N; i++) botao_desenhar(j, &b[i]);
    jan_mostrar(j);
    for (;;) {
        evento_t e;
        int hijo, cod;
        while ((hijo = recolher(&cod)) > 0) { }
        if (esperar_evento(j->id, &e, 200) != 1)
            continue;
        if (e.tipo == EV_FECHAR || (e.tipo == EV_TECLA && e.tecla == TECLA_ESC))
            break;
        for (int i = 0; i < N; i++)
            if (botao_tratar(j, &b[i], &e)) lanzar(ejemplos[i].prog);
        jan_mostrar(j);
    }
    jan_fechar(j);
    return 0;
}
