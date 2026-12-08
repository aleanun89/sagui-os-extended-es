// SPDX-License-Identifier: GPL-3.0-only
/* tvtam.c - prueba de termios, TIOCGWINSZ y SIGWINCH de la terminal virtual (D627, h625), con la libc común.
 *
 *   tvtam tam            imprime «TAM lineas columnas» (ioctl TIOCGWINSZ)
 *   tvtam winch SEG      imprime TAM y espera SEG segundos: cada SIGWINCH imprime «WINCH lineas columnas»
 *   tvtam bruto          pasa a modo bruto (tcsetattr sin ICANON/ECHO), lee UN byte sin Intro y lo muestra
 *                        («BRUTO byte=NN»), prueba select() con plazo («SELECT sin entrada») y restaura
 *   tvtam atributos      tcgetattr en la terminal (debe dar ICANON y ECHO) y, con la entrada redirigida, ENOTTY
 */
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>

static volatile int cambio;
static void tratador(int s) { (void)s; cambio = 1; }

static int tam(const char *etq)
{
    struct winsize w;
    if (ioctl(1, TIOCGWINSZ, &w) != 0) { printf("%s ERROR errno=%d\n", etq, errno); return -1; }
    printf("%s %d %d\n", etq, w.ws_row, w.ws_col);
    fflush(stdout);
    return 0;
}

int principal(int argc, char **argv)
{
    const char *modo = argc > 1 ? argv[1] : "tam";
    if (!strcmp(modo, "tam")) return tam("TAM") ? 1 : 0;
    if (!strcmp(modo, "winch")) {
        int seg = argc > 2 ? atoi(argv[2]) : 10;
        signal(SIGWINCH, tratador);
        tam("TAM");
        for (int i = 0; i < seg * 10; i++) {
            usleep(100000);
            if (cambio) { cambio = 0; tam("WINCH"); }
        }
        return 0;
    }
    if (!strcmp(modo, "bruto")) {
        struct termios t, orig;
        if (tcgetattr(0, &orig) != 0) { printf("BRUTO tcgetattr errno=%d\n", errno); return 1; }
        t = orig;
        t.c_lflag &= ~(tcflag_t)(ICANON | ECHO | ISIG);
        t.c_cc[VMIN] = 1;
        t.c_cc[VTIME] = 0;
        if (tcsetattr(0, TCSANOW, &t) != 0) { printf("BRUTO tcsetattr errno=%d\n", errno); return 1; }
        printf("LISTO\n");
        fflush(stdout);
        unsigned char c = 0;
        int r = read(0, &c, 1);
        printf("BRUTO read=%d byte=%d\n", r, c);
        fd_set f;
        struct timeval tv = { 0, 300000 };
        FD_ZERO(&f);
        FD_SET(0, &f);
        r = select(1, &f, NULL, NULL, &tv);
        printf(r == 0 ? "SELECT sin entrada\n" : "SELECT con entrada (%d)\n", r);
        struct termios t2;
        tcsetattr(0, TCSANOW, &orig);
        tcgetattr(0, &t2);
        printf("RESTAURADO icanon=%d echo=%d\n", (t2.c_lflag & ICANON) != 0, (t2.c_lflag & ECHO) != 0);
        return 0;
    }
    if (!strcmp(modo, "atributos")) {
        struct termios t;
        int r = tcgetattr(0, &t);
        if (r == 0) printf("ATRIBUTOS ok icanon=%d echo=%d\n", (t.c_lflag & ICANON) != 0, (t.c_lflag & ECHO) != 0);
        else printf("ATRIBUTOS errno=%d (ENOTTY=%d)\n", errno, ENOTTY);
        return 0;
    }
    fprintf(stderr, "uso: tvtam tam | winch SEG | bruto | atributos\n");
    return 2;
}
