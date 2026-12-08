/* termios.c - modo de la terminal e ioctl de la libc común (D477, D627).
 *
 * La terminal virtual del kernel (kernel/fs/tv.c) tiene dos modos: línea (el kernel edita y hace eco) y bruto
 * (cada tecla llega tal cual). tcsetattr los elige con ICANON; el resto de los indicadores se guarda y se devuelve
 * (un programa de pantalla completa los lee con tcgetattr para restaurarlos al salir). El estado es de cada proceso
 * y arranca en «línea con eco»: es como deja la terminal el shell al ejecutar un programa.
 *
 * El tamaño (TIOCGWINSZ) lo fija quien dibuja (el Terminal, el sshd) con SIS_TV_TAMANHO; si no se conoce, se
 * toma LINES y COLUMNS del entorno. Cuando cambia, el kernel manda SIGWINCH al primer plano. */
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>
#include "sagui.h"

static struct termios t_atual;
static int t_iniciado;

static void t_iniciar(void)
{
    if (t_iniciado) return;
    t_iniciado = 1;
    memset(&t_atual, 0, sizeof t_atual);
    t_atual.c_iflag = ICRNL | IXON;
    t_atual.c_oflag = OPOST | ONLCR;
    t_atual.c_cflag = CS8 | CREAD | B38400;
    t_atual.c_lflag = ISIG | ICANON | ECHO | ECHOE | ECHOK | IEXTEN;
    t_atual.c_cc[VINTR] = 3;
    t_atual.c_cc[VQUIT] = 28;
    t_atual.c_cc[VERASE] = 0x7F;
    t_atual.c_cc[VKILL] = 21;
    t_atual.c_cc[VEOF] = 4;
    t_atual.c_cc[VMIN] = 1;
    t_atual.c_cc[VTIME] = 0;
    t_atual.c_cc[VSUSP] = 26;
}

int tcgetattr(int fd, struct termios *t)
{
    if (!t) { errno = EFAULT; return -1; }
    if (!isatty(fd)) { errno = ENOTTY; return -1; }
    t_iniciar();
    *t = t_atual;
    return 0;
}

int tcsetattr(int fd, int cuando, const struct termios *t)
{
    (void)cuando;
    if (!t) { errno = EFAULT; return -1; }
    if (!isatty(fd)) { errno = ENOTTY; return -1; }
    t_iniciar();
    int bruto_antes = !(t_atual.c_lflag & ICANON);
    t_atual = *t;
    int bruto = !(t_atual.c_lflag & ICANON);
    /* modo_terminal actúa sobre la entrada 0; sobre otro descriptor (/dev/tty) solo se anota */
    if (fd == 0 && bruto != bruto_antes) modo_terminal(bruto ? TERM_BRUTO : TERM_LINHA);
    return 0;
}

int tcflush(int fd, int cola)
{
    if (!isatty(fd)) { errno = ENOTTY; return -1; }
    if (cola == TCIFLUSH || cola == TCIOFLUSH) {
        char lixo[64];
        for (int i = 0; i < 64; i++) {   /* tira lo que ya esté escrito, sin esperar teclas nuevas */
            int d = disponivel(fd);
            if (d <= 0) break;
            if (read(fd, lixo, (size_t)d < sizeof lixo ? (size_t)d : sizeof lixo) <= 0) break;
        }
    }
    return 0;
}

int tcdrain(int fd) { if (!isatty(fd)) { errno = ENOTTY; return -1; } return 0; }
int tcflow(int fd, int accion) { (void)accion; if (!isatty(fd)) { errno = ENOTTY; return -1; } return 0; }

speed_t cfgetospeed(const struct termios *t) { return t->c_cflag & CBAUD; }
speed_t cfgetispeed(const struct termios *t) { return t->c_cflag & CBAUD; }
int cfsetospeed(struct termios *t, speed_t v) { t->c_cflag = (t->c_cflag & ~CBAUD) | (v & CBAUD); return 0; }
int cfsetispeed(struct termios *t, speed_t v) { return cfsetospeed(t, v); }

void cfmakeraw(struct termios *t)
{
    t->c_iflag &= ~(tcflag_t)(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL | IXON);
    t->c_oflag &= ~(tcflag_t)OPOST;
    t->c_lflag &= ~(tcflag_t)(ECHO | ECHONL | ICANON | ISIG | IEXTEN);
    t->c_cflag &= ~(tcflag_t)(CSIZE | PARENB);
    t->c_cflag |= CS8;
    t->c_cc[VMIN] = 1;
    t->c_cc[VTIME] = 0;
}

/* Un número del entorno (LINES, COLUMNS), 0 si no hay o no vale. */
static int entorno_num(const char *nombre)
{
    const char *v = getenv(nombre);
    int n = v ? atoi(v) : 0;
    return n > 0 && n < 1000 ? n : 0;
}

int ioctl(int fd, unsigned long pedido, ...)
{
    va_list ap;
    va_start(ap, pedido);
    void *arg = va_arg(ap, void *);
    va_end(ap);
    switch (pedido) {
    case FIONBIO: {   /* activa o quita O_NONBLOCK (lo usan OpenTTD y otros ports con sockets) */
        const int *v = arg;
        if (!v) { errno = EFAULT; return -1; }
        int fl = fcntl(fd, F_GETFL, 0);
        if (fl < 0) return -1;
        return fcntl(fd, F_SETFL, *v ? (fl | O_NONBLOCK) : (fl & ~O_NONBLOCK));
    }
    case TIOCGWINSZ: {
        struct winsize *w = arg;
        if (!w) { errno = EFAULT; return -1; }
        if (!isatty(fd)) { errno = ENOTTY; return -1; }
        int lin = 0, col = 0;
        int r = tv_tamanho(TV_TAM_LER, fd, 0, 0);
        if (r > 0) { lin = (r >> 16) & 0xFFFF; col = r & 0xFFFF; }
        if (!lin || !col) { lin = entorno_num("LINES"); col = entorno_num("COLUMNS"); }
        if (!lin || !col) { errno = ENOTTY; return -1; }   /* tamaño desconocido: que el programa use el suyo */
        w->ws_row = (unsigned short)lin;
        w->ws_col = (unsigned short)col;
        w->ws_xpixel = w->ws_ypixel = 0;
        return 0;
    }
    case TIOCSWINSZ: {
        const struct winsize *w = arg;
        if (!w) { errno = EFAULT; return -1; }
        if (tv_tamanho(TV_TAM_FIJAR, fd, w->ws_row, w->ws_col) < 0) { errno = ENOTTY; return -1; }
        return 0;
    }
    }
    errno = ENOTTY;
    return -1;
}
