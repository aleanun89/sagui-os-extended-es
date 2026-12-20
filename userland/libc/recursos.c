/* recursos.c - getrusage, times, prioridades y sitio en los volúmenes (D648).
 *
 * Las cuentas son las del kernel (SIS_USO, kernel/nucleo/uso.c); antes getrusage daba el tiempo real como si fuera de
 * CPU y la estructura tenía tres campos. Ver sys/resource.h para la compatibilidad de los binarios viejos. */
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/resource.h>
#include <sys/statfs.h>
#include <sys/statvfs.h>
#include <sys/times.h>
#include "sagui.h"

static int falha(int r)
{
    errno = __ns_errno_de(r);
    return -1;
}

static void tiempo(struct timeval *t, unsigned ms)
{
    t->tv_sec = (time_t)(ms / 1000);
    t->tv_usec = (suseconds_t)(ms % 1000) * 1000;
}

int getrusage(int quem, struct rusage *r)
{
    uso_recursos_t u;
    if (!r) { errno = EFAULT; return -1; }
    if (quem != RUSAGE_SELF && quem != RUSAGE_CHILDREN && quem != RUSAGE_THREAD) { errno = EINVAL; return -1; }
    int e = uso_recursos(quem, &u);   /* RUSAGE_* son los mismos números que USO_* */
    if (e < 0) return falha(e);
    memset(r, 0, sizeof *r);
    tiempo(&r->ru_utime, u.usuario_ms);
    tiempo(&r->ru_stime, u.sistema_ms);
    r->ru_maxrss = (long)u.residente_max_kb;
    r->ru_minflt = (long)u.faltas_menores;
    r->ru_majflt = (long)u.faltas_maiores;
    r->ru_inblock = (long)u.setores_lidos;
    r->ru_oublock = (long)u.setores_escritos;
    r->ru_nvcsw = (long)u.trocas_voluntarias;
    r->ru_nivcsw = (long)u.trocas_involuntarias;
    return 0;
}

/* El símbolo de siempre, para los programas dinámicos compilados antes de la D648: solo los 20 bytes de entonces. */
struct rusage_d210 { struct timeval ru_utime, ru_stime; long ru_maxrss; };
int __getrusage_d210(int quem, struct rusage_d210 *r) __asm__("getrusage");
int __getrusage_d210(int quem, struct rusage_d210 *r)
{
    struct rusage n;
    if (!r) { errno = EFAULT; return -1; }
    if (getrusage(quem, &n) < 0) return -1;
    r->ru_utime = n.ru_utime;
    r->ru_stime = n.ru_stime;
    r->ru_maxrss = n.ru_maxrss;
    return 0;
}

clock_t times(struct tms *t)
{
    if (t) {
        uso_recursos_t eu, filhos;
        int e = uso_recursos(USO_PROCESSO, &eu);
        if (e >= 0) e = uso_recursos(USO_FILHOS, &filhos);
        if (e < 0) return falha(e);
        t->tms_utime = (clock_t)(eu.usuario_ms / 10);
        t->tms_stime = (clock_t)(eu.sistema_ms / 10);
        t->tms_cutime = (clock_t)(filhos.usuario_ms / 10);
        t->tms_cstime = (clock_t)(filhos.sistema_ms / 10);
    }
    struct timespec a;
    clock_gettime(CLOCK_MONOTONIC, &a);
    return (clock_t)(((unsigned long long)a.tv_sec * 100 + (unsigned long)a.tv_nsec / 10000000u) & 0x7FFFFFFF);
}

/* ---- prioridades: el nice del planificador (D174), que solo cuenta con el planificador «prioridad» ---- */

/* Los pid a los que se refiere (que, quem). Devuelve cuántos, o -1 con errno. */
#define PROCESSOS_MAX 64
static int escogidos(int que, unsigned quem, int *pids)
{
    if (que == PRIO_PROCESS) { pids[0] = quem ? (int)quem : getpid(); return 1; }
    if (que != PRIO_PGRP && que != PRIO_USER) { errno = EINVAL; return -1; }
    static info_processo_t v[PROCESSOS_MAX];
    static mutex_t cerrojo = MUTEX_INICIAL;
    int k = 0;
    mutex_tomar(&cerrojo);
    int n = info_sistema(INFO_PROCESSOS, v, PROCESSOS_MAX);
    int grupo = quem ? (int)quem : sinal_op(SINOP_GRUPO, 0, 0, 0);
    int uid = quem ? (int)quem : usuario_op(USU_DE_PID, getpid(), 0) & 0xFFFF;
    for (int i = 0; i < n; i++) {
        if (!v[i].usuario || v[i].pid <= 0) continue;
        if (que == PRIO_PGRP) {
            if (sinal_op(SINOP_GRUPO, (unsigned)v[i].pid, 0, 0) != grupo) continue;
        } else {
            int u = usuario_op(USU_DE_PID, v[i].pid, 0);
            if (u < 0 || (u & 0xFFFF) != uid) continue;
        }
        pids[k++] = v[i].pid;
    }
    mutex_largar(&cerrojo);
    if (n < 0) return falha(n);
    if (!k) { errno = ESRCH; return -1; }
    return k;
}

int getpriority(int que, unsigned quem)
{
    int pids[PROCESSOS_MAX], n = escogidos(que, quem, pids), mejor = PRIO_MAX, e = ERRO_SEM_PROCESSO;
    if (n < 0) return -1;
    for (int i = 0; i < n; i++) {
        info_planificacion_t v;
        int r = planificacion_info(pids[i], &v);
        if (r < 0) { e = r; continue; }
        if (v.nice < mejor) mejor = v.nice;
    }
    if (mejor == PRIO_MAX) return falha(e);
    return mejor;   /* -1 también es un valor: como dice POSIX, hay que mirar errno */
}

int setpriority(int que, unsigned quem, int prio)
{
    int pids[PROCESSOS_MAX], n = escogidos(que, quem, pids), bien = 0, e = 0;
    if (n < 0) return -1;
    if (prio < PRIO_MIN) prio = PRIO_MIN;
    if (prio > PRIO_MAX - 1) prio = PRIO_MAX - 1;
    for (int i = 0; i < n; i++) {
        int r = prioridade_processo(pids[i], prio);
        if (r < 0) e = r; else bien++;
    }
    if (e == ERRO_ACESSO) { errno = prio < 0 ? EACCES : EPERM; return -1; }
    return bien ? 0 : falha(e);
}

int nice(int suma)
{
    int antes = errno;
    errno = 0;
    int n = getpriority(PRIO_PROCESS, 0);
    if (n == -1 && errno) return -1;
    n += suma < -40 ? -40 : suma > 40 ? 40 : suma;
    if (setpriority(PRIO_PROCESS, 0, n) < 0) { if (errno == EACCES) errno = EPERM; return -1; }
    errno = antes;
    return getpriority(PRIO_PROCESS, 0);
}

/* ---- el sitio de un volumen ---- */

#define MONTAGENS_MAX 32
int statvfs(const char *caminho, struct statvfs *s)
{
    char abs[PATH_MAX];
    info_montagem_t v[MONTAGENS_MAX];
    if (access(caminho, F_OK) < 0) return -1;
    if (!realpath(caminho, abs)) return -1;
    int n = info_sistema(INFO_MONTAGENS, v, MONTAGENS_MAX), cual = -1;
    size_t mejor = 0;
    for (int i = 0; i < n; i++) {
        size_t l = strlen(v[i].ponto);
        if (l < 2 || l <= mejor || strncmp(abs, v[i].ponto, l) != 0 || (abs[l] && abs[l] != '/')) continue;
        mejor = l;
        cual = i;
    }
    unsigned total, livre;
    memset(s, 0, sizeof *s);
    if (cual >= 0) {
        total = v[cual].total_kb;
        livre = v[cual].livre_kb;
        if (v[cual].opcoes & MONTAR_SO_LEITURA) s->f_flag |= ST_RDONLY;
    } else {   /* el árbol de la RAM: lo que quede de memoria */
        info_memoria_t m;
        int r = info_sistema(INFO_MEMORIA, &m, sizeof m);
        if (r < 0) return falha(r);
        total = m.gerida_kb;
        livre = m.livre_kb;
    }
    s->f_bsize = s->f_frsize = 4096;
    s->f_blocks = total / 4;
    s->f_bfree = s->f_bavail = livre / 4;
    s->f_flag |= ST_NOSUID;
    s->f_namemax = NAME_MAX;
    return 0;
}

/* Por descriptor solo se sabe la ruta de las carpetas (ABRIR_PASTA). */
static int ruta_de(int fd, char *saida, unsigned max)
{
    int r = descritor_caminho(fd, saida, max);
    if (r == ERRO_NAO_E_PASTA) { errno = ENOTSUP; return -1; }
    return r < 0 ? falha(r) : 0;
}

int fstatvfs(int fd, struct statvfs *s)
{
    char c[PATH_MAX];
    return ruta_de(fd, c, sizeof c) < 0 ? -1 : statvfs(c, s);
}

static int para_statfs(int r, const struct statvfs *v, struct statfs *s)
{
    if (r < 0) return -1;
    memset(s, 0, sizeof *s);
    s->f_bsize = (long)v->f_bsize;
    s->f_frsize = (long)v->f_frsize;
    s->f_blocks = v->f_blocks;
    s->f_bfree = v->f_bfree;
    s->f_bavail = v->f_bavail;
    s->f_namelen = (long)v->f_namemax;
    return 0;
}

int statfs(const char *caminho, struct statfs *s) { struct statvfs v; return para_statfs(statvfs(caminho, &v), &v, s); }
int fstatfs(int fd, struct statfs *s) { struct statvfs v; return para_statfs(fstatvfs(fd, &v), &v, s); }
