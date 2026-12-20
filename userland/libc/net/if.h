/* net/if.h - las interfaces de red, por nombre y por número (D648).
 *
 * Parte de la libc común (userland/libc, D210). El número es el puesto en la lista del kernel (INFO_INTERFACES) más
 * uno: vale mientras no se enchufe ni se quite una tarjeta. Funciones en rede_info.c. */
#ifndef SAGUI_NET_IF_H
#define SAGUI_NET_IF_H
#include <sys/types.h>
#include <sys/socket.h>
#define IF_NAMESIZE 16
#define IFNAMSIZ    IF_NAMESIZE
#define IFF_UP        0x1
#define IFF_BROADCAST 0x2
#define IFF_LOOPBACK  0x8
#define IFF_POINTOPOINT 0x10
#define IFF_RUNNING   0x40
#define IFF_MULTICAST 0x1000
unsigned if_nametoindex(const char *nome);
char *if_indextoname(unsigned indice, char *nome);
#endif
