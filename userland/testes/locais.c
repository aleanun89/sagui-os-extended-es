// SPDX-License-Identifier: GPL-3.0-only
/* locais.c - prueba de lo que añadió la D648 (h642): parejas de sockets con paso de descriptores, carpetas como
 * descriptores, cuentas de recursos, prioridades, pthread_atfork, semáforos, dup3, sendmsg, interfaces y volúmenes.
 *
 *   locais             todas las partes
 *   locais exec A B    (lo usa la parte de exec: qué descriptores quedan)
 *
 * Se enlaza dos veces: estático en /testes/locais y dinámico, con /lib/libc.so.1, en /apps/testes/locais_din. */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/times.h>
#include <sys/wait.h>
#include <unistd.h>
#include "sagui.h"

static int falhas;

static void ok(int cond, const char *fmt, ...)
{
    char b[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    int e = errno;
    printf("  [%s] %s\n", cond ? "ok" : "FALHA", b);
    if (!cond) { printf("          errno %d (%s)\n", e, strerror(e)); falhas++; }
    fflush(stdout);
}

static void parte(const char *nome) { printf("LOCAIS %s\n", nome); fflush(stdout); }

static int da_erro(long r, int e) { return r == -1 && errno == e; }

static unsigned livre_kb(void)
{
    info_memoria_t m;
    memset(&m, 0, sizeof m);
    info_sistema(INFO_MEMORIA, &m, INFO_MEMORIA_V1);
    return m.livre_kb;
}

static int abiertos(void)
{
    int n = 0;
    for (int i = 0; i < 128; i++) if (fcntl(i, F_GETFD) >= 0) n++;
    return n;
}

static int listo(int fd, int eventos)
{
    struct pollfd p = { fd, (short)eventos, 0 };
    return poll(&p, 1, 0) < 0 ? -1 : p.revents;
}

static volatile int sigpipes;
static void ao_sigpipe(int s) { (void)s; sigpipes++; }

/* ---------------------------------------------------------------- parejas */

static void parejas(void)
{
    int v[2];
    char b[64];
    parte("parejas");
    ok(da_erro(socketpair(AF_INET, SOCK_STREAM, 0, v), EOPNOTSUPP), "socketpair(AF_INET): EOPNOTSUPP");
    ok(da_erro(socketpair(AF_UNIX, SOCK_DGRAM, 0, v), EPROTONOSUPPORT), "socketpair de datagramas: EPROTONOSUPPORT");
    ok(da_erro(socketpair(AF_UNIX, SOCK_STREAM, 0, (int *)0x1000), EFAULT), "socketpair con un puntero del kernel: EFAULT");
    ok(da_erro(socket(AF_UNIX, SOCK_STREAM, 0), EAFNOSUPPORT), "socket(AF_UNIX) sigue sin existir: EAFNOSUPPORT");
    ok(socketpair(AF_UNIX, SOCK_STREAM, 0, v) == 0, "socketpair");
    struct stat st;
    ok(fstat(v[0], &st) == 0 && S_ISSOCK(st.st_mode), "fstat dice que es un socket");
    int t = 0; socklen_t tn = sizeof t;
    ok(getsockopt(v[0], SOL_SOCKET, SO_TYPE, &t, &tn) == 0 && t == SOCK_STREAM, "SO_TYPE es SOCK_STREAM");
    ok(listo(v[0], POLLIN | POLLOUT) == POLLOUT, "vacia: se puede escribir y no leer");
    ok(write(v[0], "hola", 4) == 4 && write(v[1], "adios", 5) == 5, "escribir en los dos sentidos");
    ok(listo(v[1], POLLIN) == POLLIN, "con datos: se puede leer");
    ok(recv(v[1], b, 2, MSG_PEEK) == 2 && !memcmp(b, "ho", 2), "MSG_PEEK mira sin sacar");
    ok(read(v[1], b, sizeof b) == 4 && !memcmp(b, "hola", 4), "un extremo lee lo del otro");
    ok(read(v[0], b, sizeof b) == 5 && !memcmp(b, "adios", 5), "y al reves");
    ok(da_erro(recv(v[0], b, 4, MSG_DONTWAIT), EAGAIN), "MSG_DONTWAIT sin datos: EAGAIN");
    ok(da_erro(lseek(v[0], 0, SEEK_CUR), EACCES) || errno == ESPIPE, "no se puede posicionar");
    /* 300 KB entre procesos: varias vueltas del búfer, con esperas en los dos lados. */
    pid_t h = fork();
    if (h == 0) {
        close(v[0]);
        unsigned n = 0, mal = 0;
        static unsigned char g[7001];
        int r;
        while ((r = read(v[1], g, sizeof g)) > 0) for (int i = 0; i < r; i++, n++) if (g[i] != (unsigned char)(n * 7 + (n >> 8))) mal++;
        _exit(n == 300000 && !mal && r == 0 ? 0 : 1);
    }
    close(v[1]);
    static unsigned char g[300000];
    for (unsigned i = 0; i < sizeof g; i++) g[i] = (unsigned char)(i * 7 + (i >> 8));
    ok(send(v[0], g, sizeof g, 0) == (ssize_t)sizeof g, "send bloqueante lo manda todo (300 KB)");
    ok(shutdown(v[0], SHUT_WR) == 0, "shutdown(SHUT_WR)");
    int e = -1;
    ok(waitpid(h, &e, 0) == h && e == 0, "el hijo lo recibe entero y en orden, y ve el fin");
    close(v[0]);
    /* Cierres. */
    socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0, v);
    ok((fcntl(v[0], F_GETFL) & O_NONBLOCK) && fcntl(v[1], F_GETFD) == FD_CLOEXEC, "SOCK_NONBLOCK y SOCK_CLOEXEC");
    int n = 0, r;
    while ((r = write(v[0], g, 1000)) > 0) n += r;
    ok(r == -1 && errno == EAGAIN && n == 4096 && listo(v[0], POLLOUT) == 0, "llena sin bloquear: EAGAIN a los 4096 bytes (%d)", n);
    close(v[0]);
    ok(listo(v[1], POLLIN) & POLLHUP, "el otro cerro: POLLHUP");
    n = 0;
    while ((r = read(v[1], g, 3000)) > 0) n += r;
    ok(r == 0 && n == 4096, "se lee lo que quedaba y luego el fin");
    struct sigaction a, antes;
    memset(&a, 0, sizeof a);
    a.sa_handler = ao_sigpipe;
    sigaction(SIGPIPE, &a, &antes);
    sigpipes = 0;
    ok(da_erro(send(v[1], "x", 1, MSG_NOSIGNAL), EPIPE) && sigpipes == 0, "escribir sin nadie: EPIPE, sin senal con MSG_NOSIGNAL");
    ok(da_erro(write(v[1], "x", 1), EPIPE) && sigpipes == 1, "y con SIGPIPE en un write");
    sigaction(SIGPIPE, &antes, NULL);
    close(v[1]);
    socketpair(AF_UNIX, SOCK_STREAM, 0, v);
    shutdown(v[1], SHUT_RD);
    ok(read(v[1], b, 1) == 0 && da_erro(send(v[0], "x", 1, MSG_NOSIGNAL), EPIPE), "shutdown(SHUT_RD): fin al leer, EPIPE al otro");
    close(v[0]); close(v[1]);
    /* Punteros malos directamente al kernel. */
    socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0, v);
    par_mensagem_t m = { 0x1000, 4, 0, 0, 0, 0 };
    int r1 = par_op(PAR_ENVIAR, v[0], (unsigned)&m), r2 = par_op(PAR_ENVIAR, v[0], 0x1000);
    m.dados = (unsigned)b; m.fds = 0xFFFFFFF0u; m.nfds = 8;
    int r3 = par_op(PAR_ENVIAR, v[0], (unsigned)&m), r4 = par_op(PAR_RECEBER, v[0], (unsigned)&m);
    m.nfds = 0x40000001u; m.fds = (unsigned)b;
    int r5 = par_op(PAR_ENVIAR, v[0], (unsigned)&m);
    m.nfds = 0; m.tamanho = 0xFFFFFFFFu;
    int r6 = par_op(PAR_ENVIAR, v[0], (unsigned)&m);
    ok(r1 == ERRO_ENDERECO && r2 == ERRO_ENDERECO && r3 == ERRO_ENDERECO && r4 == ERRO_ENDERECO && r5 == ERRO_INVALIDO && r6 == ERRO_ENDERECO,
       "punteros y tamanos malos: rechazados (%d %d %d %d %d %d)", r1, r2, r3, r4, r5, r6);
    ok(par_op(PAR_ENVIAR, 1, (unsigned)&m) == ERRO_INVALIDO && par_op(99, v[0], 0) == ERRO_INVALIDO &&
       par_op(PAR_DESLIGAR, v[0], 3) == ERRO_INVALIDO && par_op(PAR_RECEBER, 127, (unsigned)&m) == ERRO_DESCRITOR,
       "otro descriptor, otra operacion: rechazados");
    close(v[0]); close(v[1]);
}

/* ---------------------------------------------------------------- SCM_RIGHTS */

static ssize_t mandar(int s, const char *texto, size_t n, const int *fds, int nfds, int flags)
{
    union { struct cmsghdr c; char b[CMSG_SPACE(20 * sizeof(int))]; } u;
    struct iovec io = { (void *)texto, n };
    struct msghdr m;
    memset(&m, 0, sizeof m);
    memset(&u, 0, sizeof u);
    m.msg_iov = &io;
    m.msg_iovlen = 1;
    if (nfds) {
        m.msg_control = u.b;
        m.msg_controllen = CMSG_SPACE((size_t)nfds * sizeof(int));
        struct cmsghdr *c = CMSG_FIRSTHDR(&m);
        c->cmsg_level = SOL_SOCKET;
        c->cmsg_type = SCM_RIGHTS;
        c->cmsg_len = CMSG_LEN((size_t)nfds * sizeof(int));
        memcpy(CMSG_DATA(c), fds, (size_t)nfds * sizeof(int));
    }
    return sendmsg(s, &m, flags);
}

static ssize_t coger(int s, char *b, size_t n, int *fds, int sitio, int *nfds, int *flags, int pedir)
{
    union { struct cmsghdr c; char b[CMSG_SPACE(16 * sizeof(int))]; } u;
    struct iovec io[2] = { { b, n > 1 ? 1 : n }, { b + 1, n > 1 ? n - 1 : 0 } };   /* en dos trozos a propósito */
    struct msghdr m;
    memset(&m, 0, sizeof m);
    m.msg_iov = io;
    m.msg_iovlen = 2;
    m.msg_control = sitio ? u.b : NULL;
    m.msg_controllen = sitio ? CMSG_LEN((size_t)sitio * sizeof(int)) : 0;
    *nfds = 0;
    ssize_t r = recvmsg(s, &m, pedir);
    if (flags) *flags = m.msg_flags;
    struct cmsghdr *c = r >= 0 ? CMSG_FIRSTHDR(&m) : NULL;
    if (c && c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS) {
        *nfds = (int)((c->cmsg_len - CMSG_LEN(0)) / sizeof(int));
        memcpy(fds, CMSG_DATA(c), (size_t)*nfds * sizeof(int));
    }
    return r;
}

/* ¿Sigue abierto en algún sitio el extremo de escritura de esta tubería? (0 = ya no: fin) */
static int viva(int lectura)
{
    return !(listo(lectura, POLLIN) & POLLHUP);
}

static void descriptores(void)
{
    int v[2], p[2], f[16], n, fl;
    char b[64];
    parte("descriptores");
    /* Entre procesos: el padre manda un fichero y lo cierra; el hijo lo lee desde donde iba y escribe por una tubería. */
    int a = open("/tmp/locais.txt", O_RDWR | O_CREAT | O_TRUNC, 0644);
    write(a, "0123456789", 10);
    lseek(a, 4, SEEK_SET);
    socketpair(AF_UNIX, SOCK_STREAM, 0, v);
    pipe(p);
    pid_t h = fork();
    if (h == 0) {
        close(v[0]); close(p[0]); close(p[1]); close(a);
        int bien = coger(v[1], b, sizeof b, f, 16, &n, &fl, 0) == 4 && n == 2 && !memcmp(b, "toma", 4) && fl == 0;
        if (bien) bien = read(f[0], b, 3) == 3 && !memcmp(b, "456", 3);
        if (bien) write(f[1], "recibido", 8);
        _exit(bien ? 0 : 1);
    }
    f[0] = a; f[1] = p[1];
    ok(mandar(v[0], "toma", 4, f, 2, 0) == 4, "sendmsg con un fichero y una tuberia");
    close(a); close(p[1]);
    int e = -1;
    waitpid(h, &e, 0);
    ok(e == 0, "el hijo los recibe abiertos y con la posicion del padre");
    ok(read(p[0], b, sizeof b) == 8 && !memcmp(b, "recibido", 8) && read(p[0], b, 1) == 0, "lo que escribe en la tuberia llega, y al morir se cierra");
    close(p[0]);
    /* Fronteras: cada lectura da los de un mensaje, con su primer byte. */
    int c1[2], c2[2];
    pipe(c1); pipe(c2);
    write(v[0], "aa", 2);
    mandar(v[0], "bbb", 3, &c1[1], 1, 0);
    mandar(v[0], "cc", 2, &c2[1], 1, 0);
    write(v[0], "dd", 2);
    close(c1[1]); close(c2[1]);
    ok(coger(v[1], b, 64, f, 16, &n, NULL, 0) == 2 && n == 0, "lo anterior al mensaje llega sin descriptores");
    ok(coger(v[1], b, 1, f, 16, &n, NULL, MSG_CMSG_CLOEXEC) == 1 && n == 1 && *b == 'b' && fcntl(f[0], F_GETFD) == FD_CLOEXEC,
       "con su primer byte llega el descriptor (MSG_CMSG_CLOEXEC)");
    ok(viva(c1[0]) && close(f[0]) == 0 && !viva(c1[0]), "cerrado el recibido, la tuberia se acaba");
    ok(coger(v[1], b, 64, f, 16, &n, NULL, 0) == 2 && n == 0 && !memcmp(b, "bb", 2), "el resto del mensaje no pasa al siguiente");
    ok(recv(v[1], b, 64, MSG_PEEK) == 4 && viva(c2[0]), "mirar (MSG_PEEK) no entrega ni cierra");
    ok(read(v[1], b, 64) == 4 && !memcmp(b, "ccdd", 4) && !viva(c2[0]), "un read corriente los cierra");
    close(c1[0]); close(c2[0]);
    /* No caben: se cierran los que sobran. */
    int t[3][2], env[3];
    for (int i = 0; i < 3; i++) { pipe(t[i]); env[i] = t[i][1]; }
    mandar(v[0], "x", 1, env, 3, 0);
    for (int i = 0; i < 3; i++) close(env[i]);
    ok(coger(v[1], b, 64, f, 1, &n, &fl, 0) == 1 && n == 1 && (fl & MSG_CTRUNC) && viva(t[0][0]) && !viva(t[1][0]) && !viva(t[2][0]),
       "sin sitio para todos: MSG_CTRUNC y los demas, cerrados");
    close(f[0]);
    for (int i = 0; i < 3; i++) close(t[i][0]);
    /* Pendientes al cerrar, y quien los mandó muerto. */
    pipe(p);
    h = fork();
    if (h == 0) { mandar(v[0], "x", 1, &p[1], 1, 0); kill(getpid(), SIGKILL); }
    waitpid(h, &e, 0);
    close(p[1]);
    ok(viva(p[0]), "quien lo mando murio: sigue en camino");
    close(v[1]);
    ok(!viva(p[0]), "se cierra quien tenia que recibirlo: se suelta");
    close(v[0]); close(p[0]);
    socketpair(AF_UNIX, SOCK_STREAM, 0, v);
    pipe(p);
    mandar(v[0], "x", 1, &p[1], 1, 0);
    close(p[1]);
    shutdown(v[1], SHUT_RD);
    ok(!viva(p[0]), "shutdown(SHUT_RD) tambien los suelta");
    close(p[0]); close(v[0]); close(v[1]);
    /* Lo que no se puede. */
    socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0, v);
    int w[2], malo = 100, muchos[17];
    socketpair(AF_UNIX, SOCK_STREAM, 0, w);
    for (int i = 0; i < 17; i++) muchos[i] = 1;
    ok(da_erro(mandar(v[0], "x", 1, w, 1, 0), EOPNOTSUPP) && da_erro(mandar(v[0], "x", 1, v, 2, 0), EOPNOTSUPP), "una pareja dentro de otra (o de si misma): EOPNOTSUPP");
    ok(da_erro(mandar(v[0], "x", 1, &malo, 1, 0), EBADF), "un descriptor cerrado: EBADF");
    ok(da_erro(mandar(v[0], "x", 1, muchos, 17, 0), EINVAL), "mas de 16: EINVAL");
    ok(da_erro(mandar(v[0], "", 0, muchos, 1, 0), EINVAL), "sin ningun byte: EINVAL");
    ok(da_erro(recv(v[1], b, 1, 0), EAGAIN), "y nada de eso dejo datos");
    int k = 0;
    while (mandar(v[0], "y", 1, muchos, 16, 0) == 1) k++;
    ok(k == 8 && errno == EAGAIN, "ocho mensajes con descriptores en camino, y el noveno espera (%d)", k);
    ok(coger(v[1], b, 64, f, 16, &n, NULL, 0) == 1 && n == 16 && mandar(v[0], "y", 1, muchos, 1, 0) == 1, "al leer uno, cabe otro");
    for (int i = 0; i < n; i++) close(f[i]);
    /* El tope de todo el sistema: cuatro parejas más con 128 cada una. */
    int x[8][2], total = 0, err = 0;
    for (int i = 0; i < 8; i++) {
        socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0, x[i]);
        while (mandar(x[i][0], "z", 1, muchos, 16, 0) == 1) total += 16;
        if (errno == EMFILE) err = 1;
    }
    ok(err && total + 113 <= 512 && total + 113 > 480, "tope de descriptores en camino en el sistema (%d mas)", total);
    for (int i = 0; i < 8; i++) { close(x[i][0]); close(x[i][1]); }
    close(v[0]); close(v[1]); close(w[0]); close(w[1]);
    /* Tabla de descriptores llena al recibir. */
    socketpair(AF_UNIX, SOCK_STREAM, 0, v);
    mandar(v[0], "x", 1, muchos, 2, 0);
    int lleno[128], l = 0;
    while (l < 128 && (lleno[l] = dup(1)) >= 0) l++;
    ok(errno == EMFILE && coger(v[1], b, 64, f, 16, &n, &fl, 0) == 1 && n == 0 && (fl & MSG_CTRUNC), "tabla llena: llega el dato, MSG_CTRUNC");
    while (l) close(lleno[--l]);
    close(v[0]); close(v[1]);
    /* Fugas: 3000 vueltas, unas leyendo y otras cerrando con el descriptor en camino. */
    int antes_fd = abiertos();
    unsigned antes = livre_kb();
    for (int i = 0; i < 3000; i++) {
        if (socketpair(AF_UNIX, SOCK_STREAM, 0, v) < 0 || pipe(p) < 0) break;
        mandar(v[0], "x", 1, p, 2, 0);
        if (i & 1) { coger(v[1], b, 4, f, i & 2 ? 2 : 1, &n, NULL, 0); while (n) close(f[--n]); }
        close(p[0]); close(v[i & 4 ? 0 : 1]); close(p[1]); close(v[i & 4 ? 1 : 0]);
    }
    unsigned despues = livre_kb();
    ok(abiertos() == antes_fd && antes < despues + 200, "3000 parejas con descriptores: sin fugas (%u -> %u KB libres)", antes, despues);
    unlink("/tmp/locais.txt");
}

/* ---------------------------------------------------------------- carpetas y descriptores */

static void carpetas(void)
{
    struct stat st, st2;
    char b[300], antes[300];
    parte("carpetas");
    getcwd(antes, sizeof antes);
    mkdir("/tmp/loc", 0755); mkdir("/tmp/loc/dentro", 0755);
    int a = open("/tmp/loc/f", O_WRONLY | O_CREAT, 0644);
    write(a, "abc", 3); close(a);
    int d = open("/tmp/loc", O_RDONLY);
    ok(d >= 0 && fstat(d, &st) == 0 && S_ISDIR(st.st_mode), "open de una carpeta y fstat");
    ok(da_erro(read(d, b, 4), EISDIR), "read en ella: EISDIR");
    ok(da_erro(open("/tmp/loc", O_RDWR), EISDIR), "para escribir: EISDIR");
    ok(da_erro(open("/tmp/loc/f", O_RDONLY | O_DIRECTORY), ENOTDIR), "O_DIRECTORY con un fichero: ENOTDIR");
    ok(abrir("/tmp/loc", ABRIR_LER) == ERRO_E_PASTA, "la llamada de siempre, sin ABRIR_PASTA, no cambia");
    ok(da_erro(open("/tmp/nohay", O_RDONLY | O_DIRECTORY), ENOENT), "una que no existe: ENOENT");
    ok((a = openat(d, "f", O_RDONLY)) >= 0 && read(a, b, 9) == 3, "openat");
    close(a);
    ok(fstatat(d, "dentro", &st2, 0) == 0 && S_ISDIR(st2.st_mode), "fstatat");
    ok(fchdir(d) == 0 && getcwd(b, sizeof b) && !strcmp(b, "/tmp/loc"), "fchdir");
    ok(stat("f", &st) == 0 && stat("/tmp/loc/dentro/../f", &st2) == 0 && st.st_ino == st2.st_ino, "st_ino no depende de como se escriba la ruta");
    ok(fsync(d) == 0 && fdatasync(d) == 0, "fsync de una carpeta");
    for (int i = 0; i < 3; i++) {   /* las montadas: la raiz (dos capas), /home (ext2) y /apps */
        const char *mont[] = { "/", "/home", "/apps" };
        int m = open(mont[i], O_RDONLY);
        ok(m >= 0 && fsync(m) == 0, mont[i]);
        close(m);
    }
    ok(da_erro(fchdir(1), ENOTDIR) && da_erro(fchdir(99), EBADF), "fchdir a lo que no es carpeta: ENOTDIR, EBADF");
    DIR *p = opendir("dentro");
    ok(p && fchdir(dirfd(p)) == 0 && getcwd(b, sizeof b) && !strcmp(b, "/tmp/loc/dentro"), "dirfd da un descriptor de verdad");
    int dp = p ? dirfd(p) : -1;
    ok(p && closedir(p) == 0 && da_erro(fcntl(dp, F_GETFD), EBADF), "y closedir lo cierra");
    p = fdopendir(dup(d));
    int n = 0;
    for (struct dirent *e; p && (e = readdir(p)); ) if (!strcmp(e->d_name, "f") || !strcmp(e->d_name, "dentro")) n++;
    ok(n == 2, "fdopendir");
    if (p) closedir(p);
    fchdir(d); chdir("/");
    int e = open("/tmp/loc/dentro", O_RDONLY | O_DIRECTORY);
    rmdir("/tmp/loc/dentro");
    ok(da_erro(fchdir(e), ENOENT) && da_erro(openat(e, "x", O_RDONLY), ENOENT), "borrada la carpeta: ENOENT");
    close(e);
    ok(descritor_op(d, DESC_CAMINHO, 0x1000) < 0 && descritor_caminho(d, (char *)0x1000, 100) == ERRO_ENDERECO &&
       descritor_caminho(d, b, 3) == ERRO_LIMITE, "DESC_CAMINHO con punteros y tamanos malos");
    close(d);
    unlink("/tmp/loc/f"); rmdir("/tmp/loc");
    chdir(antes);
    /* dup3 y compañía. */
    a = open("/etc/hostname", O_RDONLY);
    if (a < 0) a = open("/etc/usuarios", O_RDONLY);
    struct flock cerrojo = { F_WRLCK, SEEK_SET, 0, 0, 0 };
    ok(da_erro(fcntl(a, F_SETLK, &cerrojo), ENOSYS), "bloqueo de un fichero: ENOSYS, no un exito falso");
    ok(dup3(a, 50, O_CLOEXEC) == 50 && fcntl(50, F_GETFD) == FD_CLOEXEC, "dup3 con O_CLOEXEC");
    ok(da_erro(dup3(a, a, 0), EINVAL) && da_erro(dup3(99, 51, 0), EBADF), "dup3 al mismo: EINVAL; de uno cerrado: EBADF");
    close(50); close(a);
    a = open("/tmp/loc.s", O_RDWR | O_CREAT, 0644);
    write(a, "x", 1);
    ok(fdatasync(a) == 0 && da_erro(fdatasync(99), EBADF), "fdatasync");
    close(a); unlink("/tmp/loc.s");
}

/* ---------------------------------------------------------------- recursos */

static void gastar(unsigned ms)   /* CPU en el programa */
{
    volatile unsigned x = 0;
    unsigned t = tempo_ms();
    while (tempo_ms() - t < ms) for (int i = 0; i < 200000; i++) x += (unsigned)i;
}

static long en_ms(const struct timeval *t) { return t->tv_sec * 1000l + t->tv_usec / 1000; }

/* La estructura de antes de la D648, con el símbolo de antes: un programa dinámico viejo. */
struct viejo { struct timeval u, s; long max; unsigned guarda[16]; };
int getrusage_viejo(int quem, struct viejo *r) __asm__("getrusage");

static void *hilo_gasta(void *x) { struct rusage *r = x; gastar(150); getrusage(RUSAGE_THREAD, r); return NULL; }

static __attribute__((noinline)) void pila_honda(void)
{
    volatile char pila[600 * 1024];
    for (unsigned i = 0; i < sizeof pila; i += 4096) pila[i] = 1;
}

static void recursos(void)
{
    struct rusage a, b, c;
    parte("recursos");
    ok(sizeof(struct rusage) == 72, "struct rusage: los 72 bytes de Linux i386");
    getrusage(RUSAGE_SELF, &a);
    printf("    hasta aqui: %ld ms del programa y %ld del kernel\n", en_ms(&a.ru_utime), en_ms(&a.ru_stime));
    ok(da_erro(getrusage(7, &a), EINVAL) && uso_recursos(0, (uso_recursos_t *)0x1000) == ERRO_ENDERECO, "quien y puntero malos: rechazados");
    getrusage(RUSAGE_SELF, &a);
    dormir(300);
    getrusage(RUSAGE_SELF, &b);
    ok(en_ms(&b.ru_utime) + en_ms(&b.ru_stime) - en_ms(&a.ru_utime) - en_ms(&a.ru_stime) <= 50 && b.ru_nvcsw > a.ru_nvcsw,
       "dormir 300 ms no gasta CPU y es un cambio voluntario (%ld y %ld ms)", en_ms(&b.ru_utime) - en_ms(&a.ru_utime), en_ms(&b.ru_stime) - en_ms(&a.ru_stime));
    gastar(400);
    getrusage(RUSAGE_SELF, &c);
    ok(en_ms(&c.ru_utime) - en_ms(&b.ru_utime) >= 150, "400 ms de cuentas: %ld ms en el programa y %ld del kernel",
       en_ms(&c.ru_utime) - en_ms(&b.ru_utime), en_ms(&c.ru_stime) - en_ms(&b.ru_stime));
    /* tiempo de kernel: leer del kernel 400 ms seguidos, con escrituras grandes en una pareja */
    int par[2];
    static char lote[4096];
    getrusage(RUSAGE_SELF, &a);
    socketpair(AF_UNIX, SOCK_STREAM, 0, par);
    for (unsigned t0 = tempo_ms(); tempo_ms() - t0 < 400;) { write(par[0], lote, sizeof lote); read(par[1], lote, sizeof lote); }
    close(par[0]); close(par[1]);
    getrusage(RUSAGE_SELF, &b);
    long us = en_ms(&b.ru_utime) - en_ms(&a.ru_utime), ss = en_ms(&b.ru_stime) - en_ms(&a.ru_stime);
    /* La suma se queda corta: el tic que cae dentro de una llamada no se apunta al programa (uso.c); con el PC cargado, aún más. */
    ok(ss >= 20 && us + ss >= 120 && us + ss <= 600, "llamadas durante 400 ms: %ld ms del kernel y %ld del programa", ss, us);
    getrusage(RUSAGE_SELF, &c);
    size_t n = 24u << 20;
    long max0 = c.ru_maxrss;
    char *m = malloc(n);
    for (size_t i = 0; m && i < n; i += 4096) m[i] = 1;
    free(m);
    getrusage(RUSAGE_SELF, &c);
    ok(c.ru_maxrss - max0 > 20 * 1024, "ru_maxrss recuerda 24 MB ya devueltos (%ld -> %ld KB)", max0, c.ru_maxrss);
    pila_honda();
    getrusage(RUSAGE_SELF, &b);
    ok(b.ru_minflt - c.ru_minflt >= 40, "la pila que crece son fallos menores (%ld)", b.ru_minflt - c.ru_minflt);
    /* Los hijos: cuentan al recogerlos. */
    getrusage(RUSAGE_CHILDREN, &a);
    pid_t h = fork();
    if (h == 0) {
        pid_t nieto = fork();
        if (nieto == 0) { gastar(200); _exit(0); }
        waitpid(nieto, NULL, 0);
        gastar(200);
        _exit(0);
    }
    siginfo_t nada; (void)nada;
    dormir(700);
    getrusage(RUSAGE_CHILDREN, &b);
    ok(en_ms(&b.ru_utime) == en_ms(&a.ru_utime), "un hijo sin recoger no cuenta");
    waitpid(h, NULL, 0);
    getrusage(RUSAGE_CHILDREN, &b);
    ok(en_ms(&b.ru_utime) - en_ms(&a.ru_utime) >= 150 && b.ru_maxrss > 0, "recogido, cuentan el y el nieto: %ld ms, %ld KB",
       en_ms(&b.ru_utime) - en_ms(&a.ru_utime), b.ru_maxrss);
    struct tms t;
    ok(times(&t) != (clock_t)-1 && t.tms_cutime >= 15 && t.tms_utime > 0, "times: %ld y %ld centesimas", (long)t.tms_utime, (long)t.tms_cutime);
    pthread_t hilo;
    memset(&c, 0, sizeof c);
    pthread_create(&hilo, NULL, hilo_gasta, &c);
    pthread_join(hilo, NULL);
    getrusage(RUSAGE_THREAD, &a);
    getrusage(RUSAGE_SELF, &b);
    ok(en_ms(&c.ru_utime) >= 50 && en_ms(&c.ru_utime) <= 200 && en_ms(&b.ru_utime) >= en_ms(&a.ru_utime) + en_ms(&c.ru_utime) - 20,
       "RUSAGE_THREAD: el hilo %ld ms; el proceso los suma", en_ms(&c.ru_utime));
    /* Compatibilidad con los binarios viejos. */
    struct viejo v;
    memset(&v, 0x5A, sizeof v);
    int r = getrusage_viejo(RUSAGE_SELF, &v), intacta = 1;
    for (int i = 0; i < 16; i++) if (v.guarda[i] != 0x5A5A5A5Au) intacta = 0;
    ok(r == 0 && intacta && v.max == b.ru_maxrss && en_ms(&v.u) >= en_ms(&b.ru_utime), "el getrusage de antes escribe sus 20 bytes y ni uno mas");
}

static int orden[8], n_orden;
/* Los manejadores quedan puestos para los fork de las partes siguientes: solo se apunta hasta llenar "orden". */
static void anotar(int x) { if (n_orden < 8) orden[n_orden++] = x; }
static void antes1(void) { anotar(1); }
static void antes2(void) { anotar(2); }
static void padre1(void) { anotar(3); }
static void padre2(void) { anotar(4); }
static void hijo1(void) { anotar(5); }
static void hijo2(void) { anotar(6); }

static sem_t semaforo;
static volatile int pasos;
static void *hilo_sem(void *x) { for (int i = 0; i < 1000; i++) { sem_wait(&semaforo); pasos++; } return x; }
static pthread_t yo_hilo;     /* D675: lo que el hilo dice de sí mismo */
static void *hilo_yo(void *x) { yo_hilo = pthread_self(); return x; }

static void procesos(void)
{
    parte("procesos");
    int uid = usuario_op(USU_CONSULTAR, 0, 0) & 0xFFFF;
    errno = 0;
    ok(getpriority(PRIO_PROCESS, 0) == 0 && errno == 0, "getpriority: 0");
    ok(setpriority(PRIO_PROCESS, 0, 5) == 0 && getpriority(PRIO_PROCESS, 0) == 5 && nice(2) == 7, "setpriority y nice");
    pid_t h = fork();
    if (h == 0) _exit(getpriority(PRIO_PROCESS, 0));
    int e = 0;
    waitpid(h, &e, 0);
    ok(WEXITSTATUS(e) == 7, "el hijo la hereda");
    /* La autoprueba corre como root; lo de una cuenta normal, en un hijo con otro uid. */
    h = fork();
    if (h == 0) {
        struct rusage u;
        int v[2], r = 0;
        if (usuario_op(USU_FIJAR, 1000, 1000) < 0) r = 1;
        else if (!da_erro(setpriority(PRIO_PROCESS, 0, -5), EACCES)) r = 2;
        else if (!da_erro(setpriority(PRIO_PROCESS, (unsigned)getppid(), 10), EPERM)) r = 3;
        else if (getrusage(RUSAGE_SELF, &u) != 0 || socketpair(AF_UNIX, SOCK_STREAM, 0, v) != 0) r = 4;
        _exit(r);
    }
    waitpid(h, &e, 0);
    ok(e == 0, "sin ser root: ni prioridad negativa ni la de otra cuenta; getrusage y socketpair, si (%d)", WEXITSTATUS(e));
    ok(setpriority(PRIO_PROCESS, 0, -30) == 0 && getpriority(PRIO_PROCESS, 0) == -20 && setpriority(PRIO_PROCESS, 0, 0) == 0, "root: hasta -20");
    ok(getpriority(PRIO_PGRP, 0) == getpriority(PRIO_PROCESS, 0) || getpriority(PRIO_PGRP, 0) < 20, "la del grupo");
    ok(getpriority(PRIO_USER, (unsigned)uid) >= -20, "la del usuario");
    ok(da_erro(getpriority(PRIO_PROCESS, 99999), ESRCH) && da_erro(getpriority(9, 0), EINVAL), "quien no existe: ESRCH; que no existe: EINVAL");
    pthread_atfork(antes1, padre1, hijo1);
    pthread_atfork(NULL, NULL, NULL);
    pthread_atfork(antes2, padre2, hijo2);
    h = fork();
    if (h == 0) _exit(n_orden == 4 && orden[0] == 2 && orden[1] == 1 && orden[2] == 5 && orden[3] == 6 ? 0 : 1);
    waitpid(h, &e, 0);
    ok(e == 0, "pthread_atfork en el hijo, en su orden");
    ok(n_orden == 4 && orden[0] == 2 && orden[1] == 1 && orden[2] == 3 && orden[3] == 4, "y en el padre");
    pthread_t t[2];
    sem_init(&semaforo, 0, 0);
    ok(da_erro(sem_trywait(&semaforo), EAGAIN) && da_erro(sem_init(&semaforo, 1, 0), ENOSYS), "semaforo a cero: EAGAIN; entre procesos: ENOSYS");
    struct timespec li;
    clock_gettime(CLOCK_REALTIME, &li);
    li.tv_sec++;
    unsigned t0 = tempo_ms();
    ok(da_erro(sem_timedwait(&semaforo, &li), ETIMEDOUT) && tempo_ms() - t0 >= 900, "sem_timedwait");
    for (int i = 0; i < 2; i++) pthread_create(&t[i], NULL, hilo_sem, NULL);
    for (int i = 0; i < 2000; i++) sem_post(&semaforo);
    for (int i = 0; i < 2; i++) pthread_join(t[i], NULL);
    int val = -1;
    sem_getvalue(&semaforo, &val);
    ok(val == 0, "2000 sem_post para dos hilos");
    /* D675: pthread_self() dentro del hilo es lo que dio pthread_create (std::this_thread::get_id() de la libstdc++) */
    pthread_t hy;
    yo_hilo = 0;
    ok(pthread_create(&hy, NULL, hilo_yo, NULL) == 0 && pthread_join(hy, NULL) == 0 && pthread_equal(yo_hilo, hy) && !pthread_equal(hy, pthread_self()),
       "pthread_self en el hilo = el de pthread_create (%lu, %lu)", (unsigned long)yo_hilo, (unsigned long)hy);
    ok(pthread_join(hy, NULL) == ESRCH && pthread_join(pthread_self(), NULL) == EDEADLK, "pthread_join de uno ya recogido: ESRCH; de si mismo: EDEADLK");
}

/* ---------------------------------------------------------------- red */

static void red(void)
{
    parte("red");
    struct ifaddrs *l = NULL;
    int lo = 0, n = 0;
    ok(getifaddrs(&l) == 0, "getifaddrs");
    for (struct ifaddrs *i = l; i; i = i->ifa_next) {
        unsigned k = if_nametoindex(i->ifa_name);
        char nome[IF_NAMESIZE];
        struct sockaddr_in *s = (struct sockaddr_in *)i->ifa_addr;
        printf("    %s (%u) flags %x %08x\n", i->ifa_name, k, i->ifa_flags, s ? (unsigned)ntohl(s->sin_addr.s_addr) : 0);
        if (k == (unsigned)n + 1 && if_indextoname(k, nome) && !strcmp(nome, i->ifa_name)) n++; else n = -100;
        if ((i->ifa_flags & IFF_LOOPBACK) && s && ntohl(s->sin_addr.s_addr) == INADDR_LOOPBACK) lo = 1;
    }
    freeifaddrs(l);
    ok(lo && n > 0, "lista las interfaces, con lo en 127.0.0.1, y sus numeros");
    ok(if_nametoindex("nohay0") == 0 && errno == ENODEV && !if_indextoname(99, (char[IF_NAMESIZE]){0}) && errno == ENXIO, "las que no existen: ENODEV, ENXIO");
    struct sockaddr_in d = { 0 }, de;
    d.sin_family = AF_INET;
    d.sin_port = htons(7642);
    d.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int s = socket(AF_INET, SOCK_DGRAM, 0), c = socket(AF_INET, SOCK_DGRAM, 0);
    ok(bind(s, (struct sockaddr *)&d, sizeof d) == 0, "UDP en 127.0.0.1");
    struct iovec io[3] = { { "uno ", 4 }, { "dos ", 4 }, { "tres", 4 } };
    struct msghdr m;
    memset(&m, 0, sizeof m);
    m.msg_name = &d; m.msg_namelen = sizeof d; m.msg_iov = io; m.msg_iovlen = 3;
    ok(sendmsg(c, &m, 0) == 12, "sendmsg de tres trozos: un datagrama");
    char a[5] = "", b[20] = "";
    struct iovec ir[2] = { { a, 4 }, { b, 16 } };
    memset(&m, 0, sizeof m);
    m.msg_name = &de; m.msg_namelen = sizeof de; m.msg_iov = ir; m.msg_iovlen = 2;
    ok(recvmsg(s, &m, 0) == 12 && !strcmp(a, "uno ") && !strcmp(b, "dos tres") && ntohl(de.sin_addr.s_addr) == INADDR_LOOPBACK, "recvmsg lo reparte y dice de quien");
    ok(da_erro(mandar(c, "x", 1, &s, 1, 0), EOPNOTSUPP), "SCM_RIGHTS por la red: EOPNOTSUPP");
    ok(da_erro(recv(s, b, 4, MSG_PEEK | MSG_DONTWAIT), EAGAIN), "MSG_PEEK sin nada: EAGAIN");
    sendto(c, "datos", 5, 0, (struct sockaddr *)&d, sizeof d);
    ok(recv(s, b, 16, MSG_PEEK) == 5 && recv(s, b, 16, MSG_PEEK) == 5 && recv(s, b, 16, 0) == 5 && !memcmp(b, "datos", 5),
       "MSG_PEEK en UDP no saca el datagrama");
    struct ip_mreq g; memset(&g, 0, sizeof g);
    ok(da_erro(setsockopt(s, IPPROTO_IP, IP_ADD_MEMBERSHIP, &g, sizeof g), ENOPROTOOPT), "multidifusion: ENOPROTOOPT");
    close(s);
    /* accept4, y un socket de red por SCM_RIGHTS a un hijo. */
    s = socket(AF_INET, SOCK_STREAM, 0);
    d.sin_port = htons(7643);
    bind(s, (struct sockaddr *)&d, sizeof d);
    ok(listen(s, 2) == 0, "escucha TCP");
    int v[2];
    socketpair(AF_UNIX, SOCK_STREAM, 0, v);
    pid_t h = fork();
    if (h == 0) {
        int f[16], nf, t;
        char x[8];
        close(s); close(v[0]);
        coger(v[1], x, 1, f, 16, &nf, NULL, 0);
        int r = nf == 1 ? 0 : 1;
        if (!r && (recv(f[0], x, 2, MSG_PEEK) != 2 || memcmp(x, "pi", 2))) r = 5;   /* mirar no saca */
        if (!r && (recv(f[0], x, 4, 0) != 4 || memcmp(x, "ping", 4))) r = 2;
        if (!r && send(f[0], "pong", 4, 0) != 4) r = 3;
        socklen_t tn = sizeof t;
        if (!r && (getsockopt(f[0], SOL_SOCKET, SO_TYPE, &t, &tn) < 0 || t != SOCK_STREAM)) r = 4;
        _exit(r);
    }
    int cli = socket(AF_INET, SOCK_STREAM, 0);
    ok(connect(cli, (struct sockaddr *)&d, sizeof d) == 0, "conecta");
    int con = accept4(s, NULL, NULL, SOCK_CLOEXEC);
    ok(con >= 0 && fcntl(con, F_GETFD) == FD_CLOEXEC, "accept4 con SOCK_CLOEXEC");
    mandar(v[0], "c", 1, &con, 1, 0);
    close(con);
    write(cli, "ping", 4);
    ok(read(cli, b, 4) == 4 && !memcmp(b, "pong", 4), "la conexion pasada por SCM_RIGHTS la atiende el hijo");
    int e = -1;
    waitpid(h, &e, 0);
    ok(e == 0, "y alli es un socket de verdad (%d)", WEXITSTATUS(e));
    ok(recv(cli, b, 1, MSG_PEEK) == 0, "MSG_PEEK con la conexion cerrada: 0");
    close(cli); close(s); close(c); close(v[0]); close(v[1]);
    struct statvfs sv;
    int rv = statvfs("/tmp", &sv);
    ok(rv == 0 && sv.f_blocks > 0 && sv.f_bfree <= sv.f_blocks, "statvfs(/tmp): %lu de %lu MB libres", sv.f_bfree / 256, sv.f_blocks / 256);
    ok(da_erro(statvfs("/nohay", &sv), ENOENT), "de lo que no existe: ENOENT");
}

static void tras_exec(const char *yo)
{
    int v[2];
    char a[8], b[8];
    parte("exec");
    socketpair(AF_UNIX, SOCK_STREAM, 0, v);
    fcntl(v[1], F_SETFD, FD_CLOEXEC);
    pid_t h = fork();
    if (h == 0) {
        snprintf(a, sizeof a, "%d", v[0]); snprintf(b, sizeof b, "%d", v[1]);
        execl(yo, yo, "exec", a, b, (char *)NULL);
        _exit(9);
    }
    close(v[0]);
    char r[8] = "";
    int n = read(v[1], r, 7), e = -1;
    waitpid(h, &e, 0);
    ok(n == 2 && !strcmp(r, "si") && e == 0, "la pareja sobrevive al exec; con FD_CLOEXEC, no (%d, %d)", n, WEXITSTATUS(e));
    ok(read(v[1], r, 1) == 0, "y al terminar el programa, fin");
    close(v[1]);
}

int principal(int argc, char **argv)
{
    if (argc == 4 && !strcmp(argv[1], "exec")) {
        int a = atoi(argv[2]), b = atoi(argv[3]);
        if (fcntl(b, F_GETFD) >= 0) return 2;
        return send(a, "si", 2, 0) == 2 ? 0 : 3;   /* send: la tabla de la libc no lo conocía tras el exec */
    }
    printf("LOCAIS uid %d\n", usuario_op(USU_CONSULTAR, 0, 0) & 0xFFFF);
    parejas();
    descriptores();
    carpetas();
    recursos();
    procesos();
    red();
    tras_exec(argv[0]);
    printf("RESULTADO locais: %s (%d falhas)\n", falhas ? "FALHOU" : "SUCESSO", falhas);
    return falhas != 0;
}
