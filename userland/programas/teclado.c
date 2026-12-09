// SPDX-License-Identifier: GPL-2.0-or-later
/* teclado - muestra o cambia la distribución del teclado (D645: 10 distribuciones), el atajo
 * para alternar entre dos y la repetición de teclas. */
#include "sagui.h"
#include "teclados.h"

static int uso(void)
{
    imprimir_em(ERROS, "uso: teclado [distribución | --lista | --atajo A B | --atajo no | --repeticion RETARDO VELOCIDAD]\n"
                       "  distribución: es abnt2 la pt us us-intl uk fr de it (ca = es); `teclado --lista` las describe\n"
                       "  --atajo A B     Alt+Mayús alterna entre A y B; --atajo no lo quita\n"
                       "  --repeticion    retardo 0-3 (250/500/750/1000 ms) y velocidad 0-31 (0 = la más rápida)\n");
    return 1;
}

int principal(int argc, char **argv)
{
    int act = teclado_layout(-1);
    if (argc == 1) {
        imprimir("Distribución del teclado: %s (%s)\n", teclado_codigo(act), TECLADOS[act < TECLADO_N ? act : 0].nome);
        return 0;
    }
    if (compara_texto(argv[1], "--lista") == 0) {
        for (int i = 0; i < TECLADO_N; i++)
            imprimir("%s %-8s %s\n", TECLADOS[i].id == act ? "*" : " ", TECLADOS[i].codigo, TECLADOS[i].nome);
        return 0;
    }
    if (compara_texto(argv[1], "--atajo") == 0) {
        int a = -1, b = -1;
        if (argc == 3 && compara_texto(argv[2], "no") == 0) { /* sin atajo */ }
        else if (argc == 4 && (a = teclado_por_nome(argv[2])) >= 0 && (b = teclado_por_nome(argv[3])) >= 0 && a != b) { }
        else return uso();
        int r = teclado_atajo(a, b);
        if (r < 0) { imprimir_em(ERROS, "teclado: %s\n", nome_erro(r)); return 1; }
        if (a < 0) imprimir("Atajo de cambio: desactivado\n");
        else imprimir("Atajo de cambio: Alt+Mayús alterna %s y %s\n", teclado_codigo(a), teclado_codigo(b));
        return 0;
    }
    if (compara_texto(argv[1], "--repeticion") == 0) {
        if (argc == 2) {
            int v = teclado_repeticion(-1, -1);
            imprimir("Repetición: retardo %d, velocidad %d\n", v >> 8, v & 31);
            return 0;
        }
        if (argc != 4) return uso();
        int r = teclado_repeticion(texto_para_int(argv[2]), texto_para_int(argv[3]));
        if (r < 0) { imprimir_em(ERROS, "teclado: %s\n", nome_erro(r)); return 1; }
        return 0;
    }
    int novo = argc == 2 ? teclado_por_nome(argv[1]) : -1;
    if (novo < 0) return uso();
    int r = teclado_layout(novo);
    if (r < 0) { imprimir_em(ERROS, "teclado: %s\n", nome_erro(r)); return 1; }
    imprimir("Distribución del teclado: %s (%s)\n", teclado_codigo(r), TECLADOS[r].nome);
    return 0;
}
