// SPDX-License-Identifier: GPL-3.0-only
/* coruja_unidad.c - arnés de pruebas del motor de Coruja en el PC (h624, D626).
 *   coruja_unidad -s            lee un script de la entrada estándar y escribe lo que mostraría Coruja
 *   coruja_unidad -v            cada línea es una expresión: escribe «OK v1 v2 ...» (todos los elementos, 17 cifras;
 *                               los complejos como re+imi) o «ERR mensaje»
 * Se compila con: gcc -O2 -Iuserland/coruja tests/coruja_unidad.c userland/coruja/motor.c userland/coruja/numerico.c -lm */
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include "motor.h"

static void emitir(void *c, const char *t) { (void)c; fputs(t, stdout); }

int main(int argc, char **argv)
{
    motor_t *m = motor_nuevo();
    motor_salida(m, emitir, NULL);
    motor_limite_pasos(m, 20000000);
    int modo = argc > 1 && !strcmp(argv[1], "-v");
    if (!modo) {
        static char buf[1 << 20];
        size_t n = fread(buf, 1, sizeof buf - 1, stdin);
        buf[n] = 0;
        int r = motor_ejecutar(m, buf);
        if (r < 0) printf("ERROR: %s\n", motor_error(m));
        motor_liberar(m);
        return 0;
    }
    char linea[4096];
    while (fgets(linea, sizeof linea, stdin)) {
        size_t l = strlen(linea);
        while (l && (linea[l - 1] == '\n' || linea[l - 1] == '\r')) linea[--l] = 0;
        if (!l) continue;
        char cmd[4200];
        /* varias órdenes separadas por ;: solo la última es el resultado */
        int prof = 0, ult = -1, com = 0;
        for (int i = 0; linea[i]; i++) {
            char ch = linea[i];
            if (com) { if (ch == com) com = 0; continue; }
            if (ch == '\'' && i > 0 && (isalnum((unsigned char)linea[i - 1]) || linea[i - 1] == ')' || linea[i - 1] == ']' || linea[i - 1] == '\'')) continue;
            if (ch == '"' || ch == '\'') com = ch;
            else if (ch == '(' || ch == '[') prof++;
            else if (ch == ')' || ch == ']') prof--;
            else if (ch == ';' && prof == 0) ult = i;
        }
        if (ult >= 0 && linea[ult + 1]) snprintf(cmd, sizeof cmd, "%.*s; __r = %s;", ult, linea, linea + ult + 1);
        else snprintf(cmd, sizeof cmd, "__r = %s;", linea);
        if (motor_ejecutar(m, cmd) < 0) { printf("ERR %s\n", motor_error(m)); continue; }
        int f, c;
        const double *re, *im;
        if (motor_valor_matriz(m, "__r", &f, &c, &re, &im) < 0) { printf("TXT\n"); continue; }
        printf("OK %d %d", f, c);
        for (int k = 0; k < f * c; k++) {
            if (im && im[k] != 0) printf(" %.17g%+.17gi", re[k], im[k]); else printf(" %.17g", re[k]);
        }
        printf("\n");
    }
    motor_liberar(m);
    return 0;
}
