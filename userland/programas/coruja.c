// SPDX-License-Identifier: GPL-3.0-only
/* coruja - calculadora avanzada de resolución de problemas (D626).
 *   coruja                 consola interactiva (como Scilab, pero más sencilla)
 *   coruja archivo.sce     ejecuta un script
 *   coruja -e "orden"      ejecuta esa orden (se puede repetir)
 *   coruja -g              ventana gráfica (historial, modo Resolver guiado y gráficos con zoom)
 * El motor (userland/coruja/motor.c) solo usa la libc: se prueba también en el PC. Los números son double (x87). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sagui.h"
#include "imagem.h"
#include "motor.h"
#include "coruja_trazado.h"

static const char *AYUDA =
    "uso: coruja [-q] [-e ORDEN]... [archivo.sce]\n"
    "     coruja -g                ventana gráfica\n"
    "  Sin argumentos abre la consola: escribe expresiones (2+3*4, A=[1 2;3 4], roots([1 -3 2])) y help para ver la ayuda.\n"
    "  -e ORDEN   ejecuta la orden y sigue (con -e y sin archivo, termina)       -q   sin saludo\n"
    "  Sintaxis cercana a Scilab: matrices [1 2; 3 4], rangos 1:0.5:3, A', .* ./ .^, A\\b, if/for/while, function...endfunction.\n"
    "  Resuelve ecuaciones (fsolve, roots), sistemas (A\\b), integrales (intg), derivadas, EDO (ode) y dibuja (plot, fplot, xs2png).\n"
    "  Más información: help, help nombre, /usr/share/ayuda/coruja o la Ayuda del escritorio.\n";

static void emitir(void *ctx, const char *t) { (void)ctx; fputs(t, stdout); }

/* xs2png desde la consola: dibuja con la vista que abarca todos los datos */
static int exportar_png(void *ctx, const figura_t *f, const char *ruta)
{
    (void)ctx;
    enum { W = 800, H = 520 };
    imagem_t img;
    if (!imagem_criar(&img, W, H, 0xFFFFFF)) return -1;
    vista_t v;
    int ok = trz_vista_auto(f, &v);
    if (ok) trz_dibujar(NULL, f, &v, img.px, W, H, NULL, NULL, NULL, NULL);
    int r = ok ? imagem_gravar_png(ruta, &img) : -1;
    imagem_liberar(&img);
    return r == 0 ? 0 : -1;
}

#include "coruja_gui.h"

static int ejecutar(motor_t *m, const char *txt, const char *quien)
{
    int r = motor_ejecutar(m, txt);
    fflush(stdout);
    if (r < 0) { fprintf(stderr, "%s%serror: %s\n", quien ? quien : "", quien ? ": " : "", motor_error(m)); fflush(stderr); }
    return r;
}

static void consola(motor_t *m, int saludo)
{
    if (saludo) printf("Coruja (calculadora avanzada). Escribe help para la ayuda y quit para salir.\n");
    char linea[1024];
    char *acum = NULL;
    size_t tam = 0;
    for (;;) {
        fputs(acum ? "..  " : "--> ", stdout);
        fflush(stdout);
        if (!fgets(linea, sizeof linea, stdin)) break;
        size_t l = strlen(linea);
        char *nuevo = realloc(acum, tam + l + 1);
        if (!nuevo) break;
        acum = nuevo;
        memcpy(acum + tam, linea, l + 1);
        tam += l;
        if (motor_incompleto(acum)) continue;
        int r = ejecutar(m, acum, NULL);
        free(acum);
        acum = NULL; tam = 0;
        if (r == 1) break;
    }
    free(acum);
    printf("\n");
}

int principal(int argc, char **argv)
{
    int saludo = 1, gui = 0, ne = 0;
    const char *exprs[16], *archivo = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--ayuda") || !strcmp(argv[i], "--help")) { fputs(AYUDA, stdout); return 0; }
        else if (!strcmp(argv[i], "-q")) saludo = 0;
        else if (!strcmp(argv[i], "-g")) gui = 1;
        else if (!strcmp(argv[i], "-e") && i + 1 < argc) { if (ne < 16) exprs[ne++] = argv[++i]; }
        else if (argv[i][0] == '-' && argv[i][1]) { fprintf(stderr, "coruja: opción desconocida «%s»\n", argv[i]); fputs(AYUDA, stderr); return 2; }
        else archivo = argv[i];
    }
    motor_t *m = motor_nuevo();
    if (!m) { fprintf(stderr, "coruja: memoria insuficiente\n"); return 1; }
    motor_salida(m, emitir, NULL);
    motor_gancho_exportar(m, exportar_png, NULL);
    int codigo = 0;
    if (gui) { codigo = coruja_ventana(m); motor_liberar(m); return codigo; }
    for (int i = 0; i < ne; i++) { int r = ejecutar(m, exprs[i], NULL); if (r < 0) codigo = 1; if (r == 1) { motor_liberar(m); return codigo; } }
    if (archivo) {
        int r = motor_ejecutar_archivo(m, archivo);
        fflush(stdout);
        if (r < 0) { fprintf(stderr, "coruja: %s: error: %s\n", archivo, motor_error(m)); codigo = 1; }
    } else if (ne == 0) consola(m, saludo);
    motor_liberar(m);
    return codigo;
}
