/* sockets.c - sockets BSD, select y getaddrinfo de la libc común, sobre las llamadas de red
 * del SaguiOS (criar_socket, conectar, escutar, aceitar_conexao, disponivel, esperar_rede) (D374).
 *
 * Nació con el port de Freeciv (cliente y servidor en procesos distintos, por TCP en 127.0.0.1).
 * Solo IPv4, TCP y UDP. El SaguiOS no tiene sockets «no bloqueantes»: se emulan mirando
 * disponivel(fd) antes de leer o aceptar, y un plazo de un tic (tempo_limite) al escribir.
 * D401: O_NONBLOCK lo sabe también el kernel (fcntl), connect no bloqueante da EINPROGRESS y
 * select() es de sinais.c, sobre poll.
 * D648: parejas locales (socketpair, en el kernel: SIS_PAR) con sendmsg/recvmsg y SCM_RIGHTS; y lo que esta tabla
 * recuerda de un descriptor se pregunta al kernel si hace falta: un socket heredado tras un exec, duplicado o
 * recibido por SCM_RIGHTS también sirve. */
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <limits.h>
#include <sys/un.h>
#include <unistd.h>
#include "sagui.h"

#define SOCK_MAX 256

static struct {
    unsigned char usado;
    unsigned char tipo;      /* SOCK_TCP / SOCK_UDP / SOCK_PAR (D648) */
    unsigned char nb;        /* no bloqueante */
    unsigned char escucha;
    unsigned short porta;    /* la de bind() */
} tabla[SOCK_MAX];

static int falha_s(int r)
{
    errno = __ns_errno_de(r);
    if (r == ERRO_TEMPO) errno = ETIMEDOUT;
    return -1;
}

/* ¿Es un socket? Si la tabla no lo conoce, lo dice el kernel y se apunta. */
static int es_socket(int fd)
{
    if (fd < 0 || fd >= SOCK_MAX) return 0;
    if (tabla[fd].usado) return 1;
    int t = descritor_op(fd, DESC_TIPO_SOCKET, 0);
    if (t != SOCK_TCP && t != SOCK_UDP && t != SOCK_PAR) return 0;
    memset(&tabla[fd], 0, sizeof tabla[fd]);
    int fl = descritor_op(fd, DESC_LER_FL, 0);
    tabla[fd].tipo = (unsigned char)t;
    tabla[fd].nb = fl >= 0 && (fl & DESC_FL_NAO_BLOQUEAR) ? 1 : 0;
    tabla[fd].usado = 1;
    return 1;
}

static int es_par(int fd) { return tabla[fd].tipo == SOCK_PAR; }   /* después de es_socket() */

int socket(int dominio, int tipo, int protocolo)
{
    (void)protocolo;
    if (dominio != AF_INET) { errno = EAFNOSUPPORT; return -1; }   /* AF_UNIX: solo socketpair() */
    int t = tipo & 0xff;
    if (t != SOCK_STREAM && t != SOCK_DGRAM) { errno = EPROTONOSUPPORT; return -1; }
    int fd = criar_socket(t == SOCK_STREAM ? SOCK_TCP : SOCK_UDP);
    if (fd < 0) return falha_s(fd);
    if (fd < SOCK_MAX) {
        memset(&tabla[fd], 0, sizeof tabla[fd]);
        tabla[fd].usado = 1;
        tabla[fd].tipo = (unsigned char)(t == SOCK_STREAM ? SOCK_TCP : SOCK_UDP);
        tabla[fd].nb = (tipo & SOCK_NONBLOCK) ? 1 : 0;
    }
    if (tipo & SOCK_NONBLOCK) descritor_op(fd, DESC_FIXAR_FL, DESC_FL_NAO_BLOQUEAR);   /* D401 */
    if (tipo & SOCK_CLOEXEC) descritor_op(fd, DESC_FIXAR_FD, DESC_FD_FECHAR_EXEC);
    return fd;
}

/* El resto de la libc (close) libera el descriptor; aquí solo se olvida su estado. */
void __sock_olvidar(int fd) { if (fd >= 0 && fd < SOCK_MAX) tabla[fd].usado = 0; }

int __sock_fcntl(int fd, int op, int arg)
{
    if (!es_socket(fd)) return -2;
    if (op == F_GETFL) return O_RDWR | (tabla[fd].nb ? O_NONBLOCK : 0);
    if (op == F_SETFL) { tabla[fd].nb = (arg & O_NONBLOCK) ? 1 : 0; return 0; }
    return 0;
}

int bind(int fd, const struct sockaddr *a, socklen_t n)
{
    if (!es_socket(fd)) { errno = ENOTSOCK; return -1; }
    if (es_par(fd)) { errno = EOPNOTSUPP; return -1; }
    if (!a || n < sizeof(struct sockaddr_in)) { errno = EINVAL; return -1; }
    const struct sockaddr_in *s = (const struct sockaddr_in *)a;
    unsigned porta = ntohs(s->sin_port);
    if (tabla[fd].tipo == SOCK_UDP) {
        int r;
        if (porta) {
            r = escutar(fd, (int)porta, 0);
        } else {
            /* Puerto 0: el sistema elige uno libre ya en bind(), y getsockname() lo dice (POSIX; D675: el servidor local de
             * Luanti y su cliente se encuentran así). Del mismo rango que da el kernel al enviar sin bind. */
            static unsigned vuelta;
            unsigned base = tempo_ms() + (unsigned)getpid() * 37 + __atomic_add_fetch(&vuelta, 1, __ATOMIC_RELAXED) * 101;
            r = ERRO_OCUPADO;
            for (int i = 0; i < 200 && r == ERRO_OCUPADO; i++) {
                porta = 40000 + (base + (unsigned)i) % 10000;
                r = escutar(fd, (int)porta, 0);
            }
        }
        if (r < 0) { if (r == ERRO_OCUPADO) { errno = EADDRINUSE; return -1; } return falha_s(r); }
    }
    tabla[fd].porta = (uint16_t)porta;
    return 0;
}

int listen(int fd, int fila)
{
    if (!es_socket(fd)) { errno = ENOTSOCK; return -1; }
    if (tabla[fd].tipo != SOCK_TCP) { errno = EOPNOTSUPP; return -1; }
    int r = escutar(fd, tabla[fd].porta, fila > 0 ? fila : 1);
    if (r < 0) { if (r == ERRO_OCUPADO) { errno = EADDRINUSE; return -1; } return falha_s(r); }
    tabla[fd].escucha = 1;
    return 0;
}

static void llenar_dir(struct sockaddr *a, socklen_t *n, unsigned ip, unsigned porta)
{
    struct sockaddr_in s;
    memset(&s, 0, sizeof s);
    s.sin_family = AF_INET;
    s.sin_port = htons((uint16_t)porta);
    s.sin_addr.s_addr = htonl(ip);
    if (a && n) {
        socklen_t c = *n < sizeof s ? *n : (socklen_t)sizeof s;
        memcpy(a, &s, c);
        *n = sizeof s;
    }
}

int accept(int fd, struct sockaddr *a, socklen_t *n)
{
    if (!es_socket(fd)) { errno = ENOTSOCK; return -1; }
    if (es_par(fd)) { errno = EOPNOTSUPP; return -1; }
    if (tabla[fd].nb) {
        int d = disponivel(fd);
        if (d == 0) { errno = EAGAIN; return -1; }
    }
    endereco_rede_t de;
    memset(&de, 0, sizeof de);
    int nfd = aceitar_conexao(fd, &de);
    if (nfd < 0) return falha_s(nfd);
    if (nfd < SOCK_MAX) {
        memset(&tabla[nfd], 0, sizeof tabla[nfd]);
        tabla[nfd].usado = 1;
        tabla[nfd].tipo = SOCK_TCP;
    }
    llenar_dir(a, n, de.ip, de.porta);
    return nfd;
}

int accept4(int fd, struct sockaddr *a, socklen_t *n, int flags)
{
    if (flags & ~(SOCK_NONBLOCK | SOCK_CLOEXEC)) { errno = EINVAL; return -1; }
    int r = accept(fd, a, n);
    if (r < 0) return -1;
    if (flags & SOCK_NONBLOCK) {
        if (r < SOCK_MAX) tabla[r].nb = 1;
        descritor_op(r, DESC_FIXAR_FL, DESC_FL_NAO_BLOQUEAR);
    }
    if (flags & SOCK_CLOEXEC) descritor_op(r, DESC_FIXAR_FD, DESC_FD_FECHAR_EXEC);
    return r;
}

/* ---------------------------------------------------------------- parejas locales (D648) */

int socketpair(int dominio, int tipo, int protocolo, int fds[2])
{
    if (dominio != AF_UNIX) { errno = dominio == AF_INET ? EOPNOTSUPP : EAFNOSUPPORT; return -1; }
    if ((tipo & ~(SOCK_NONBLOCK | SOCK_CLOEXEC)) != SOCK_STREAM || protocolo != 0) { errno = EPROTONOSUPPORT; return -1; }
    int r = par_op(PAR_CRIAR, (unsigned)fds, ((tipo & SOCK_CLOEXEC) ? PAR_FECHAR_EXEC : 0) | ((tipo & SOCK_NONBLOCK) ? PAR_NAO_BLOQUEAR : 0));
    if (r < 0) return falha_s(r);
    __sock_olvidar(fds[0]);
    __sock_olvidar(fds[1]);
    return 0;
}

static int par_erro(int r)
{
    if (r == ERRO_NAO_SUPORTADO) { errno = EOPNOTSUPP; return -1; }
    return falha_s(r);
}

/* Manda todo (como un socket bloqueante) o lo que quepa sin esperar. Los descriptores, con el primer trozo. */
static ssize_t par_enviar(int fd, const void *buf, size_t n, int flags, const int *fds, unsigned nfds)
{
    if (flags & ~(MSG_DONTWAIT | MSG_NOSIGNAL)) { errno = EOPNOTSUPP; return -1; }
    size_t hecho = 0;
    do {
        par_mensagem_t m;
        memset(&m, 0, sizeof m);
        m.dados = (unsigned)buf + hecho;
        m.tamanho = (unsigned)(n - hecho);
        m.fds = (unsigned)fds;
        m.nfds = hecho ? 0 : nfds;
        m.flags = ((flags & MSG_DONTWAIT) ? PAR_NAO_BLOQUEAR : 0) | ((flags & MSG_NOSIGNAL) ? PAR_SEM_SINAL : 0);
        int r = par_op(PAR_ENVIAR, (unsigned)fd, (unsigned)&m);
        if (r < 0) return hecho ? (ssize_t)hecho : par_erro(r);
        hecho += (size_t)r;
        if (r == 0) break;
    } while (hecho < n);
    return (ssize_t)hecho;
}

/* Una lectura: lo que haya, hasta n. *nfds: sitio en fds; vuelve con los que llegaron. */
static ssize_t par_recibir(int fd, void *buf, size_t n, int flags, int *fds, unsigned *nfds, int *cortado)
{
    par_mensagem_t m;
    memset(&m, 0, sizeof m);
    m.dados = (unsigned)buf;
    m.tamanho = (unsigned)n;
    m.fds = (unsigned)fds;
    m.nfds = nfds ? *nfds : 0;
    m.flags = ((flags & MSG_DONTWAIT) ? PAR_NAO_BLOQUEAR : 0) | ((flags & MSG_PEEK) ? PAR_ESPIAR : 0) |
              ((flags & MSG_CMSG_CLOEXEC) ? PAR_FECHAR_EXEC : 0);
    int r = par_op(PAR_RECEBER, (unsigned)fd, (unsigned)&m);
    if (r < 0) return par_erro(r);
    for (unsigned i = 0; i < m.nfds; i++) __sock_olvidar(fds[i]);
    if (nfds) *nfds = m.nfds;
    if (cortado) *cortado = (m.saida & PAR_SAIDA_CORTADO) != 0;
    return r;
}

static ssize_t par_recv(int fd, void *buf, size_t n, int flags)
{
    if (flags & ~(MSG_DONTWAIT | MSG_PEEK | MSG_WAITALL | MSG_NOSIGNAL)) { errno = EOPNOTSUPP; return -1; }
    size_t hecho = 0;
    do {
        ssize_t r = par_recibir(fd, (char *)buf + hecho, n - hecho, flags, NULL, NULL, NULL);
        if (r < 0) return hecho ? (ssize_t)hecho : -1;
        hecho += (size_t)r;
        if (r == 0) break;
    } while (hecho < n && (flags & (MSG_WAITALL | MSG_PEEK | MSG_DONTWAIT)) == MSG_WAITALL);
    return (ssize_t)hecho;
}

/* MSG_PEEK en TCP y UDP (D648): el kernel mira sin sacar. */
static ssize_t espiar(int fd, void *buf, size_t n, int flags)
{
    par_mensagem_t m = { (unsigned)buf, (unsigned)n, 0, 0, PAR_ESPIAR, 0 };
    if (tabla[fd].nb || (flags & MSG_DONTWAIT)) m.flags |= PAR_NAO_BLOQUEAR;
    int r = par_op(PAR_RECEBER, (unsigned)fd, (unsigned)&m);
    if (r == ERRO_PIPE_QUEBRADO) return 0;
    if (r == ERRO_CONEXAO_CAIU) { errno = ECONNRESET; return -1; }
    return r < 0 ? falha_s(r) : r;
}

int connect(int fd, const struct sockaddr *a, socklen_t n)
{
    if (!es_socket(fd)) { errno = ENOTSOCK; return -1; }
    if (es_par(fd)) { errno = EISCONN; return -1; }
    if (!a || n < sizeof(struct sockaddr_in)) { errno = EINVAL; return -1; }
    const struct sockaddr_in *s = (const struct sockaddr_in *)a;
    int r = conectar(fd, ntohl(s->sin_addr.s_addr), ntohs(s->sin_port));
    if (r == ERRO_EM_CURSO) { errno = EINPROGRESS; return -1; }   /* D401: no bloqueante */
    if (r == ERRO_JA_EM_CURSO) { errno = EALREADY; return -1; }
    if (r < 0) {
        if (r == ERRO_RECUSADA) errno = ECONNREFUSED;
        else if (r == ERRO_INALCANCAVEL || r == ERRO_SEM_REDE) errno = ENETUNREACH;
        else return falha_s(r);
        return -1;
    }
    return 0;
}

ssize_t send(int fd, const void *buf, size_t n, int flags)
{
    if (!es_socket(fd)) { errno = ENOTSOCK; return -1; }
    if (es_par(fd)) return par_enviar(fd, buf, n, flags, NULL, 0);
    if (flags & MSG_OOB) { errno = EOPNOTSUPP; return -1; }
    if (n == 0) return 0;
    if (tabla[fd].nb) tempo_limite(fd, 10);
    int r = escrever(fd, buf, (unsigned)n);
    if (tabla[fd].nb) tempo_limite(fd, 0);
    if (r == ERRO_TEMPO && tabla[fd].nb) { errno = EAGAIN; return -1; }
    if (r == ERRO_PIPE_QUEBRADO) { errno = EPIPE; return -1; }
    return r < 0 ? falha_s(r) : r;
}

ssize_t recv(int fd, void *buf, size_t n, int flags)
{
    if (!es_socket(fd)) { errno = ENOTSOCK; return -1; }
    if (es_par(fd)) return par_recv(fd, buf, n, flags);
    if (flags & MSG_OOB) { errno = EOPNOTSUPP; return -1; }
    if (flags & MSG_PEEK) return espiar(fd, buf, n, flags);   /* D648: antes se leía de verdad */
    if (tabla[fd].nb || (flags & MSG_DONTWAIT)) {
        int d = disponivel(fd);
        if (d == ERRO_PIPE_QUEBRADO) return 0;     /* el otro lado cerró: fin */
        if (d <= 0) { errno = EAGAIN; return -1; }
        if ((size_t)d < n) n = (size_t)d;
    }
    int r = ler(fd, buf, (unsigned)n);
    if (r == ERRO_PIPE_QUEBRADO) return 0;
    if (r == ERRO_CONEXAO_CAIU) { errno = ECONNRESET; return -1; }
    return r < 0 ? falha_s(r) : r;
}

ssize_t sendto(int fd, const void *buf, size_t n, int flags, const struct sockaddr *a, socklen_t an)
{
    if (!es_socket(fd)) { errno = ENOTSOCK; return -1; }
    if (es_par(fd) && a) { errno = EISCONN; return -1; }
    if (!a || an < sizeof(struct sockaddr_in)) return send(fd, buf, n, flags);
    const struct sockaddr_in *s = (const struct sockaddr_in *)a;
    int r = enviar_para(fd, buf, (unsigned)n, ntohl(s->sin_addr.s_addr), ntohs(s->sin_port));
    return r < 0 ? falha_s(r) : r;
}

ssize_t recvfrom(int fd, void *buf, size_t n, int flags, struct sockaddr *a, socklen_t *an)
{
    if (!es_socket(fd)) { errno = ENOTSOCK; return -1; }
    if (es_par(fd)) {
        ssize_t r = par_recv(fd, buf, n, flags);
        if (r >= 0 && an) *an = 0;
        return r;
    }
    if (flags & MSG_OOB) { errno = EOPNOTSUPP; return -1; }
    if (flags & MSG_PEEK) {   /* sin decir de quién es el datagrama: para eso hay que leerlo */
        if (a && tabla[fd].tipo != SOCK_TCP) { errno = EOPNOTSUPP; return -1; }
        if (an) *an = 0;
        return espiar(fd, buf, n, flags);
    }
    if (tabla[fd].nb || (flags & MSG_DONTWAIT)) {
        int d = disponivel(fd);
        if (d <= 0 && d != ERRO_PIPE_QUEBRADO) { errno = EAGAIN; return -1; }
    }
    endereco_rede_t de;
    memset(&de, 0, sizeof de);
    int r = receber_de(fd, buf, (unsigned)n, &de);
    if (r < 0) return falha_s(r);
    llenar_dir(a, an, de.ip, de.porta);
    return r;
}

/* ---------------------------------------------------------------- sendmsg y recvmsg (D648) */

static ssize_t iov_total(const struct msghdr *m)
{
    size_t t = 0;
    if (m->msg_iovlen > IOV_MAX) { errno = EMSGSIZE; return -1; }
    for (size_t i = 0; i < m->msg_iovlen; i++) {
        if (m->msg_iov[i].iov_len > SSIZE_MAX - t) { errno = EINVAL; return -1; }
        t += m->msg_iov[i].iov_len;
    }
    return (ssize_t)t;
}

/* Los descriptores de los SCM_RIGHTS de un mensaje. Cualquier otra cosa auxiliar no existe aquí: EINVAL. */
static int juntar_fds(const struct msghdr *m, int *fds)
{
    int n = 0;
    if (!m->msg_control || m->msg_controllen == 0) return 0;
    const unsigned char *fim = (const unsigned char *)m->msg_control + m->msg_controllen;
    for (struct cmsghdr *c = CMSG_FIRSTHDR(m); c; c = CMSG_NXTHDR(m, c)) {
        if (c->cmsg_len < CMSG_LEN(0) || c->cmsg_len > (size_t)(fim - (unsigned char *)c) ||
            c->cmsg_level != SOL_SOCKET || c->cmsg_type != SCM_RIGHTS) { errno = EINVAL; return -1; }
        size_t k = (c->cmsg_len - CMSG_LEN(0)) / sizeof(int);
        if (k > (size_t)(PAR_FDS_MAX - n)) { errno = EINVAL; return -1; }
        memcpy(fds + n, CMSG_DATA(c), k * sizeof(int));
        n += (int)k;
    }
    return n;
}

#define MSG_PILHA 1024   /* los mensajes pequeños se juntan en la pila; los demás, con malloc */

ssize_t sendmsg(int fd, const struct msghdr *m, int flags)
{
    int fds[PAR_FDS_MAX];
    if (!es_socket(fd)) { errno = ENOTSOCK; return -1; }
    ssize_t total = iov_total(m);
    if (total < 0) return -1;
    int nfds = juntar_fds(m, fds);
    if (nfds < 0) return -1;
    if (nfds && !es_par(fd)) { errno = EOPNOTSUPP; return -1; }
    if (es_par(fd) && m->msg_name) { errno = EISCONN; return -1; }
    char pila[MSG_PILHA], *b = pila;
    const void *dados;
    if (m->msg_iovlen == 1) dados = m->msg_iov[0].iov_base;
    else {
        if ((size_t)total > sizeof pila && !(b = malloc((size_t)total))) { errno = ENOMEM; return -1; }
        size_t p = 0;
        for (size_t i = 0; i < m->msg_iovlen; i++) { memcpy(b + p, m->msg_iov[i].iov_base, m->msg_iov[i].iov_len); p += m->msg_iov[i].iov_len; }
        dados = b;
    }
    ssize_t r = es_par(fd) ? par_enviar(fd, dados, (size_t)total, flags, fds, (unsigned)nfds)
                           : sendto(fd, dados, (size_t)total, flags, m->msg_name, m->msg_namelen);
    if (b != pila) { int e = errno; free(b); errno = e; }
    return r;
}

ssize_t recvmsg(int fd, struct msghdr *m, int flags)
{
    if (!es_socket(fd)) { errno = ENOTSOCK; return -1; }
    ssize_t total = iov_total(m);
    if (total < 0) return -1;
    int fds[PAR_FDS_MAX], cortado = 0;
    unsigned cabem = 0;
    if (es_par(fd)) {
        if (flags & ~(MSG_DONTWAIT | MSG_PEEK | MSG_CMSG_CLOEXEC | MSG_NOSIGNAL)) { errno = EOPNOTSUPP; return -1; }
        if (m->msg_control && m->msg_controllen > CMSG_LEN(0)) {
            size_t k = (m->msg_controllen - CMSG_LEN(0)) / sizeof(int);
            cabem = k > PAR_FDS_MAX ? PAR_FDS_MAX : (unsigned)k;
        }
        if (total > (ssize_t)(64 * 1024)) total = 64 * 1024;   /* en camino nunca hay tanto */
    }
    char pila[MSG_PILHA], *b = pila;
    void *destino = pila;
    if (m->msg_iovlen == 1) destino = m->msg_iov[0].iov_base;
    else if ((size_t)total > sizeof pila) {
        destino = b = malloc((size_t)total);
        if (!b) { errno = ENOMEM; return -1; }
    }
    ssize_t r;
    if (es_par(fd)) {
        r = par_recibir(fd, destino, (size_t)total, flags, fds, &cabem, &cortado);
        if (r >= 0) m->msg_namelen = 0;
    } else {
        r = recvfrom(fd, destino, (size_t)total, flags, m->msg_name, m->msg_name ? &m->msg_namelen : NULL);
    }
    if (r >= 0) {
        if (m->msg_iovlen != 1) {
            size_t p = 0;
            for (size_t i = 0; i < m->msg_iovlen && p < (size_t)r; i++) {
                size_t k = m->msg_iov[i].iov_len < (size_t)r - p ? m->msg_iov[i].iov_len : (size_t)r - p;
                memcpy(m->msg_iov[i].iov_base, (char *)destino + p, k);
                p += k;
            }
        }
        m->msg_flags = cortado ? MSG_CTRUNC : 0;
        if (cabem) {
            struct cmsghdr *c = m->msg_control;
            c->cmsg_len = CMSG_LEN(cabem * sizeof(int));
            c->cmsg_level = SOL_SOCKET;
            c->cmsg_type = SCM_RIGHTS;
            memcpy(CMSG_DATA(c), fds, cabem * sizeof(int));
            m->msg_controllen = CMSG_LEN(cabem * sizeof(int));
        } else m->msg_controllen = 0;
    }
    if (b != pila) { int e = errno; free(b); errno = e; }
    return r;
}

static void sin_nombre(struct sockaddr *a, socklen_t *n)   /* los extremos de una pareja no tienen dirección */
{
    sa_family_t f = AF_UNIX;
    if (a && n) { memcpy(a, &f, *n < sizeof f ? *n : sizeof f); *n = sizeof f; }
}

int getsockname(int fd, struct sockaddr *a, socklen_t *n)
{
    if (!es_socket(fd)) { errno = ENOTSOCK; return -1; }
    if (es_par(fd)) { sin_nombre(a, n); return 0; }
    enderecos_socket_t e;
    memset(&e, 0, sizeof e);
    int r = opcao_socket(fd, OPC_ENDERECOS, (unsigned)&e);
    if (r < 0) { e.ip_local = 0; e.porta_local = tabla[fd].porta; }
    llenar_dir(a, n, e.ip_local, e.porta_local ? e.porta_local : tabla[fd].porta);
    return 0;
}

int getpeername(int fd, struct sockaddr *a, socklen_t *n)
{
    if (!es_socket(fd)) { errno = ENOTSOCK; return -1; }
    if (es_par(fd)) { sin_nombre(a, n); return 0; }
    enderecos_socket_t e;
    memset(&e, 0, sizeof e);
    int r = opcao_socket(fd, OPC_ENDERECOS, (unsigned)&e);
    if (r < 0 || !e.porta_remota) { errno = ENOTCONN; return -1; }
    llenar_dir(a, n, e.ip_remoto, e.porta_remota);
    return 0;
}

int setsockopt(int fd, int nivel, int opcion, const void *v, socklen_t n)
{
    (void)v; (void)n;
    if (!es_socket(fd)) { errno = ENOTSOCK; return -1; }
    /* D648: multidifusión, TTL e IPv6 no existen: mejor un error que un grupo al que nunca se entra. IP_TOS y las de
     * SOL_SOCKET y TCP son pistas, o es lo que ya se hace: se aceptan, como siempre. */
    if (nivel == IPPROTO_IPV6 || (nivel == IPPROTO_IP && opcion != IP_TOS)) { errno = ENOPROTOOPT; return -1; }
    return 0;
}

int getsockopt(int fd, int nivel, int opcion, void *v, socklen_t *n)
{
    if (!es_socket(fd)) { errno = ENOTSOCK; return -1; }
    if (nivel == SOL_SOCKET && opcion == SO_TYPE && v && n && *n >= sizeof(int)) {
        *(int *)v = tabla[fd].tipo == SOCK_UDP ? SOCK_DGRAM : SOCK_STREAM;
        *n = sizeof(int);
        return 0;
    }
    if (!es_par(fd) && nivel == SOL_SOCKET && opcion == SO_ERROR && v && n && *n >= sizeof(int)) {
        /* D401: el resultado de un connect no bloqueante. */
        int r = opcao_socket(fd, OPC_ERRO_CONEXAO, 0);
        *(int *)v = r == 1 ? EINPROGRESS : r == ERRO_RECUSADA ? ECONNREFUSED :
                    (r == ERRO_INALCANCAVEL || r == ERRO_SEM_REDE) ? ENETUNREACH : r < 0 ? __ns_errno_de(r) : 0;
        *n = sizeof(int);
        return 0;
    }
    if (v && n && *n >= sizeof(int)) { *(int *)v = 0; *n = sizeof(int); }
    return 0;
}

int shutdown(int fd, int como)
{
    if (!es_socket(fd)) { errno = ENOTSOCK; return -1; }
    if (es_par(fd)) {
        int r = par_op(PAR_DESLIGAR, (unsigned)fd, (unsigned)como);   /* SHUT_* = 0, 1, 2 */
        return r < 0 ? falha_s(r) : 0;
    }
    if (como == SHUT_WR || como == SHUT_RDWR) opcao_socket(fd, OPC_FECHAR_ENVIO, 0);
    return 0;
}

/* select() está en sinais.c, sobre poll (D401). */

/* ---------------------------------------------------------------- nombres */

struct hostent *gethostbyname(const char *nome)
{
    static struct hostent h;
    static char *lista[2];
    static unsigned char ip[4];
    static char *alias[1];
    uint32_t v;
    if (!nome || resolver(nome, &v) != 0) return NULL;
    ip[0] = (unsigned char)(v >> 24); ip[1] = (unsigned char)(v >> 16); ip[2] = (unsigned char)(v >> 8); ip[3] = (unsigned char)v;
    lista[0] = (char *)ip; lista[1] = NULL; alias[0] = NULL;
    h.h_name = (char *)nome; h.h_aliases = alias; h.h_addrtype = AF_INET; h.h_length = 4; h.h_addr_list = lista;
    return &h;
}

/* Sin DNS inverso en el SaguiOS: siempre «no encontrado». */
struct hostent *gethostbyaddr(const void *dir, socklen_t n, int tipo) { (void)dir; (void)n; (void)tipo; return NULL; }

char *inet_ntoa(struct in_addr a)
{
    static char b[16];
    ip_para_texto(ntohl(a.s_addr), b);
    return b;
}

const char *gai_strerror(int erro)
{
    switch (erro) {
    case EAI_NONAME: return "nombre o servicio desconocido";
    case EAI_SERVICE: return "servicio no admitido";
    case EAI_MEMORY: return "sin memoria";
    case EAI_FAMILY: return "familia de direcciones no admitida";
    default: return "error al resolver el nombre";
    }
}

int getaddrinfo(const char *nome, const char *servico, const struct addrinfo *pistas, struct addrinfo **res)
{
    uint32_t ip = 0;
    int puerto = 0;
    int tipo = pistas ? pistas->ai_socktype : 0;
    int flags = pistas ? pistas->ai_flags : 0;
    if (pistas && pistas->ai_family != AF_UNSPEC && pistas->ai_family != AF_INET) return EAI_NONAME;
    if (servico && *servico) {
        char *fin;
        puerto = (int)strtol(servico, &fin, 10);
        if (*fin) return EAI_SERVICE;
    }
    if (!nome) ip = (flags & AI_PASSIVE) ? 0 : 0x7f000001;
    else if (!strcmp(nome, "localhost")) ip = 0x7f000001;
    else if (!texto_para_ip(nome, &ip)) {
        if ((flags & AI_NUMERICHOST) || resolver(nome, &ip) != 0) return EAI_NONAME;
    }
    int tipos[2], nt = 0;
    if (tipo == 0 || tipo == SOCK_STREAM) tipos[nt++] = SOCK_STREAM;
    if (tipo == 0 || tipo == SOCK_DGRAM) tipos[nt++] = SOCK_DGRAM;
    struct addrinfo *primero = NULL, **ult = &primero;
    for (int i = 0; i < nt; i++) {
        struct addrinfo *ai = calloc(1, sizeof *ai + sizeof(struct sockaddr_in));
        if (!ai) { freeaddrinfo(primero); return EAI_MEMORY; }
        struct sockaddr_in *s = (struct sockaddr_in *)(ai + 1);
        s->sin_family = AF_INET;
        s->sin_port = htons((uint16_t)puerto);
        s->sin_addr.s_addr = htonl(ip);
        ai->ai_family = AF_INET;
        ai->ai_socktype = tipos[i];
        ai->ai_protocol = tipos[i] == SOCK_STREAM ? IPPROTO_TCP : IPPROTO_UDP;
        ai->ai_addrlen = sizeof *s;
        ai->ai_addr = (struct sockaddr *)s;
        *ult = ai;
        ult = &ai->ai_next;
    }
    *res = primero;
    return 0;
}

void freeaddrinfo(struct addrinfo *r)
{
    while (r) { struct addrinfo *s = r->ai_next; free(r->ai_canonname); free(r); r = s; }
}

int getnameinfo(const struct sockaddr *a, socklen_t an, char *host, socklen_t hl, char *serv, socklen_t sl, int flags)
{
    (void)flags;
    if (!a || an < sizeof(struct sockaddr_in) || a->sa_family != AF_INET) return EAI_NONAME;
    const struct sockaddr_in *s = (const struct sockaddr_in *)a;
    if (host && hl) {
        char b[16];
        ip_para_texto(ntohl(s->sin_addr.s_addr), b);
        snprintf(host, hl, "%s", b);
    }
    if (serv && sl) snprintf(serv, sl, "%u", (unsigned)ntohs(s->sin_port));
    return 0;
}

/* fchmod: el SaguiOS no cambia permisos por descriptor (D374, Freeciv); se dice que va bien. */
int fchmod(int fd, mode_t modo) { (void)fd; (void)modo; return 0; }
