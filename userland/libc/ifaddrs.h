/* ifaddrs.h - la lista de interfaces con sus direcciones (D648).
 *
 * Parte de la libc común (userland/libc, D210). Una entrada por interfaz, de INFO_INTERFACES; solo IPv4. Las que aún
 * no tienen dirección salen con ifa_addr a NULL, como permite Linux. Funciones en rede_info.c. */
#ifndef SAGUI_IFADDRS_H
#define SAGUI_IFADDRS_H
#include <sys/socket.h>
struct ifaddrs {
    struct ifaddrs  *ifa_next;
    char            *ifa_name;
    unsigned int     ifa_flags;      /* IFF_* de <net/if.h> */
    struct sockaddr *ifa_addr;
    struct sockaddr *ifa_netmask;
    union {
        struct sockaddr *ifu_broadaddr;
        struct sockaddr *ifu_dstaddr;
    } ifa_ifu;
    void            *ifa_data;       /* siempre NULL */
};
#define ifa_broadaddr ifa_ifu.ifu_broadaddr
#define ifa_dstaddr   ifa_ifu.ifu_dstaddr
int  getifaddrs(struct ifaddrs **lista);
void freeifaddrs(struct ifaddrs *lista);
#endif
