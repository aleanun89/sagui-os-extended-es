/* sys/ioctl.h - ioctl (D230, D627).
 *
 * Parte de la libc común (userland/libc, D210). SaguiOS no tiene la llamada ioctl: la libc resuelve en
 * libc/termios.c las que importan (TIOCGWINSZ y TIOCSWINSZ sobre la terminal virtual);
 * lo demás (FIONREAD, FIONBIO...) da ENOTTY, como antes: FIONBIO y FIONREAD los hacen fcntl y disponivel. */
#ifndef SAGUI_SYS_IOCTL_H
#define SAGUI_SYS_IOCTL_H
#define FIONBIO  0x5421
#define FIONREAD 0x541B
#define TIOCGWINSZ 0x5413
#define TIOCSWINSZ 0x5414
#define TIOCGPGRP  0x540F
#define TIOCSPGRP  0x5410
struct winsize { unsigned short ws_row, ws_col, ws_xpixel, ws_ypixel; };
int ioctl(int fd, unsigned long pedido, ...);
#endif
