/* SPDX-License-Identifier: GPL-3.0-or-later
 * libuv_sagui.c - lo que cada sistema da a la libuv que lleva CMake (D647): el «puerto» de la libuv al SaguiOS,
 * en el estilo de sus ficheros por sistema (haiku.c, qnx.c). Solo entra en el CMake que corre dentro del SaguiOS.
 *
 * Lo que no hay se contesta con UV_ENOSYS: CMake solo usa de la libuv los procesos (uv_spawn con tuberías), los
 * temporizadores, las señales (SIGCHLD) y la lectura de las tuberías.
 */
#include "uv.h"
#include "internal.h"

#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <sys/resource.h>
#include "sagui.h"

extern char **__argv_inicial;     /* inicio.asm: argv del programa */

void uv_loadavg(double avg[3]) {
  avg[0] = avg[1] = avg[2] = 0.0;
}

/* La ruta del ejecutable: argv[0] resuelto; si no tiene barra, se busca en el PATH como hace el shell. */
int uv_exepath(char *buffer, size_t *size) {
  char ruta[PATH_MAX];
  const char *a0;
  if (buffer == NULL || size == NULL || *size == 0)
    return UV_EINVAL;
  a0 = (__argv_inicial && __argv_inicial[0]) ? __argv_inicial[0] : "";
  ruta[0] = '\0';
  if (strchr(a0, '/') != NULL) {
    if (realpath(a0, ruta) == NULL)
      snprintf(ruta, sizeof ruta, "%s", a0);
  } else {
    const char *p = getenv("PATH");
    if (p == NULL || *p == '\0') p = "/bin:/apps/bin";
    while (*p) {
      const char *fin = strchr(p, ':');
      size_t n = fin ? (size_t)(fin - p) : strlen(p);
      char prueba[PATH_MAX];
      if (n > 0 && n + strlen(a0) + 2 < sizeof prueba) {
        memcpy(prueba, p, n);
        prueba[n] = '/';
        strcpy(prueba + n + 1, a0);
        if (access(prueba, X_OK) == 0) {
          if (realpath(prueba, ruta) == NULL)
            snprintf(ruta, sizeof ruta, "%s", prueba);
          break;
        }
      }
      if (fin == NULL) break;
      p = fin + 1;
    }
  }
  if (ruta[0] == '\0')
    return UV_ENOENT;
  snprintf(buffer, *size, "%s", ruta);
  *size = strlen(buffer);
  return 0;
}

/* La memoria, de info_sistema(INFO_MEMORIA). */
uint64_t uv_get_free_memory(void) {
  info_memoria_t m;
  return info_sistema(INFO_MEMORIA, &m, sizeof m) < 0 ? 0 : (uint64_t)m.livre_kb * 1024;
}

uint64_t uv_get_total_memory(void) {
  info_memoria_t m;
  return info_sistema(INFO_MEMORIA, &m, sizeof m) < 0 ? 0 : (uint64_t)m.gerida_kb * 1024;
}

uint64_t uv_get_constrained_memory(void) { return 0; }  /* sin límites por grupo: la libuv dice «0 = no hay» */

int uv_resident_set_memory(size_t *rss) {
  struct rusage r;   /* el máximo, como hace la libuv donde no hay otra cosa (uv_getrusage) */
  if (getrusage(RUSAGE_SELF, &r) != 0)
    return UV__ERR(errno);
  *rss = (size_t)r.ru_maxrss * 1024;
  return 0;
}

int uv_uptime(double *uptime) {
  struct timespec t;
  if (clock_gettime(CLOCK_MONOTONIC, &t) != 0)
    return UV__ERR(errno);
  *uptime = (double)t.tv_sec + (double)t.tv_nsec / 1e9;
  return 0;
}

int uv_cpu_info(uv_cpu_info_t **cpu_infos, int *count) {
  *cpu_infos = NULL;
  *count = 0;
  return UV_ENOSYS;
}

/* Las interfaces: getifaddrs de la libc (el bsd-ifaddrs.c de la libuv pide <net/if_dl.h>). */
int uv_interface_addresses(uv_interface_address_t **addresses, int *count) {
  struct ifaddrs *lista, *i;
  uv_interface_address_t *a;
  int n = 0;
  *addresses = NULL;
  *count = 0;
  if (getifaddrs(&lista) != 0)
    return UV__ERR(errno);
  for (i = lista; i != NULL; i = i->ifa_next)
    n += i->ifa_addr != NULL && (i->ifa_flags & IFF_UP) != 0;
  if (n == 0) {
    freeifaddrs(lista);
    return 0;
  }
  a = uv__calloc((size_t)n, sizeof *a);
  if (a == NULL) {
    freeifaddrs(lista);
    return UV_ENOMEM;
  }
  *addresses = a;
  for (i = lista; i != NULL; i = i->ifa_next) {
    if (i->ifa_addr == NULL || (i->ifa_flags & IFF_UP) == 0)
      continue;
    a->name = uv__strdup(i->ifa_name);
    if (i->ifa_addr->sa_family == AF_INET6)
      a->address.address6 = *(struct sockaddr_in6 *)i->ifa_addr;
    else
      a->address.address4 = *(struct sockaddr_in *)i->ifa_addr;
    if (i->ifa_netmask != NULL && i->ifa_netmask->sa_family == AF_INET6)
      a->netmask.netmask6 = *(struct sockaddr_in6 *)i->ifa_netmask;
    else if (i->ifa_netmask != NULL)
      a->netmask.netmask4 = *(struct sockaddr_in *)i->ifa_netmask;
    a->is_internal = (i->ifa_flags & IFF_LOOPBACK) != 0;
    a++;
    (*count)++;
  }
  freeifaddrs(lista);
  return 0;
}

void uv_free_interface_addresses(uv_interface_address_t *addresses, int count) {
  int i;
  for (i = 0; i < count; i++)
    uv__free(addresses[i].name);
  uv__free(addresses);
}

/* ---- lo que la libuv pide y la libc no tiene ---- */
/* uv_spawn con UV_PROCESS_SETUID o SETGID (CMake no los usa): la identidad del SaguiOS (D255), que solo root cambia. */
static int identidad(int uid, int gid) {
  int quien = usuario_op(USU_CONSULTAR, 0, 0);
  if (uid < 0) uid = quien & 0xFFFF;
  if (gid < 0) gid = (quien >> 16) & 0xFFFF;
  if (quien == (uid | gid << 16)) return 0;
  if (usuario_op(USU_FIJAR, uid, gid) < 0) { errno = EPERM; return -1; }
  return 0;
}

int setuid(uid_t uid) { return identidad((int)uid, -1); }
int setgid(gid_t gid) { return identidad(-1, (int)gid); }

/* No hay grupos adicionales: quitarlos todos ya está hecho; ponerlos, no se puede. */
int setgroups(size_t n, const gid_t *grupos) {
  (void)grupos;
  if (n == 0) return 0;
  errno = ENOSYS;
  return -1;
}

/* La libuv busca mkostemp con dlsym y, si no está, usa mkstemp. En un programa estático no hay dónde buscar. */
void *dlsym(void *biblioteca, const char *simbolo) { (void)biblioteca; (void)simbolo; return NULL; }
char *dlerror(void) { return (char *)"programa estatico: sin dlsym"; }
