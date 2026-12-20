/* netdb.h - resolución de nombres (D230, D374).
 *
 * Parte de la libc común (userland/libc, D210). Las funciones están en sockets.c (D374), sobre el resolvedor del
 * kernel: solo IPv4 y sin DNS inverso. */
#ifndef SAGUI_NETDB_H
#define SAGUI_NETDB_H

#include <sys/socket.h>
#include <netinet/in.h>

struct hostent {
    char  *h_name;
    char **h_aliases;
    int    h_addrtype;
    int    h_length;
    char **h_addr_list;
};
#define h_addr h_addr_list[0]

struct addrinfo {
    int    ai_flags;
    int    ai_family;
    int    ai_socktype;
    int    ai_protocol;
    socklen_t ai_addrlen;
    struct sockaddr *ai_addr;
    char  *ai_canonname;
    struct addrinfo *ai_next;
};
#define AI_PASSIVE     0x01
#define AI_CANONNAME   0x02
#define AI_NUMERICHOST 0x04
#define AI_NUMERICSERV 0x400
#define AI_V4MAPPED    0x08
#define AI_ALL         0x10
#define AI_ADDRCONFIG  0x20
#define NI_NUMERICHOST 1
#define NI_NUMERICSERV 2
#define NI_NOFQDN      4
#define NI_NAMEREQD    8
#define NI_DGRAM       16
#define NI_MAXHOST 1025
#define NI_MAXSERV 32
#define EAI_BADFLAGS   (-1)
#define EAI_NONAME     (-2)
#define EAI_AGAIN      (-3)
#define EAI_FAIL       (-4)
#define EAI_FAMILY     (-6)
#define EAI_SOCKTYPE   (-7)
#define EAI_SERVICE    (-8)
#define EAI_MEMORY     (-10)
#define EAI_SYSTEM     (-11)
#define EAI_OVERFLOW   (-12)

struct hostent *gethostbyname(const char *nome);
struct hostent *gethostbyaddr(const void *dir, socklen_t n, int tipo);
int  getaddrinfo(const char *nome, const char *servico, const struct addrinfo *pistas, struct addrinfo **res);
void freeaddrinfo(struct addrinfo *res);
const char *gai_strerror(int erro);
int  getnameinfo(const struct sockaddr *a, socklen_t an, char *host, socklen_t hl, char *serv, socklen_t sl, int flags);
#endif
