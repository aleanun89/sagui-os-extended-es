// SPDX-License-Identifier: GPL-2.0-or-later
/* latencia [segundos] - mide cuánto tarda en volver el sistema (D281). Duerme 10 ms una y
 * otra vez; cada vuelta mide el tiempo real y anota el mayor retraso sobre esos 10 ms. Si el disco
 * congela el sistema (PIO con las interrupciones apagadas), el mayor retraso crece a cientos de
 * milisegundos. Escribe "latencia: N vueltas, maximo M ms, medio P ms" por el registro y la consola.
 *
 * latencia SEGUNDOS RUTA (D614): además, cada segundo deja en el registro una línea
 * "latido RUTA: maximo M ms" con el mayor retraso de ese segundo. Si RUTA no es "-", cada vuelta
 * mira también los datos de RUTA (info_arquivo), como cualquier programa de la interfaz que toca
 * un fichero: si otro proceso acapara el sistema de ficheros (una copia grande), la consulta espera
 * y el retraso sale aquí. Una vuelta que tarda varios segundos sale en el segundo en que acaba.
 * Con RUTA "+FICHERO", cada vuelta lee 4 KB de FICHERO saltando 1 MB y 4 KB cada vez (sin lectura
 * anticipada que valga y casi nunca de la caché): como un programa que carga algo del mismo disco. */
#include "sagui.h"

int principal(int argc, char **argv)
{
    unsigned seg = argc > 1 ? (unsigned)texto_para_int(argv[1]) : 5;
    const char *ruta = argc > 2 ? argv[2] : NULL;
    bool mirar = ruta && !(ruta[0] == '-' && ruta[1] == 0);
    static char bloco[4096];
    int fd = -1, tam = 0, desl = 0;
    if (ruta && ruta[0] == '+') {
        info_arquivo_t inf;
        fd = abrir(ruta + 1, ABRIR_LER);
        tam = fd >= 0 && info_arquivo(ruta + 1, &inf) >= 0 ? (int)inf.tamanho : 0;
        if (fd < 0 || tam < (1 << 21)) { imprimir_em(ERROS, "latencia: %s: no se puede leer (o < 2 MB)\n", ruta + 1); return 1; }
        mirar = false;
    }
    unsigned ini = tempo_ms(), max = 0, vueltas = 0, soma = 0;
    unsigned tramo = ini, max_tramo = 0;
    while (tempo_ms() - ini < seg * 1000) {
        unsigned t0 = tempo_ms();
        dormir(10);
        if (mirar) {
            info_arquivo_t inf;
            info_arquivo(ruta, &inf);
        }
        if (fd >= 0) {
            desl += (1 << 20) + 4096;
            if (desl > tam - 4096) desl = (desl + 4096) % (1 << 20);
            posicionar(fd, desl, POS_INICIO);
            ler(fd, bloco, sizeof bloco);
        }
        unsigned dt = tempo_ms() - t0;
        if (dt > max) max = dt;
        if (dt > max_tramo) max_tramo = dt;
        soma += dt;
        vueltas++;
        if (ruta && tempo_ms() - tramo >= 1000) {
            registrar("latido %s: maximo %u ms\n", ruta, max_tramo);
            tramo = tempo_ms();
            max_tramo = 0;
        }
    }
    imprimir("latencia: %u vueltas, maximo %u ms, medio %u ms\n", vueltas, max, vueltas ? soma / vueltas : 0);
    registrar("latencia: %u vueltas, maximo %u ms, medio %u ms\n", vueltas, max, vueltas ? soma / vueltas : 0);
    return 0;
}
