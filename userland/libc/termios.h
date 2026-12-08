/* termios.h - modo del terminal (D477, D627). La terminal de SaguiOS tiene dos modos (TERM_LINHA: el kernel edita
 * la línea y hace eco; TERM_BRUTO: cada tecla llega tal cual). tcsetattr los elige según ICANON: con ICANON,
 * modo línea; sin él, modo bruto (sin eco, sin edición, ISIG y Ctrl+C como byte 3 hasta que se decida otra cosa).
 * ECHO, ISIG, VMIN y VTIME se guardan y se devuelven en tcgetattr, pero no cambian nada más. En un descriptor que
 * no es una terminal, tcgetattr falla con ENOTTY. Lo implementa libc/termios.c. */
#ifndef SAGUI_TERMIOS_H
#define SAGUI_TERMIOS_H
#include <sys/types.h>
typedef unsigned int tcflag_t;
typedef unsigned char cc_t;
typedef unsigned int speed_t;
#define NCCS 32
#define CBAUD   0010017
#define B0      0000000
#define B9600   0000015
#define B38400  0000017
#define B115200 0010002
struct termios {
    tcflag_t c_iflag, c_oflag, c_cflag, c_lflag;
    cc_t c_cc[NCCS];
};
/* valores de Linux */
#define IGNBRK 0000001
#define BRKINT 0000002
#define IGNPAR 0000004
#define PARMRK 0000010
#define INPCK  0000020
#define ISTRIP 0000040
#define INLCR  0000100
#define IGNCR  0000200
#define ICRNL  0000400
#define IXON   0002000
#define IXANY  0004000
#define IXOFF  0010000
#define OPOST  0000001
#define OCRNL  0000010
#define ONLCR  0000004
#define CSIZE  0000060
#define CS8    0000060
#define PARENB 0000400
#define CREAD  0000200
#define ISIG   0000001
#define ECHOE  0000020
#define ECHOK  0000040
#define TOSTOP 0000400
#define ECHOCTL 0001000
#define ECHOKE 0004000
#define ICANON 0000002
#define ECHO   0000010
#define ECHONL 0000100
#define IEXTEN 0100000
#define NOFLSH 0000200
#define VINTR  0
#define VSUSP  10
#define VSTART 8
#define VSTOP  9
#define VLNEXT 15
#define VWERASE 14
#define VQUIT  1
#define VERASE 2
#define VKILL  3
#define VEOF   4
#define VTIME  5
#define VMIN   6
#define TCSANOW   0
#define TCSADRAIN 1
#define TCSAFLUSH 2
#define TCIFLUSH 0
#define TCOFLUSH 1
#define TCIOFLUSH 2
int tcgetattr(int fd, struct termios *t);
int tcsetattr(int fd, int cuando, const struct termios *t);
int tcflush(int fd, int cola);
int tcdrain(int fd);
int tcflow(int fd, int accion);
speed_t cfgetospeed(const struct termios *t);
speed_t cfgetispeed(const struct termios *t);
int cfsetospeed(struct termios *t, speed_t v);
int cfsetispeed(struct termios *t, speed_t v);
void cfmakeraw(struct termios *t);
#endif
