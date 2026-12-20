/* rede_info.c - las interfaces de red del kernel como las pide POSIX: if_nametoindex y getifaddrs (D648). */
#include <errno.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <stdlib.h>
#include <string.h>
#include "sagui.h"

#define INTERFACES_MAX 16

const struct in6_addr in6addr_any = IN6ADDR_ANY_INIT;
const struct in6_addr in6addr_loopback = IN6ADDR_LOOPBACK_INIT;

/* La lista del kernel, en memoria que suelta quien llama. Son 3 KB por interfaz: fuera de la pila. */
static int leer(info_rede_t **v)
{
    *v = malloc(INTERFACES_MAX * sizeof **v);
    if (!*v) { errno = ENOMEM; return -1; }
    int n = info_sistema(INFO_INTERFACES, *v, INTERFACES_MAX);
    if (n < 0) { free(*v); errno = __ns_errno_de(n); return -1; }
    return n;
}

unsigned if_nametoindex(const char *nome)
{
    info_rede_t *v;
    unsigned r = 0;
    int n = leer(&v);
    if (n < 0) return 0;
    for (int i = 0; i < n && !r; i++)
        if (strncmp(v[i].nome, nome, sizeof v[i].nome) == 0) r = (unsigned)i + 1;
    free(v);
    if (!r) errno = ENODEV;
    return r;
}

char *if_indextoname(unsigned indice, char *nome)
{
    info_rede_t *v;
    int n = leer(&v);
    if (n < 0) return NULL;
    char *r = NULL;
    if (indice >= 1 && indice <= (unsigned)n) {
        strlcpy(nome, v[indice - 1].nome, sizeof v->nome + 1 < IF_NAMESIZE ? sizeof v->nome + 1 : IF_NAMESIZE);
        r = nome;
    }
    free(v);
    if (!r) errno = ENXIO;
    return r;
}

/* Una entrada con todo lo suyo detrás: freeifaddrs solo suelta bloques. */
typedef struct {
    struct ifaddrs a;
    struct sockaddr_in dir, mascara, difusion;
    char nome[IF_NAMESIZE];
} entrada_t;

static struct sockaddr *poner(struct sockaddr_in *s, unsigned ip)
{
    s->sin_family = AF_INET;
    s->sin_addr.s_addr = htonl(ip);
    return (struct sockaddr *)s;
}

int getifaddrs(struct ifaddrs **lista)
{
    info_rede_t *v;
    struct ifaddrs *primero = NULL, **ult = &primero;
    int n = leer(&v);
    if (n < 0) return -1;
    for (int i = 0; i < n; i++) {
        entrada_t *e = calloc(1, sizeof *e);
        if (!e) { free(v); freeifaddrs(primero); errno = ENOMEM; return -1; }
        memcpy(e->nome, v[i].nome, sizeof v[i].nome);   /* 8 bytes; el resto, a cero */
        e->a.ifa_name = e->nome;
        if (v[i].ativa && !v[i].desativada) e->a.ifa_flags |= IFF_UP;
        if (v[i].loopback) e->a.ifa_flags |= IFF_LOOPBACK | IFF_RUNNING;
        else if (v[i].cabo) e->a.ifa_flags |= IFF_RUNNING;
        if (!v[i].loopback) e->a.ifa_flags |= IFF_BROADCAST;
        if (v[i].ip) {
            e->a.ifa_addr = poner(&e->dir, v[i].ip);
            e->a.ifa_netmask = poner(&e->mascara, v[i].mascara);
            if (!v[i].loopback) e->a.ifa_broadaddr = poner(&e->difusion, v[i].ip | ~v[i].mascara);
        }
        *ult = &e->a;
        ult = &e->a.ifa_next;
    }
    free(v);
    *lista = primero;
    return 0;
}

void freeifaddrs(struct ifaddrs *lista)
{
    while (lista) { struct ifaddrs *s = lista->ifa_next; free(lista); lista = s; }
}
