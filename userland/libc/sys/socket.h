/* sys/socket.h - sockets BSD (D184, D374; mensajes y parejas locales, D648).
 *
 * Parte de la libc común (userland/libc, D210; nació con NetSurf, D184)
 * sobre la libsagui; las funciones están en los .c de userland/libc/. */
#ifndef NS_SYS_SOCKET_H
#define NS_SYS_SOCKET_H

#include <sys/types.h>
#include <sys/uio.h>
typedef unsigned int socklen_t;
typedef unsigned short sa_family_t;
#define AF_UNSPEC 0
/* AF_UNIX: solo parejas sin nombre, con socketpair() (D648); socket(AF_UNIX, ...) da EAFNOSUPPORT. */
#define AF_UNIX   1
#define AF_LOCAL  AF_UNIX
#define AF_INET   2
#define AF_INET6 10
#define PF_UNSPEC AF_UNSPEC
#define PF_UNIX   AF_UNIX
#define PF_LOCAL  AF_UNIX
#define PF_INET  AF_INET
#define PF_INET6 AF_INET6
#define SOCK_STREAM 1
#define SOCK_DGRAM  2
#define SOCK_SEQPACKET 5   /* no existe en el SaguiOS: EPROTONOSUPPORT */
#define SOCK_NONBLOCK 04000
#define SOCK_CLOEXEC  02000000
#define SOL_SOCKET  1
#define SO_REUSEADDR 2
#define SO_TYPE      3
#define SO_ERROR     4
#define SO_BROADCAST 6
#define SO_SNDBUF    7
#define SO_RCVBUF    8
#define SO_KEEPALIVE 9
#define SO_LINGER    13
#define SO_RCVTIMEO  20
#define SO_SNDTIMEO  21
#define SOMAXCONN    128
#define MSG_OOB      1         /* EOPNOTSUPP */
#define MSG_PEEK     2         /* solo en las parejas locales; en TCP y UDP, EOPNOTSUPP */
#define MSG_CTRUNC   8         /* recvmsg: llegaron descriptores que no cabían (se cerraron) */
#define MSG_TRUNC    0x20      /* nunca sale: el kernel no dice si cortó un datagrama */
#define MSG_DONTWAIT 0x40
#define MSG_EOR      0x80
#define MSG_WAITALL  0x100     /* EOPNOTSUPP en recvmsg con descriptores */
#define MSG_NOSIGNAL 0x4000
#define MSG_CMSG_CLOEXEC 0x40000000
#define SHUT_RD   0
#define SHUT_WR   1
#define SHUT_RDWR 2
struct sockaddr {
    sa_family_t sa_family;
    char sa_data[14];
};
struct sockaddr_storage {
    sa_family_t ss_family;
    char __dados[126];
};
struct linger { int l_onoff, l_linger; };
/* D648: mensajes con varios trozos y datos auxiliares (la disposición de Linux i386). */
struct msghdr {
    void         *msg_name;
    socklen_t     msg_namelen;
    struct iovec *msg_iov;
    size_t        msg_iovlen;
    void         *msg_control;
    size_t        msg_controllen;
    int           msg_flags;
};
struct cmsghdr {
    size_t cmsg_len;       /* con la cabecera */
    int    cmsg_level;
    int    cmsg_type;
};
#define SCM_RIGHTS 1        /* int[]: descriptores, hasta 16 por mensaje (PAR_FDS_MAX) */
#define CMSG_ALIGN(n)  (((n) + sizeof(size_t) - 1) & ~(sizeof(size_t) - 1))
#define CMSG_SPACE(n)  (CMSG_ALIGN(n) + CMSG_ALIGN(sizeof(struct cmsghdr)))
#define CMSG_LEN(n)    (CMSG_ALIGN(sizeof(struct cmsghdr)) + (n))
#define CMSG_DATA(c)   ((unsigned char *)((struct cmsghdr *)(c) + 1))
#define CMSG_FIRSTHDR(m) ((size_t)(m)->msg_controllen >= sizeof(struct cmsghdr) ? (struct cmsghdr *)(m)->msg_control : (struct cmsghdr *)0)
#define CMSG_NXTHDR(m, c) __cmsg_seguinte((m), (c))
static __inline__ struct cmsghdr *__cmsg_seguinte(const struct msghdr *m, struct cmsghdr *c)
{
    unsigned char *fim = (unsigned char *)m->msg_control + m->msg_controllen;
    if (c->cmsg_len < sizeof *c || c->cmsg_len > (size_t)(fim - (unsigned char *)c)) return (struct cmsghdr *)0;
    if (CMSG_ALIGN(c->cmsg_len) + sizeof *c > (size_t)(fim - (unsigned char *)c)) return (struct cmsghdr *)0;
    return (struct cmsghdr *)((unsigned char *)c + CMSG_ALIGN(c->cmsg_len));
}
/* D374: BSD sockets sobre las llamadas de red del SaguiOS (libc/sockets.c): solo IPv4, TCP y UDP;
 * «no bloqueante» se emula con disponivel(). */
int socket(int dominio, int tipo, int protocolo);
int bind(int fd, const struct sockaddr *a, socklen_t n);
int listen(int fd, int fila);
int accept(int fd, struct sockaddr *a, socklen_t *n);
int connect(int fd, const struct sockaddr *a, socklen_t n);
ssize_t send(int fd, const void *buf, size_t n, int flags);
ssize_t recv(int fd, void *buf, size_t n, int flags);
ssize_t sendto(int fd, const void *buf, size_t n, int flags, const struct sockaddr *a, socklen_t an);
ssize_t recvfrom(int fd, void *buf, size_t n, int flags, struct sockaddr *a, socklen_t *an);
int getsockname(int fd, struct sockaddr *a, socklen_t *n);
int getpeername(int fd, struct sockaddr *a, socklen_t *n);
int setsockopt(int fd, int nivel, int opcion, const void *v, socklen_t n);
int getsockopt(int fd, int nivel, int opcion, void *v, socklen_t *n);
int shutdown(int fd, int como);
/* D648: accept4; socketpair (AF_UNIX, SOCK_STREAM) y sendmsg/recvmsg, con SCM_RIGHTS en las parejas. No se puede
 * pasar un extremo de una pareja por otra (EOPNOTSUPP): ver docs/decisoes.md. */
int accept4(int fd, struct sockaddr *a, socklen_t *n, int flags);
int socketpair(int dominio, int tipo, int protocolo, int fds[2]);
ssize_t sendmsg(int fd, const struct msghdr *m, int flags);
ssize_t recvmsg(int fd, struct msghdr *m, int flags);
#endif
