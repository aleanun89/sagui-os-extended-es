/* vista_pc.c - compone una vista del mapa en el PC, sin SDL (D660): para la prueba h660 y para ver el arte sin QEMU.
 *
 * Uso: vista_pc ATLAS.rgba SPRITES.rgba CIUDAD.cty|semilla:N PASOS ZOOM CX CY ANCHO ALTO SALIDA.rgba [monstruo|tornado]
 *   *.rgba: píxeles ARGB de 32 bits en el orden de la máquina (los prepara tools/micropolis_rgba.py).
 *   Escribe SALIDA (ANCHO x ALTO ARGB) y en la salida estándar una suma de comprobación y el tiempo de composición.
 */
#include "mp_sim.h"
#include "mp_sprite.h"
#include "mp_fileio.h"
#include "mp_generate.h"
#include "mp_anim.h"
#include "mp_disaster.h"
#include "../src/ui/arte.h"
#include "../src/ui/vista.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static uint32_t *leer(const char *ruta, size_t n)
{
    FILE *f = fopen(ruta, "rb");
    uint32_t *p = malloc(n * 4);
    if (f == NULL || p == NULL || fread(p, 4, n, f) != n) {
        fprintf(stderr, "no se pudo leer %s\n", ruta);
        exit(1);
    }
    fclose(f);
    return p;
}

int main(int argc, char **argv)
{
    MpSim *sim;
    static Vista v;
    uint32_t *atlas, *spr, h = 2166136261u;
    int pasos, z, w, hh, i;
    float cx, cy;
    FILE *f;
    clock_t t0;

    if (argc < 11) {
        fprintf(stderr, "uso: vista_pc ATLAS SPRITES CIUDAD PASOS ZOOM CX CY ANCHO ALTO SALIDA [monstruo|tornado]\n");
        return 2;
    }
    atlas = leer(argv[1], 512 * 512);
    spr = leer(argv[2], 768 * 384);
    pasos = atoi(argv[4]); z = atoi(argv[5]); cx = (float)atof(argv[6]); cy = (float)atof(argv[7]);
    w = atoi(argv[8]); hh = atoi(argv[9]);
    sim = mp_sim_new();
    if (strncmp(argv[3], "semilla:", 8) == 0) {
        int s = atoi(argv[3] + 8);
        mp_sim_seed(sim, s);
        mp_generate_map(sim, s);
    } else if (!mp_load_file(sim, argv[3])) {
        fprintf(stderr, "no se pudo cargar %s\n", argv[3]);
        return 1;
    }
    mp_sim_set_speed(sim, 3);
    if (argc > 11 && strcmp(argv[11], "monstruo") == 0) mp_make_monster(sim);
    if (argc > 11 && strcmp(argv[11], "tornado") == 0) mp_make_tornado(sim);
    for (i = 0; i < pasos; i++) {
        mp_sim_frame(sim);
        mp_sprites_move(sim);
        if (sim->do_animation) mp_animate_tiles(sim);
    }
    {
        const MpSprite *sp = mp_sprites_first(sim);
        if (sp != NULL) printf("primer sprite: tipo %d en la casilla (%d, %d)\n", sp->type, (sp->x + sp->x_hot) / 16, (sp->y + sp->y_hot) / 16);
    }
    if (arte_iniciar(atlas, spr) != 0 || vista_crear(&v, w, hh) != 0) return 1;
    t0 = clock();
    {
        int s = arte_lado[z];
        vista_pintar(&v, sim, z, (int)(cx * s) - w / 2, (int)(cy * s) - hh / 2);
    }
    printf("compuesta en %.1f ms (con la cache vacia), %d casillas\n", (clock() - t0) * 1000.0 / CLOCKS_PER_SEC, v.pintadas);
    t0 = clock();
    for (i = 0; i < 10; i++) {
        int s = arte_lado[z];
        vista_invalidar(&v);
        vista_pintar(&v, sim, z, (int)(cx * s) - w / 2 + i, (int)(cy * s) - hh / 2);
    }
    printf("recompuesta en %.2f ms por fotograma (cache llena)\n", (clock() - t0) * 100.0 / CLOCKS_PER_SEC);
    {
        int s = arte_lado[z];
        vista_pintar(&v, sim, z, (int)(cx * s) - w / 2, (int)(cy * s) - hh / 2);
        mp_sim_frame(sim);
        mp_sprites_move(sim);
        if (sim->do_animation) mp_animate_tiles(sim);
        vista_pintar(&v, sim, z, (int)(cx * s) - w / 2, (int)(cy * s) - hh / 2);
        printf("fotograma incremental: %d casillas repintadas\n", v.pintadas);
    }
    for (i = 0; i < w * hh; i++) h = (h ^ v.px[i]) * 16777619u;
    printf("suma %08x\n", h);
    {
        /* el repintado incremental (solo lo que cambia) tiene que dar lo mismo que pintarlo todo de nuevo */
        int s = arte_lado[z];
        uint32_t h2 = 2166136261u;
        vista_invalidar(&v);
        vista_pintar(&v, sim, z, (int)(cx * s) - w / 2, (int)(cy * s) - hh / 2);
        for (i = 0; i < w * hh; i++) h2 = (h2 ^ v.px[i]) * 16777619u;
        printf("incremental igual al completo: %s\n", h2 == h ? "si" : "no");
    }
    f = fopen(argv[10], "wb");
    if (f == NULL) return 1;
    fwrite(v.px, 4, (size_t)w * hh, f);
    fclose(f);
    arte_fin();
    return 0;
}
