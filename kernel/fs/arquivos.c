// SPDX-License-Identifier: GPL-3.0-only
/* arquivos.c - archivos abiertos y las llamadas de archivos y carpetas (H14).
 *
 * Cada proceso tiene una tabla de 16 descriptores; cada descriptor apunta
 * a un "archivo abierto", que guarda lo que es (un nodo del VFS, la terminal o
 * un extremo de pipe), el modo y la posición. Varios descriptores (de uno o de
 * varios procesos) pueden apuntar al mismo archivo abierto, después de un
 * duplicar o de un ejecutar; él cuenta las referencias y sólo se cierra de
 * verdad cuando la última desaparece. */
#include "permisos.h"
#include "abi.h"
#include "console.h"
#include "caminho.h"
#include "memoria.h"
#include "pipe.h"
#include "par.h"
#include "processo.h"
#include "sistema.h"
#include "terminal_es.h"
#include "texto.h"
#include "vfs.h"
#include "montagem.h"
#include "conf_sistema.h"
#include "tv.h"
#include "rede.h"
#include "aleatorio.h"
#include "audio.h"
#include "relogio.h"

enum { A_NO = 1, A_TERMINAL, A_PIPE_LER, A_PIPE_ESCREVER, A_MONTADO, A_TV_MESTRE, A_TV_ESCRAVO, A_SOCKET, A_ALEATORIO, A_AUDIO,
       A_PASTA, A_PAR };   /* D648: una carpeta abierta (fchdir, openat) y un extremo de una pareja de sockets */

typedef struct arquivo {
    int      tipo;
    int      modo;
    uint32_t pos;
    no_t    *no;
    pipe_t  *pipe;
    arq_montado_t *mnt;  /* archivo en un volumen montado (D040) */
    tv_t    *tv;         /* terminal virtual (D036) */
    socket_t *sock;      /* socket de red (D046) */
    struct fluxo *fluxo; /* flujo de audio (D088) */
    char    *criado;     /* D282: ruta, si esta apertura lo creó y aún no se escribió el principio */
    char    *caminho;    /* D341: la ruta con que se abrió (A_NO, A_MONTADO), para futimens; A_PASTA: la ruta como la
                          * ve el programa (D340), que se vuelve a resolver en cada uso (D648) */
    par_t   *par;        /* D648: A_PAR */
    int      lado;       /* D648: qué extremo de la pareja (0 o 1) */
    int      refs;
    bool     nao_bloquear;   /* D401: O_NONBLOCK (del fichero abierto, como en POSIX) */
} arquivo_t;

/* Un archivo de volumen montado sólo vale mientras la misma montura continúe. */
static bool mnt_vivo(arquivo_t *a) { return a->mnt && montagem_viva(a->mnt); }

/* Operaciones que cambian el volumen: rechazadas si está sólo para lectura. */
static bool so_leitura(montagem_t *m) { return (m->opcoes & MONTAR_SO_LEITURA) != 0; }

static arquivo_t *arquivo_novo(int tipo, int modo)
{
    arquivo_t *a = kcalloc(sizeof(arquivo_t));
    if (a) { a->tipo = tipo; a->modo = modo; a->refs = 1; }
    return a;
}

static void arquivo_soltar(arquivo_t *a)
{
    if (--a->refs > 0) return;
    if (a->tipo == A_NO) vfs_soltar(a->no);
    else if (a->tipo == A_MONTADO) { if (mnt_vivo(a)) a->mnt->m->fs->fechar(a->mnt->m->priv, a->mnt->dados); kfree(a->mnt); }
    else if (a->tipo == A_PIPE_LER) pipe_fechar_ponta(a->pipe, false);
    else if (a->tipo == A_PIPE_ESCREVER) pipe_fechar_ponta(a->pipe, true);
    else if (a->tipo == A_TV_MESTRE || a->tipo == A_TV_ESCRAVO) tv_fechar(a->tv, a->tipo == A_TV_MESTRE);
    else if (a->tipo == A_SOCKET) socket_fechar(a->sock);
    else if (a->tipo == A_AUDIO) audio_fluxo_fechar(a->fluxo);
    else if (a->tipo == A_PAR) par_fechar(a->par, a->lado);
    if (a->criado) kfree(a->criado);
    if (a->caminho) kfree(a->caminho);
    kfree(a);
}

void arquivos_segurar(arquivo_t *a) { a->refs++; }   /* D648: par.c */
void arquivos_soltar(arquivo_t *a) { arquivo_soltar(a); }

/* D282: un programa recién creado (compilado, copiado, descargado) se puede
 * ejecutar sin chmod: si lo primero que se escribe en un archivo que creó esta
 * misma apertura es la cabecera ELF, recibe la x donde tenga la r. Solo una
 * vez, y solo en lo creado aquí (nunca en un archivo que ya existía). */
static void talvez_executavel(arquivo_t *a, const uint8_t *buf, uint32_t n)
{
    if (!a->criado) return;
    char *c = a->criado;
    a->criado = NULL;
    if (a->pos == 0 && n >= 4 && buf[0] == 0x7F && buf[1] == 'E' && buf[2] == 'L' && buf[3] == 'F') {
        meta_t m;
        if (vfs_meta(c, &m) == 0 && m.com_donos)
            vfs_fixar_meta(c, -1, -1, m.modo | ((m.modo & 0444) >> 2));
    }
    kfree(c);
}

static char *copiar_caminho(const char *c)
{
    size_t n = txt_tamanho(c) + 1;
    char *x = kmalloc(n);
    if (x) memcpy(x, c, n);
    return x;
}

static int fd_livre(processo_t *p)
{
    for (int i = 0; i < MAX_ARQUIVOS; i++)
        if (!p->arquivos[i]) return i;
    return ERRO_LIMITE;
}

static arquivo_t *pegar(uint32_t fd)
{
    return fd < MAX_ARQUIVOS ? processo_recursos()->arquivos[fd] : NULL;
}

/* D341: la ruta con la que se abrió el archivo del descriptor "fd" (para fijar sus fechas). Si se
 * renombró después, es la de antes: futimens actúa sobre la ruta, no sobre el archivo. */
int arquivos_caminho(uint32_t fd, char *saida, size_t max)
{
    arquivo_t *a = pegar(fd);
    if (!a) return ERRO_DESCRITOR;
    if ((a->tipo != A_NO && a->tipo != A_MONTADO && a->tipo != A_PASTA) || !a->caminho) return ERRO_NAO_SUPORTADO;
    if (txt_tamanho(a->caminho) >= max) return ERRO_INVALIDO;
    txt_copia_n(saida, a->caminho, max);
    if (a->tipo == A_PASTA && (max < CAMINHO_MAX || !permisos_casa_traduzir(processo_recursos(), saida)))
        return ERRO_INVALIDO;   /* D648: guarda la ruta como la ve el programa */
    return 0;
}

/* D378 (fase 3, imagens.c): lo que necesita MEM_COMPARTIR de un descriptor: que sea un fichero
 * (del árbol en RAM o de un volumen montado) abierto para leer, su ruta, su tamaño y su fecha. */
int arquivos_imagem_info(uint32_t fd, char *caminho, size_t max, uint32_t *tamanho, uint32_t *modificado)
{
    arquivo_t *a = pegar(fd);
    if (!a) return ERRO_DESCRITOR;
    if ((a->tipo != A_NO && a->tipo != A_MONTADO) || !a->caminho) return ERRO_NAO_SUPORTADO;
    if (!(a->modo & ABRIR_LER)) return ERRO_ACESSO;
    if (a->tipo == A_MONTADO && !mnt_vivo(a)) return ERRO_NAO_EXISTE;
    if (txt_tamanho(a->caminho) >= max) return ERRO_INVALIDO;
    txt_copia_n(caminho, a->caminho, max);
    if (a->tipo == A_NO) {
        *tamanho = a->no->tamanho;
        *modificado = a->no->modificado;
    } else {
        *tamanho = a->mnt->tamanho;
        a->refs++;   /* puede leer el disco (dormir): como sis_ler */
        *modificado = vfs_data_modificacao(caminho);
        arquivo_soltar(a);
    }
    return 0;
}

/* D378 (fase 3): lee "n" bytes de "fd" desde "pos" a un búfer del KERNEL, sin mover la
 * posición del descriptor. Devuelve los bytes leídos o un error. */
int32_t arquivos_ler_em(uint32_t fd, uint32_t pos, void *buf, uint32_t n)
{
    arquivo_t *a = pegar(fd);
    if (!a) return ERRO_DESCRITOR;
    if ((a->tipo != A_NO && a->tipo != A_MONTADO) || !(a->modo & ABRIR_LER)) return ERRO_ACESSO;
    a->refs++;   /* D167: otro hilo puede cerrarlo mientras se duerme */
    int32_t r;
    if (a->tipo == A_NO) r = (int32_t)vfs_ler(a->no, pos, buf, n);
    else if (!mnt_vivo(a)) r = ERRO_NAO_EXISTE;
    else r = a->mnt->m->fs->ler(a->mnt->m->priv, a->mnt->dados, pos, buf, n);
    arquivo_soltar(a);
    return r;
}

/* Los flujos de audio son descriptores (D088): cerrar el programa, o el

 * descriptor, silencia el flujo. */
int arquivos_novo_audio(struct fluxo *f)
{
    int fd = fd_livre(processo_recursos());
    if (fd < 0) return fd;
    arquivo_t *a = arquivo_novo(A_AUDIO, ABRIR_ESCREVER);
    if (!a) return ERRO_SEM_MEMORIA;
    a->fluxo = f;
    processo_recursos()->arquivos[fd] = a;
    return fd;
}

struct fluxo *arquivos_fluxo(uint32_t fd)
{
    arquivo_t *a = pegar(fd);
    return a && a->tipo == A_AUDIO ? a->fluxo : NULL;
}

/* El hijo hereda sólo la entrada, la salida y la salida de errores (D010). El
 * primer programa, sin padre, recibe la terminal en las tres. */
void arquivos_herdar(processo_t *filho, processo_t *pai)
{
    if (!pai) {
        arquivo_t *t = arquivo_novo(A_TERMINAL, ABRIR_LER | ABRIR_ESCREVER);
        if (!t) return;
        t->refs = 3;
        for (int i = 0; i < 3; i++) filho->arquivos[i] = t;
        return;
    }
    for (int i = 0; i < 3; i++)
        if (pai->arquivos[i]) {
            filho->arquivos[i] = pai->arquivos[i];
            pai->arquivos[i]->refs++;
        }
}

/* D401/D477: el mapa de FD_CLOEXEC del líder, un bit por descriptor (con MAX_ARQUIVOS > 32 ya no cabe en un entero). */
static inline bool fe_ler(processo_t *l, int fd)
{
    return fd >= 0 && fd < MAX_ARQUIVOS && ((l->fd_fechar_exec[fd >> 5] >> (fd & 31)) & 1u);
}
static inline void fe_poner(processo_t *l, int fd, bool si)
{
    if (fd < 0 || fd >= MAX_ARQUIVOS) return;
    if (si) l->fd_fechar_exec[fd >> 5] |= 1u << (fd & 31);
    else l->fd_fechar_exec[fd >> 5] &= ~(1u << (fd & 31));
}
static inline void fe_limpar(processo_t *l)
{
    for (unsigned k = 0; k < sizeof l->fd_fechar_exec / sizeof l->fd_fechar_exec[0]; k++) l->fd_fechar_exec[k] = 0;
}

void arquivos_fechar_todos(processo_t *p)
{
    for (int i = 0; i < MAX_ARQUIVOS; i++)
        if (p->arquivos[i]) {
            arquivo_soltar(p->arquivos[i]);
            p->arquivos[i] = NULL;
        }
    fe_limpar(p);
}

/* D401 (fork): el hijo recibe todos los descriptores del padre (cada fichero abierto, una
 * referencia más: ficheros, tuberías, terminales, sockets, audio). */
void arquivos_herdar_todos(processo_t *filho, processo_t *pai)
{
    for (int i = 0; i < MAX_ARQUIVOS; i++) {
        arquivo_t *a = pai->arquivos[i];
        if (!a || a == (arquivo_t *)1) continue;
        a->refs++;
        filho->arquivos[i] = a;
    }
}

/* D401 (exec): se cierran los descriptores con FD_CLOEXEC. */
void arquivos_fechar_exec(processo_t *l)
{
    for (int i = 0; i < MAX_ARQUIVOS; i++)
        if (fe_ler(l, i) && l->arquivos[i]) {
            arquivo_t *a = l->arquivos[i];
            l->arquivos[i] = NULL;
            arquivo_soltar(a);
        }
    fe_limpar(l);
}

/* D401: la llamada que tendría que esperar (bloqueó y devolvió SIS_REPETIR) y el fichero es no
 * bloqueante: se deshace el bloqueo y vuelve con ERRO_TENTAR (EAGAIN). */
static int32_t sem_esperar(int32_t r)
{
    if (r != SIS_REPETIR) return r;
    processo_t *eu = processo_atual();
    eu->estado = P_EXECUTANDO;
    eu->espera = NULL;
    eu->acordar_em = 0;
    return ERRO_TENTAR;
}

/* Texto del programa -> ruta absoluta simplificada, como la ve el programa ("vista") y la real
 * ("saida"): D340, lo que una cuenta pide en /home va a su carpeta personal. "vista" puede ser NULL. */
static int caminho_do_usuario_v(uint32_t ptr, char *saida, char *vista)
{
    char bruto[CAMINHO_MAX];
    int r = usuario_texto((const char *)ptr, bruto, sizeof bruto);
    if (r < 0) return r;
    if (r == 0) return ERRO_INVALIDO;
    if (!caminho_resolver(processo_recursos()->pasta, bruto, saida, CAMINHO_MAX)) return ERRO_INVALIDO;
    if (vista) txt_copia_n(vista, saida, CAMINHO_MAX);
    if (!permisos_casa_traduzir(processo_recursos(), saida)) return ERRO_INVALIDO;
    return 0;
}

/* D648: ¿es "caminho" (ya real) una carpeta? 0, o el error. */
static int conferir_pasta(const char *caminho)
{
    const char *rel;
    montagem_t *m = montagem_de(caminho, &rel);
    if (m) {
        if (!*rel) return 0;
        info_arquivo_t inf;
        int r = m->fs->info(m->priv, rel, &inf);
        return r < 0 ? r : inf.tipo == TIPO_PASTA ? 0 : ERRO_NAO_E_PASTA;
    }
    no_t *x = vfs_achar(caminho);
    return !x ? ERRO_NAO_EXISTE : x->tipo == TIPO_PASTA ? 0 : ERRO_NAO_E_PASTA;
}

/* D648: abrir con ABRIR_PASTA. Como opendir, hace falta poder leerla. El descriptor guarda la ruta, no un nodo: si la
 * carpeta se borra o se renombra, usarlo da ERRO_NAO_EXISTE (los sistemas de ficheros montados no dan nodos). */
static int32_t abrir_pasta(const char *caminho, const char *vista)
{
    int r = permisos_acesso(caminho, PERM_LER);
    if (r < 0 || (r = conferir_pasta(caminho)) < 0) return r;
    int fd = fd_livre(processo_recursos());
    if (fd < 0) return fd;
    arquivo_t *a = arquivo_novo(A_PASTA, ABRIR_LER);
    if (!a) return ERRO_SEM_MEMORIA;
    a->caminho = copiar_caminho(vista);
    if (!a->caminho) { kfree(a); return ERRO_SEM_MEMORIA; }
    processo_recursos()->arquivos[fd] = a;
    return fd;
}

static int caminho_do_usuario(uint32_t ptr, char *saida) { return caminho_do_usuario_v(ptr, saida, NULL); }

int32_t sis_abrir(uint32_t ptr, uint32_t modo, uint32_t c, uint32_t d, uint32_t e)
{
    (void)c; (void)d; (void)e;
    char caminho[CAMINHO_MAX];
    int r;
    if (modo & ABRIR_PASTA) {   /* D648 */
        char vista[CAMINHO_MAX];
        if (modo & (ABRIR_ESCREVER | ABRIR_CRIAR | ABRIR_TRUNCAR | ABRIR_ACRESCENTAR)) return ERRO_INVALIDO;
        r = caminho_do_usuario_v(ptr, caminho, vista);
        return r < 0 ? r : abrir_pasta(caminho, vista);
    }
    r = caminho_do_usuario(ptr, caminho);
    if (r < 0) return r;
    if (!(modo & (ABRIR_LER | ABRIR_ESCREVER))) modo |= ABRIR_LER;
    if (modo & (ABRIR_CRIAR | ABRIR_TRUNCAR | ABRIR_ACRESCENTAR)) modo |= ABRIR_ESCREVER;
    int quer = (modo & ABRIR_LER ? PERM_LER : 0) | (modo & ABRIR_ESCREVER ? PERM_ESCREVER : 0);
    /* /dev/urandom y /dev/random (D061): el generador del kernel como archivo,
     * para scripts y programas portados. Los dos son lo mismo (no bloquean). */
    if (txt_compara(caminho, "/dev/urandom") == 0 || txt_compara(caminho, "/dev/random") == 0) {
        int fd = fd_livre(processo_recursos());
        if (fd < 0) return fd;
        arquivo_t *a = arquivo_novo(A_ALEATORIO, (int)modo & (ABRIR_LER | ABRIR_ESCREVER));
        if (!a) return ERRO_SEM_MEMORIA;
        processo_recursos()->arquivos[fd] = a;
        return fd;
    }
    /* D282: si existe, sus permisos; si no y se crea, escribir en su carpeta. */
    meta_t mt;
    bool existia = !permisos_root(processo_recursos()) ? vfs_meta(caminho, &mt) == 0 : true;
    r = existia || !(modo & ABRIR_CRIAR) ? permisos_acesso(caminho, quer) : permisos_criar(caminho);
    if (r < 0) return r;
    const char *rel;
    montagem_t *m = montagem_de(caminho, &rel);
    if (m) {
        if (!*rel) return ERRO_E_PASTA;
        if ((modo & ABRIR_ESCREVER) && so_leitura(m)) return ERRO_SO_LEITURA;
        if (fd_livre(processo_recursos()) < 0) return ERRO_LIMITE;   /* sin hueco, ni se crea ni se vacía nada */
        arquivo_t *a = arquivo_novo(A_MONTADO, (int)modo);
        arq_montado_t *f = kcalloc(sizeof(arq_montado_t) + m->fs->tam_arq);
        if (!a || !f) { if (a) kfree(a); if (f) kfree(f); return ERRO_SEM_MEMORIA; }
        f->m = m;
        f->geracao = m->geracao;
        r = m->fs->abrir(m->priv, rel, (int)modo, f->dados, &f->tamanho);
        if (r < 0) { kfree(a); kfree(f); return r; }
        a->mnt = f;
        /* D282: el ext2 dice 1 si lo creó (con el dueño de quien llama). Si no, y no
         * existía al comprobarlo, otro lo creó mientras tanto: sus permisos mandan. */
        if (r != 1 && !existia && permisos_acesso(caminho, quer) < 0) {
            m->fs->fechar(m->priv, f->dados);
            kfree(a); kfree(f);
            return ERRO_ACESSO;
        }
        if (r == 1 && m->fs->fixar_meta) a->criado = copiar_caminho(caminho);
        a->caminho = copiar_caminho(caminho);   /* D341: sin memoria, futimens no podrá */
        /* D675: el descriptor se elige aquí, sin nada que duerma hasta guardarlo. Elegido antes de abrir (que lee del
         * disco), dos hilos que abrían a la vez recibían el mismo y uno perdía su archivo. */
        int fd = fd_livre(processo_recursos());
        if (fd < 0) { arquivo_soltar(a); return fd; }
        processo_recursos()->arquivos[fd] = a;
        return fd;
    }
    no_t *x = vfs_achar(caminho);
    bool criou = false;
    if (!x) {
        if (!(modo & ABRIR_CRIAR)) return ERRO_NAO_EXISTE;
        r = vfs_criar(caminho, TIPO_ARQUIVO, &x);
        if (r < 0) return r;
        criou = true;
    }
    if (x->tipo == TIPO_PASTA) return ERRO_E_PASTA;
    int fd = fd_livre(processo_recursos());
    if (fd < 0) return fd;
    arquivo_t *a = arquivo_novo(A_NO, (int)modo);
    if (!a) return ERRO_SEM_MEMORIA;
    if (modo & ABRIR_TRUNCAR) vfs_truncar(x);
    if (criou) a->criado = copiar_caminho(caminho);
    a->caminho = copiar_caminho(caminho);
    a->no = x;
    vfs_segurar(x);
    processo_recursos()->arquivos[fd] = a;
    return fd;
}

static int32_t ler_de(arquivo_t *a, uint32_t buf, uint32_t n)
{
    switch (a->tipo) {
    case A_NO: {
        if (!(a->modo & ABRIR_LER)) return ERRO_ACESSO;
        uint32_t r = vfs_ler(a->no, a->pos, (void *)buf, n);
        a->pos += r;
        return (int32_t)r;
    }
    case A_MONTADO: {
        if (!(a->modo & ABRIR_LER)) return ERRO_ACESSO;
        if (!mnt_vivo(a)) return ERRO_NAO_EXISTE;   /* volumen desmontado o eliminado */
        int r = a->mnt->m->fs->ler(a->mnt->m->priv, a->mnt->dados, a->pos, (void *)buf, n);
        if (r > 0) a->pos += (uint32_t)r;
        return r;
    }
    case A_TERMINAL: {
        int32_t r = terminal_ler((char *)buf, n);
        console_mostrar();   /* el eco de lo escrito aparece ya */
        return r;
    }
    case A_PIPE_LER:  return pipe_ler(a->pipe, (char *)buf, n);
    case A_TV_MESTRE: return tv_mestre_ler(a->tv, (char *)buf, n);
    case A_TV_ESCRAVO: return tv_ler(a->tv, (char *)buf, n);
    case A_SOCKET:    return socket_ler(a->sock, (char *)buf, n);
    case A_PASTA:     return ERRO_E_PASTA;
    case A_PAR: {     /* D648: un read corriente descarta los descriptores que vengan con los datos, como en Linux */
        par_carga_t c;
        int32_t r = par_ler(a->par, a->lado, (void *)buf, n, false, &c);
        while (c.n) arquivo_soltar(c.v[--c.n]);
        return r;
    }
    case A_ALEATORIO:
        if (n > 65536) n = 65536;
        aleatorio_bytes((void *)buf, n);
        return (int32_t)n;
    default:          return ERRO_ACESSO;
    }
}

/* D167: leer y escribir pueden dormir dentro del kernel (un disco, cpu_espera
 * suelta el cerrojo general) y, mientras tanto, otro hilo del mismo proceso
 * puede cerrar el descriptor. La operación se queda con una referencia al
 * fichero hasta acabar, como el fget/fput de Linux. */
int32_t sis_ler(uint32_t fd, uint32_t buf, uint32_t n, uint32_t d, uint32_t e)
{
    (void)d; (void)e;
    arquivo_t *a = pegar(fd);
    if (!a) return ERRO_DESCRITOR;
    if (!usuario_ok((void *)buf, n, true)) return ERRO_ENDERECO;
    a->refs++;
    int32_t r = ler_de(a, buf, n);
    if (a->nao_bloquear) r = sem_esperar(r);   /* D401 */
    arquivo_soltar(a);
    return r;
}

/* D371 (P14): /root se guarda en SAGUI-CONF (16 MB), junto a las contraseñas y las claves. Lo que se escribe en
 * /root no puede dejarla con menos de RAIZ_RESERVA_KB libres: una contraseña nueva siempre tiene sitio. */
#define RAIZ_RESERVA_KB 4096u
static bool raiz_sem_sitio(const arquivo_t *a, uint32_t n)
{
    if (!a->caminho || txt_compara_n(a->caminho, CONF_RAIZ "/", sizeof CONF_RAIZ) != 0 || !a->mnt->m->fs->espaco) return false;
    uint32_t total, livre;
    a->mnt->m->fs->espaco(a->mnt->m->priv, &total, &livre);
    if (livre >= RAIZ_RESERVA_KB + n / 1024u + 1) return false;
    klog("[CONF] /root: sin sitio (quedan %u KB en SAGUI-CONF, reserva %u KB)\n", livre, RAIZ_RESERVA_KB);
    return true;
}

static int32_t escrever_em(arquivo_t *a, uint32_t buf, uint32_t n)
{
    switch (a->tipo) {
    case A_NO: {
        if (!(a->modo & ABRIR_ESCREVER)) return ERRO_ACESSO;
        if (a->modo & ABRIR_ACRESCENTAR) a->pos = a->no->tamanho;
        talvez_executavel(a, (const uint8_t *)buf, n);
        int r = vfs_escrever(a->no, a->pos, (const void *)buf, n);
        if (r > 0) a->pos += (uint32_t)r;
        return r;
    }
    case A_MONTADO: {
        if (!(a->modo & ABRIR_ESCREVER)) return ERRO_ACESSO;
        if (!mnt_vivo(a)) return ERRO_NAO_EXISTE;
        if (so_leitura(a->mnt->m)) return ERRO_SO_LEITURA;
        if (a->modo & ABRIR_ACRESCENTAR) a->pos = a->mnt->tamanho;
        if (raiz_sem_sitio(a, n)) return ERRO_LIMITE;
        talvez_executavel(a, (const uint8_t *)buf, n);
        int r = a->mnt->m->fs->escrever(a->mnt->m->priv, a->mnt->dados, a->pos, (const void *)buf, n, &a->mnt->tamanho);
        if (r > 0) a->pos += (uint32_t)r;
        return r;
    }
    case A_TERMINAL:      return terminal_escrever((const char *)buf, n);
    case A_PIPE_ESCREVER: return pipe_escrever(a->pipe, (const char *)buf, n);
    case A_TV_MESTRE:     return tv_mestre_escrever(a->tv, (const char *)buf, n);
    case A_TV_ESCRAVO:    return tv_escrever(a->tv, (const char *)buf, n);
    case A_PAR:           return par_escrever(a->par, a->lado, (const void *)buf, n, NULL, 0);   /* D648 */
    case A_SOCKET:        return socket_escrever(a->sock, (const char *)buf, n);
    case A_ALEATORIO:     aleatorio_misturar((const void *)buf, n); return (int32_t)n;   /* como en Linux: mezcla, no se fía */
    case A_AUDIO:         return audio_fluxo_escrever(a->fluxo, (const uint8_t *)buf, n, false);
    default:              return ERRO_ACESSO;
    }
}

int32_t sis_escrever(uint32_t fd, uint32_t buf, uint32_t n, uint32_t d, uint32_t e)
{
    (void)d; (void)e;
    arquivo_t *a = pegar(fd);
    if (!a) return ERRO_DESCRITOR;
    if (!usuario_ok((void *)buf, n, false)) return ERRO_ENDERECO;
    a->refs++;   /* D167: ver sis_ler */
    int32_t r = escrever_em(a, buf, n);
    if (a->nao_bloquear) r = sem_esperar(r);   /* D401 */
    /* D401: escribir en una tubería sin lector: SIGPIPE al hilo (ignorada si se lanzó con executar). */
    if (r == ERRO_PIPE_QUEBRADO && (a->tipo == A_PIPE_ESCREVER || a->tipo == A_PAR))
        sinais_enviar_hilo(processo_atual(), SINAL_PIPE, processo_recursos()->pid, processo_recursos()->uid, SINAL_SI_KERNEL);
    arquivo_soltar(a);
    return r;
}

int32_t sis_fechar(uint32_t fd, uint32_t b, uint32_t c, uint32_t d, uint32_t e)
{
    (void)b; (void)c; (void)d; (void)e;
    arquivo_t *a = pegar(fd);
    if (!a) return ERRO_DESCRITOR;
    processo_recursos()->arquivos[fd] = NULL;
    fe_poner(processo_recursos(), fd, false);   /* D401 */
    arquivo_soltar(a);
    return 0;
}

int32_t sis_posicionar(uint32_t fd, uint32_t desloc, uint32_t origem, uint32_t d, uint32_t e)
{
    (void)d; (void)e;
    arquivo_t *a = pegar(fd);
    if (!a) return ERRO_DESCRITOR;
    if (a->tipo != A_NO && a->tipo != A_MONTADO) return ERRO_ACESSO;
    uint32_t tam = a->tipo == A_NO ? a->no->tamanho : a->mnt->tamanho;
    /* D659: la posición es de 32 bits sin signo (los ficheros de 2 a 4 GB, como los modelos de la IA
     * local): la cuenta va en 64 bits y solo se rechaza lo que cae fuera de 0..4 GB-1. Una posición
     * de 2 GB o más se devuelve tal cual (negativa como int32): quien la use la compara con la que
     * esperaba como número sin signo (los ERRO_* son negativos pequeños, y ningún fichero llega a
     * los últimos 64 KB antes de 4 GB que podrían confundirse con ellos). */
    int64_t base = origem == POS_INICIO ? 0 : origem == POS_ATUAL ? (int64_t)a->pos :
                   origem == POS_FIM ? (int64_t)tam : -1;
    if (base < 0) return ERRO_INVALIDO;
    int64_t nova = base + (int64_t)(int32_t)desloc;
    if (nova < 0 || nova > 0xFFFEFFFFll) return ERRO_INVALIDO;
    a->pos = (uint32_t)nova;
    return (int32_t)(uint32_t)nova;
}

/* truncar(fd, tamanho) (D116): reduce el archivo (libera clusters/bloques) o lo
 * aumenta rellenando con ceros. No mueve la posición. */
int32_t sis_truncar(uint32_t fd, uint32_t tam, uint32_t c, uint32_t d, uint32_t e)
{
    (void)c; (void)d; (void)e;
    arquivo_t *a = pegar(fd);
    if (!a) return ERRO_DESCRITOR;
    if (!(a->modo & ABRIR_ESCREVER)) return ERRO_ACESSO;
    if (a->tipo == A_NO) return vfs_redimensionar(a->no, tam);
    if (a->tipo != A_MONTADO) return ERRO_ACESSO;
    if (!mnt_vivo(a)) return ERRO_NAO_EXISTE;
    if (so_leitura(a->mnt->m)) return ERRO_SO_LEITURA;
    if (tam == a->mnt->tamanho) return 0;
    int r = a->mnt->m->fs->truncar(a->mnt->m->priv, a->mnt->dados, tam);
    if (r < 0) return r;
    a->mnt->tamanho = tam;
    return 0;
}

/* sincronizar(fd) (D116): lo pendiente del archivo llega al disco. En la RAM no hay nada. */
int32_t sis_sincronizar(uint32_t fd, uint32_t b, uint32_t c, uint32_t d, uint32_t e)
{
    (void)b; (void)c; (void)d; (void)e;
    arquivo_t *a = pegar(fd);
    if (!a) return ERRO_DESCRITOR;
    if (a->tipo == A_NO) return 0;
    if (a->tipo == A_PASTA) {   /* D648: lo que hacen las bases de datos tras un rename(): que la entrada quede en el disco */
        char caminho[CAMINHO_MAX];
        const char *rel;
        txt_copia_n(caminho, a->caminho, sizeof caminho);
        if (!permisos_casa_traduzir(processo_recursos(), caminho)) return ERRO_INVALIDO;
        int r = conferir_pasta(caminho);
        if (r < 0) return r;
        montagem_t *m = montagem_de(caminho, &rel);
        return !m || so_leitura(m) || !m->fs->sincronizar ? 0 : m->fs->sincronizar(m->priv, NULL);
    }
    if (a->tipo != A_MONTADO) return ERRO_ACESSO;
    if (!mnt_vivo(a)) return ERRO_NAO_EXISTE;
    if (so_leitura(a->mnt->m) || !a->mnt->m->fs->sincronizar) return 0;
    return a->mnt->m->fs->sincronizar(a->mnt->m->priv, a->mnt->dados);
}

int32_t sis_info_arquivo(uint32_t ptr, uint32_t pinfo, uint32_t c, uint32_t d, uint32_t e)
{
    (void)c; (void)d; (void)e;
    char caminho[CAMINHO_MAX];
    int r = caminho_do_usuario(ptr, caminho);
    if (r < 0) return r;
    info_arquivo_t *info = (info_arquivo_t *)pinfo;
    if (!usuario_ok(info, sizeof *info, true)) return ERRO_ENDERECO;
    if ((r = permisos_acesso(caminho, 0)) < 0) return r;   /* D282: entrar en sus carpetas */
    const char *rel;
    montagem_t *m = montagem_de(caminho, &rel);
    if (m) {
        if (!*rel) { info->tipo = TIPO_PASTA; info->tamanho = 0; return 0; }
        return m->fs->info(m->priv, rel, info);
    }
    no_t *x = vfs_achar(caminho);
    if (!x) return ERRO_NAO_EXISTE;
    info->tipo = x->tipo;
    info->tamanho = x->tamanho;
    return 0;
}

/* SIS_DATAS_ARQUIVO (D080): fechas en UTC. En el árbol en RAM sólo existe la de
 * modificación; ext2 y FAT32 guardan las tres (el FAT32 en hora local, que el
 * fat32.c convierte). */
int32_t sis_datas_arquivo(uint32_t ptr, uint32_t pdatas, uint32_t c, uint32_t d, uint32_t e)
{
    (void)c; (void)d; (void)e;
    char caminho[CAMINHO_MAX];
    int r = caminho_do_usuario(ptr, caminho);
    if (r < 0) return r;
    datas_arquivo_t *v = (datas_arquivo_t *)pdatas;
    if (!usuario_ok(v, sizeof *v, true)) return ERRO_ENDERECO;
    datas_arquivo_t t = { 0, 0, 0 };
    if ((r = permisos_acesso(caminho, 0)) < 0) return r;   /* D282 */
    const char *rel;
    montagem_t *m = montagem_de(caminho, &rel);
    if (m) {
        if (*rel && m->fs->datas) {
            r = m->fs->datas(m->priv, rel, &t);
            if (r < 0) return r;
        }
    } else {
        no_t *x = vfs_achar(caminho);
        if (!x) return ERRO_NAO_EXISTE;
        t.modificado = x->modificado;
    }
    *v = t;
    return 0;
}

int32_t sis_criar_pasta(uint32_t ptr, uint32_t b, uint32_t c, uint32_t d, uint32_t e)
{
    (void)b; (void)c; (void)d; (void)e;
    char caminho[CAMINHO_MAX];
    int r = caminho_do_usuario(ptr, caminho);
    if (r < 0) return r;
    if ((r = permisos_criar(caminho)) < 0) return r;   /* D282 */
    const char *rel;
    montagem_t *m = montagem_de(caminho, &rel);
    if (m) return !*rel ? ERRO_JA_EXISTE : so_leitura(m) ? ERRO_SO_LEITURA : m->fs->criar_pasta(m->priv, rel);
    return vfs_criar(caminho, TIPO_PASTA, NULL);
}

int32_t sis_remover_pasta(uint32_t ptr, uint32_t b, uint32_t c, uint32_t d, uint32_t e)
{
    (void)b; (void)c; (void)d; (void)e;
    char caminho[CAMINHO_MAX];
    int r = caminho_do_usuario(ptr, caminho);
    if (r < 0) return r;
    if ((r = permisos_remover(caminho)) < 0) return r;   /* D282 */
    /* No deja eliminar la carpeta en la que algún proceso está. */
    for (int i = 0; i < MAX_PROCESSOS; i++) {
        processo_t *p = processo_indice(i);
        if (p->estado != P_LIVRE && p->estado != P_ZUMBI && txt_compara(p->pasta, caminho) == 0)
            return ERRO_OCUPADO;
    }
    const char *rel;
    montagem_t *m = montagem_de(caminho, &rel);
    if (m) return !*rel ? ERRO_OCUPADO : so_leitura(m) ? ERRO_SO_LEITURA : m->fs->remover_pasta(m->priv, rel);
    return vfs_remover_pasta(caminho);
}

int32_t sis_apagar(uint32_t ptr, uint32_t b, uint32_t c, uint32_t d, uint32_t e)
{
    (void)b; (void)c; (void)d; (void)e;
    char caminho[CAMINHO_MAX];
    int r = caminho_do_usuario(ptr, caminho);
    if (r < 0) return r;
    if ((r = permisos_remover(caminho)) < 0) return r;   /* D282 */
    const char *rel;
    montagem_t *m = montagem_de(caminho, &rel);
    if (m) return !*rel ? ERRO_E_PASTA : so_leitura(m) ? ERRO_SO_LEITURA : m->fs->apagar(m->priv, rel);
    return vfs_apagar(caminho);
}

int32_t sis_listar(uint32_t ptr, uint32_t indice, uint32_t pent, uint32_t d, uint32_t e)
{
    (void)d; (void)e;
    char caminho[CAMINHO_MAX];
    int r = caminho_do_usuario(ptr, caminho);
    if (r < 0) return r;
    if (!usuario_ok((void *)pent, sizeof(entrada_pasta_t), true)) return ERRO_ENDERECO;
    if ((r = permisos_acesso(caminho, PERM_LER)) < 0) return r;   /* D282: leer la carpeta */
    const char *rel;
    montagem_t *m = montagem_de(caminho, &rel);
    if (m) return m->fs->listar(m->priv, rel, (int)indice, (entrada_pasta_t *)pent);
    return vfs_listar(caminho, (int)indice, (entrada_pasta_t *)pent);
}

/* Entra en la carpeta: "caminho" es la ruta real y "vista", como la ve el programa (D340). */
static int32_t entrar_pasta(const char *caminho, const char *vista)
{
    int r = permisos_acesso(caminho, PERM_EXECUTAR);   /* D282: entrar */
    if (r < 0 || (r = conferir_pasta(caminho)) < 0) return r;
    txt_copia_n(processo_recursos()->pasta, vista, sizeof processo_recursos()->pasta);
    return 0;
}

int32_t sis_mudar_pasta(uint32_t ptr, uint32_t b, uint32_t c, uint32_t d, uint32_t e)
{
    (void)b; (void)c; (void)d; (void)e;
    char caminho[CAMINHO_MAX], vista[CAMINHO_MAX];
    int r = caminho_do_usuario_v(ptr, caminho, vista);
    return r < 0 ? r : entrar_pasta(caminho, vista);
}

int32_t sis_pasta_atual(uint32_t buf, uint32_t n, uint32_t c, uint32_t d, uint32_t e)
{
    (void)c; (void)d; (void)e;
    uint32_t precisa = txt_tamanho(processo_recursos()->pasta) + 1;
    if (n < precisa) return ERRO_LIMITE;
    if (!usuario_ok((void *)buf, precisa, true)) return ERRO_ENDERECO;
    memcpy((void *)buf, processo_recursos()->pasta, precisa);
    return (int32_t)precisa - 1;
}

int32_t sis_renomear(uint32_t po, uint32_t pd, uint32_t c, uint32_t d, uint32_t e)
{
    (void)c; (void)d; (void)e;
    char origem[CAMINHO_MAX], destino[CAMINHO_MAX];
    int r = caminho_do_usuario(po, origem);
    if (r < 0) return r;
    r = caminho_do_usuario(pd, destino);
    if (r < 0) return r;
    /* D282: quitarlo de su carpeta (y si es pegajosa, ser su dueño) y ponerlo en la
     * otra: dentro de "destino" si es una carpeta, o en su lugar (reemplazándolo). */
    if ((r = permisos_remover(origem)) < 0) return r;
    meta_t mdest;
    if (vfs_meta(destino, &mdest) == 0 && mdest.tipo == TIPO_PASTA) {
        if ((r = permisos_acesso(destino, PERM_ESCREVER | PERM_EXECUTAR)) < 0) return r;
        /* "mv a carpeta" = "carpeta/a": si ya hay uno, se reemplaza (y puede ser un secreto). */
        char final[CAMINHO_MAX];
        const char *base = origem;
        for (const char *p = origem; *p; p++) if (*p == '/') base = p + 1;
        size_t n = txt_tamanho(destino);
        if (n + 1 + txt_tamanho(base) + 1 > sizeof final) return ERRO_INVALIDO;
        txt_copia_n(final, destino, sizeof final);
        if (n > 1) final[n++] = '/';
        txt_copia_n(final + n, base, sizeof final - n);
        r = vfs_meta(final, &mdest) == 0 ? permisos_remover(final) : permisos_ruta(final, PERM_ESCREVER);
    } else {
        r = vfs_meta(destino, &mdest) == 0 ? permisos_remover(destino) : permisos_criar(destino);
    }
    if (r < 0) return r;
    const char *ro, *rd;
    montagem_t *mo = montagem_de(origem, &ro), *md = montagem_de(destino, &rd);
    if (mo && mo == md) {
        if (!*ro) return ERRO_OCUPADO;
        return so_leitura(mo) ? ERRO_SO_LEITURA : mo->fs->renomear(mo->priv, ro, rd);
    }
    if (mo || md) return ERRO_ACESSO;   /* entre la RAM y un volumen, o entre dos: el mv copia y borra */
    if (montagem_abaixo(origem)) return ERRO_OCUPADO;   /* carpeta con un punto de montaje dentro */
    return vfs_renomear(origem, destino);
}

int32_t sis_pipe(uint32_t pfds, uint32_t b, uint32_t c, uint32_t d, uint32_t e)
{
    (void)b; (void)c; (void)d; (void)e;
    int *fds = (int *)pfds;
    if (!usuario_ok(fds, 2 * sizeof(int), true)) return ERRO_ENDERECO;
    int fl = fd_livre(processo_recursos());
    if (fl < 0) return fl;
    processo_recursos()->arquivos[fl] = (arquivo_t *)1;   /* reserva mientras busca el segundo */
    int fe = fd_livre(processo_recursos());
    processo_recursos()->arquivos[fl] = NULL;
    if (fe < 0) return fe;
    pipe_t *p = pipe_criar();
    arquivo_t *al = arquivo_novo(A_PIPE_LER, ABRIR_LER);
    arquivo_t *ae = arquivo_novo(A_PIPE_ESCREVER, ABRIR_ESCREVER);
    if (!p || !al || !ae) {
        if (p) kfree(p);
        if (al) kfree(al);
        if (ae) kfree(ae);
        return ERRO_SEM_MEMORIA;
    }
    al->pipe = ae->pipe = p;
    processo_recursos()->arquivos[fl] = al;
    processo_recursos()->arquivos[fe] = ae;
    fds[0] = fl;
    fds[1] = fe;
    return 0;
}

/* duplicar(antigo, novo): el descriptor "novo" pasa a apuntar al mismo
 * archivo abierto que "antigo" (cerrando lo que había en él). Así es como el
 * shell conecta la salida de un programa a un archivo o a un pipe. */
int32_t sis_duplicar(uint32_t antigo, uint32_t novo, uint32_t c, uint32_t d, uint32_t e)
{
    (void)c; (void)d; (void)e;
    arquivo_t *a = pegar(antigo);
    if (!a || novo >= MAX_ARQUIVOS) return ERRO_DESCRITOR;
    if (antigo == novo) return (int32_t)novo;
    a->refs++;
    arquivo_t *antes = processo_recursos()->arquivos[novo];
    processo_recursos()->arquivos[novo] = a;
    fe_poner(processo_recursos(), novo, false);   /* D401: como dup2 */
    if (antes) arquivo_soltar(antes);   /* D675: después, que soltar puede dormir (escribe en el disco) y lo vería otro hilo */
    return (int32_t)novo;
}

/* disponivel(fd): cuánto se puede leer de un pipe sin bloquear. La Terminal en
 * ventana usa esto para mirar la salida del shell y los eventos de la ventana en
 * el mismo bucle, sin quedarse atrapada en ninguno de los dos. */
int32_t sis_disponivel(uint32_t fd, uint32_t b, uint32_t c, uint32_t d, uint32_t e)
{
    (void)b; (void)c; (void)d; (void)e;
    arquivo_t *a = pegar(fd);
    if (!a) return ERRO_DESCRITOR;
    if (a->tipo == A_TV_MESTRE) return tv_mestre_disponivel(a->tv);
    if (a->tipo == A_TV_ESCRAVO) return tv_escravo_disponivel(a->tv);   /* D317 */
    if (a->tipo == A_TERMINAL) return terminal_disponivel();            /* D317 */
    if (a->tipo == A_SOCKET) return socket_disponivel(a->sock);
    if (a->tipo == A_PAR) return par_disponivel(a->par, a->lado);       /* D648 */
    if (a->tipo != A_PIPE_LER) return ERRO_INVALIDO;
    if (a->pipe->qtd) return (int32_t)a->pipe->qtd;
    return a->pipe->escritores ? 0 : ERRO_PIPE_QUEBRADO;
}

int32_t sis_modo_terminal(uint32_t modo, uint32_t b, uint32_t c, uint32_t d, uint32_t e)
{
    (void)b; (void)c; (void)d; (void)e;
    if (modo != TERM_LINHA && modo != TERM_BRUTO) return ERRO_INVALIDO;
    arquivo_t *t = pegar(0);
    if (t && t->tipo == A_TV_ESCRAVO) tv_modo(t->tv, (int)modo);
    else terminal_modo((int)modo);
    return 0;
}

/* D627: tamaño de la terminal virtual (ioctl TIOCGWINSZ/TIOCSWINSZ de la libc). Leer vale desde cualquier extremo;
 * fijar, también (el Terminal y el sshd tienen el maestro). Sobre otra cosa (la consola del kernel), ERRO_INVALIDO. */
int32_t sis_tv_tamanho(uint32_t op, uint32_t fd, uint32_t lin, uint32_t col, uint32_t e)
{
    (void)e;
    arquivo_t *a = pegar(fd);
    if (!a) return ERRO_DESCRITOR;
    if (a->tipo != A_TV_MESTRE && a->tipo != A_TV_ESCRAVO) return ERRO_INVALIDO;
    if (op == TV_TAM_FIJAR) {
        if (lin == 0 || col == 0 || lin > 1000 || col > 1000) return ERRO_INVALIDO;
        tv_tamanho(a->tv, lin, col);
        return 0;
    }
    if (op != TV_TAM_LER) return ERRO_INVALIDO;
    return (int32_t)(((uint32_t)a->tv->lin << 16) | a->tv->col);
}

int32_t sis_limpar_tela(uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e)
{
    (void)a; (void)b; (void)c; (void)d; (void)e;
    arquivo_t *t = pegar(1);
    if (t && t->tipo == A_TV_ESCRAVO) tv_limpar(t->tv);
    else terminal_limpar();
    return 0;
}

/* abrir_tv(fds): crea un terminal virtual; fds[0] es el maestro (quien dibuja
 * lee la salida y escribe las teclas), fds[1] el esclavo (pasa a ser la entrada y las
 * salidas de los programas). Ver D036. */
int32_t sis_abrir_tv(uint32_t pfds, uint32_t b, uint32_t c, uint32_t d, uint32_t e)
{
    (void)b; (void)c; (void)d; (void)e;
    int *fds = (int *)pfds;
    if (!usuario_ok(fds, 2 * sizeof(int), true)) return ERRO_ENDERECO;
    int fm = fd_livre(processo_recursos());
    if (fm < 0) return fm;
    processo_recursos()->arquivos[fm] = (arquivo_t *)1;   /* reserva mientras busca el segundo */
    int fe = fd_livre(processo_recursos());
    processo_recursos()->arquivos[fm] = NULL;
    if (fe < 0) return fe;
    tv_t *t = tv_criar();
    arquivo_t *am = arquivo_novo(A_TV_MESTRE, ABRIR_LER | ABRIR_ESCREVER);
    arquivo_t *ae = arquivo_novo(A_TV_ESCRAVO, ABRIR_LER | ABRIR_ESCREVER);
    if (!t || !am || !ae) {
        if (t) { tv_fechar(t, true); tv_fechar(t, false); }
        if (am) kfree(am);
        if (ae) kfree(ae);
        return ERRO_SEM_MEMORIA;
    }
    am->tv = ae->tv = t;
    processo_recursos()->arquivos[fm] = am;
    processo_recursos()->arquivos[fe] = ae;
    fds[0] = fm;
    fds[1] = fe;
    return 0;
}

/* primeiro_plano(grupo): el shell avisa qué grupo de procesos está en
 * primer plano en el terminal de su entrada 0; el Ctrl+C termina todos los
 * procesos de ese grupo (D037). 0 = ninguno. Devuelve el grupo anterior, para
 * que un shell dentro de otro pueda restaurarlo. En el terminal del kernel no tiene
 * efecto (allí el Ctrl+C sólo descarta la línea). */
int32_t sis_primeiro_plano(uint32_t pid, uint32_t b, uint32_t c, uint32_t d, uint32_t e)
{
    (void)b; (void)c; (void)d; (void)e;
    arquivo_t *t = pegar(0);
    if (!t || t->tipo != A_TV_ESCRAVO) return 0;
    int antes = t->tv->primeiro_plano;
    t->tv->primeiro_plano = (int)pid;
    return antes;
}

/* interrupcoes(): cuántos Ctrl+C ya recibió el terminal de la entrada 0. El shell
 * compara antes y después para abandonar un bucle que ejecuta él mismo (D037). */
int32_t sis_interrupcoes(uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e)
{
    (void)a; (void)b; (void)c; (void)d; (void)e;
    arquivo_t *t = pegar(0);
    if (!t || t->tipo != A_TV_ESCRAVO) return 0;
    return (int32_t)(t->tv->interrupcoes & 0x7FFFFFFF);
}

/* tipo_descritor(fd): lo que hay detrás de un descriptor. El shell lo usa para
 * saber si la entrada es una terminal (modo interactivo, edición de la línea). */
int32_t sis_tipo_descritor(uint32_t fd, uint32_t b, uint32_t c, uint32_t d, uint32_t e)
{
    (void)b; (void)c; (void)d; (void)e;
    arquivo_t *a = pegar(fd);
    if (!a) return ERRO_DESCRITOR;
    switch (a->tipo) {
    case A_TERMINAL: case A_TV_ESCRAVO: return TIPO_TERMINAL;
    case A_PIPE_LER: case A_PIPE_ESCREVER: case A_TV_MESTRE: return TIPO_PIPE;
    case A_PAR: return TIPO_PIPE;       /* D648: como una tubería de ida y vuelta; DESC_TIPO_SOCKET lo distingue */
    case A_PASTA: return TIPO_PASTA;
    default: return TIPO_ARQUIVO;
    }
}

/* Un descriptor nuevo para un socket de red (D046). */
int arquivos_novo_socket(socket_t *s)
{
    int fd = fd_livre(processo_recursos());
    if (fd < 0) return fd;
    arquivo_t *a = arquivo_novo(A_SOCKET, ABRIR_LER | ABRIR_ESCREVER);
    if (!a) return ERRO_SEM_MEMORIA;
    a->sock = s;
    processo_recursos()->arquivos[fd] = a;
    return fd;
}

socket_t *arquivos_socket(uint32_t fd)
{
    arquivo_t *a = pegar(fd);
    return a && a->tipo == A_SOCKET ? a->sock : NULL;
}

/* ------------------------------------------------------------------ poll y fcntl (D401) */

/* Lo que poll ve en un fichero abierto (SONDA_*), sin esperar. */
static uint32_t sondar(arquivo_t *a)
{
    switch (a->tipo) {
    case A_PIPE_LER:
        if (a->pipe->qtd) return SONDA_LER;
        return a->pipe->escritores ? 0 : SONDA_FECHADO;   /* leer devolverá 0 (fin) */
    case A_PIPE_ESCREVER:
        if (a->pipe->leitores <= 0) return SONDA_ERRO;
        return a->pipe->qtd < PIPE_TAM ? SONDA_ESCREVER : 0;
    case A_TERMINAL:
        return (terminal_disponivel() > 0 ? SONDA_LER : 0) | SONDA_ESCREVER;
    case A_TV_ESCRAVO: {
        int32_t d = tv_escravo_disponivel(a->tv);
        uint32_t r = d > 0 ? SONDA_LER : d < 0 ? SONDA_FECHADO : 0;
        if (!a->tv->mestre_aberto) r |= SONDA_FECHADO;
        else if (a->tv->saida->qtd < PIPE_TAM) r |= SONDA_ESCREVER;
        return r;
    }
    case A_TV_MESTRE: {
        int32_t d = tv_mestre_disponivel(a->tv);
        uint32_t r = d > 0 ? SONDA_LER : d < 0 ? SONDA_FECHADO : 0;
        return r | (a->tv->escravo_aberto ? SONDA_ESCREVER : 0);
    }
    case A_SOCKET:
        return socket_sondar(a->sock);
    case A_PAR:
        return par_sondar(a->par, a->lado);   /* D648 */
    case A_AUDIO:
        return SONDA_ESCREVER;
    default:   /* ficheros y /dev/random: siempre listos, como en POSIX */
        return SONDA_LER | SONDA_ESCREVER;
    }
}

/* poll(fds, n, ms): ms < 0 sin plazo, 0 sin esperar. Duerme hasta cualquier acordar() del kernel
 * (sondar_esperar) o, como mucho, 100 ms, y vuelve a mirarlo todo; el plazo se guarda en el hilo
 * la primera vez y la llamada repetida (D010) lo reutiliza. Una señal la corta con EINTR. */
int32_t sis_sondar(uint32_t ptr, uint32_t n, uint32_t ms, uint32_t d, uint32_t e)
{
    (void)d; (void)e;
    processo_t *eu = processo_atual();
    if (n > SONDA_MAX) return ERRO_INVALIDO;
    sondagem_t *v = (sondagem_t *)ptr;
    if (n && !usuario_ok(v, n * sizeof *v, true)) return ERRO_ENDERECO;
    int32_t prontos = 0;
    for (uint32_t i = 0; i < n; i++) {
        if (v[i].fd < 0) { v[i].prontos = 0; continue; }
        arquivo_t *a = pegar((uint32_t)v[i].fd);
        if (!a) { v[i].prontos = SONDA_INVALIDO; prontos++; continue; }
        uint32_t r = sondar(a) & ((uint16_t)v[i].eventos | SONDA_ERRO | SONDA_FECHADO);
        v[i].prontos = (short)r;
        if (r) prontos++;
    }
    if (prontos || ms == 0) { eu->sondar_prazo = 0; return prontos; }
    uint32_t agora = relogio_tiques();
    if (!eu->chamada_repetida) {
        eu->sondar_prazo = 0;
        if ((int32_t)ms > 0) {
            uint32_t m = ms > 0x7FFFFFFFu / TIQUES_POR_SEGUNDO ? 0x7FFFFFFFu / TIQUES_POR_SEGUNDO : ms;
            eu->sondar_prazo = agora + (m * TIQUES_POR_SEGUNDO + 999) / 1000;
            if (!eu->sondar_prazo) eu->sondar_prazo = 1;
        }
    } else if (eu->sondar_prazo && (int32_t)(agora - eu->sondar_prazo) >= 0) {
        eu->sondar_prazo = 0;
        return 0;   /* venció el plazo */
    }
    uint32_t despertar = agora + TIQUES_POR_SEGUNDO / 10;   /* red de seguridad: 100 ms */
    if (eu->sondar_prazo && (int32_t)(eu->sondar_prazo - despertar) < 0) despertar = eu->sondar_prazo;
    eu->acordar_em = despertar;
    sondar_esperar();
    return SIS_REPETIR;
}

/* fcntl: FD_CLOEXEC es del descriptor; O_NONBLOCK y O_APPEND, del fichero abierto. */
int32_t sis_descritor(uint32_t fd, uint32_t op, uint32_t arg, uint32_t d, uint32_t e)
{
    (void)e;
    processo_t *l = processo_recursos();
    arquivo_t *a = pegar(fd);
    if (!a) return ERRO_DESCRITOR;
    switch (op) {
    case DESC_LER_FD:
        return fe_ler(l, fd) ? 1 : 0;
    case DESC_FIXAR_FD:
        fe_poner(l, fd, (arg & DESC_FD_FECHAR_EXEC) != 0);
        return 0;
    case DESC_LER_FL:
        return (int32_t)(((a->modo & ABRIR_LER) ? DESC_FL_LER : 0) | ((a->modo & ABRIR_ESCREVER) ? DESC_FL_ESCREVER : 0) |
                         ((a->modo & ABRIR_ACRESCENTAR) ? DESC_FL_ACRESCENTAR : 0) |
                         (a->nao_bloquear ? DESC_FL_NAO_BLOQUEAR : 0));
    case DESC_FIXAR_FL:
        a->nao_bloquear = (arg & DESC_FL_NAO_BLOQUEAR) != 0;
        if (a->tipo == A_SOCKET) socket_nao_bloquear(a->sock, a->nao_bloquear);
        if (a->tipo == A_NO || a->tipo == A_MONTADO) {
            if (arg & DESC_FL_ACRESCENTAR) a->modo |= ABRIR_ACRESCENTAR;
            else a->modo &= ~ABRIR_ACRESCENTAR;
        }
        return 0;
    case DESC_DUPLICAR: {
        if (arg >= MAX_ARQUIVOS) return ERRO_INVALIDO;
        for (uint32_t i = arg; i < MAX_ARQUIVOS; i++)
            if (!l->arquivos[i]) {
                a->refs++;
                l->arquivos[i] = a;
                fe_poner(l, (int)i, false);
                return (int32_t)i;
            }
        return ERRO_LIMITE;
    }
    case DESC_CAMINHO: {   /* D648 */
        if (a->tipo != A_PASTA) return ERRO_NAO_E_PASTA;
        uint32_t largo = txt_tamanho(a->caminho);
        if (d < largo + 1) return ERRO_LIMITE;
        if (!usuario_ok((void *)arg, largo + 1, true)) return ERRO_ENDERECO;
        memcpy((void *)arg, a->caminho, largo + 1);
        return (int32_t)largo;
    }
    case DESC_MUDAR_PASTA: {   /* D648: con los permisos de ahora, como chdir a esa ruta */
        if (a->tipo != A_PASTA) return ERRO_NAO_E_PASTA;
        char vista[CAMINHO_MAX], caminho[CAMINHO_MAX];   /* copias: otro hilo puede cerrar el descriptor mientras se mira el disco */
        txt_copia_n(vista, a->caminho, sizeof vista);
        txt_copia_n(caminho, vista, sizeof caminho);
        if (!permisos_casa_traduzir(l, caminho)) return ERRO_INVALIDO;
        return entrar_pasta(caminho, vista);
    }
    case DESC_TIPO_SOCKET:   /* D648 */
        return a->tipo == A_PAR ? SOCK_PAR : a->tipo == A_SOCKET ? socket_tipo(a->sock) : ERRO_INVALIDO;
    }
    return ERRO_INVALIDO;
}

/* ------------------------------------------------------------------ parejas de sockets (D648) */

static int32_t par_nova(int *fds, uint32_t flags)
{
    processo_t *l = processo_recursos();
    if (flags & ~(uint32_t)(PAR_FECHAR_EXEC | PAR_NAO_BLOQUEAR)) return ERRO_INVALIDO;
    if (!usuario_ok(fds, 2 * sizeof(int), true)) return ERRO_ENDERECO;
    int n[2], k = 0;
    for (int i = 0; i < MAX_ARQUIVOS && k < 2; i++)
        if (!l->arquivos[i]) n[k++] = i;
    if (k < 2) return ERRO_LIMITE;
    par_t *p = par_criar();
    arquivo_t *v[2];
    for (int i = 0; i < 2; i++) v[i] = arquivo_novo(A_PAR, ABRIR_LER | ABRIR_ESCREVER);
    if (!p || !v[0] || !v[1]) {
        if (p) kfree(p);
        for (int i = 0; i < 2; i++) if (v[i]) kfree(v[i]);
        return ERRO_SEM_MEMORIA;
    }
    for (int i = 0; i < 2; i++) {
        v[i]->par = p;
        v[i]->lado = i;
        v[i]->nao_bloquear = (flags & PAR_NAO_BLOQUEAR) != 0;
        l->arquivos[n[i]] = v[i];
        fe_poner(l, n[i], (flags & PAR_FECHAR_EXEC) != 0);
        fds[i] = n[i];
    }
    return 0;
}

/* ¿Se puede pasar este fichero abierto a otro proceso? Una pareja, no (habría ciclos de referencias que nadie podría
 * cerrar); el audio y el túnel, tampoco: el kernel los ata al proceso que los abrió. */
static bool pode_passar(const arquivo_t *a)
{
    return a->tipo != A_PAR && a->tipo != A_AUDIO && !(a->tipo == A_SOCKET && socket_tipo(a->sock) == SOCK_TUN);
}

static int32_t par_mandar(arquivo_t *a, const par_mensagem_t *m)
{
    if (m->flags & ~(uint32_t)(PAR_NAO_BLOQUEAR | PAR_SEM_SINAL)) return ERRO_INVALIDO;
    if (m->nfds > PAR_FDS_MAX) return ERRO_INVALIDO;
    if (!usuario_ok((void *)m->dados, m->tamanho, false)) return ERRO_ENDERECO;
    if (!usuario_ok((void *)m->fds, m->nfds * sizeof(int), false)) return ERRO_ENDERECO;
    uint32_t nums[PAR_FDS_MAX];   /* copia: los números se leen una sola vez y antes de mirar la tabla */
    memcpy(nums, (const void *)m->fds, m->nfds * sizeof nums[0]);
    arquivo_t *v[PAR_FDS_MAX];
    for (uint32_t i = 0; i < m->nfds; i++) {
        v[i] = pegar(nums[i]);
        if (!v[i]) return ERRO_DESCRITOR;
        if (!pode_passar(v[i])) return ERRO_NAO_SUPORTADO;
    }
    return par_escrever(a->par, a->lado, (const void *)m->dados, m->tamanho, v, m->nfds);
}

static int32_t par_receber(arquivo_t *a, const par_mensagem_t *m, par_mensagem_t *volta)
{
    if (m->flags & ~(uint32_t)(PAR_NAO_BLOQUEAR | PAR_ESPIAR | PAR_FECHAR_EXEC)) return ERRO_INVALIDO;
    uint32_t cabem = m->nfds > PAR_FDS_MAX ? PAR_FDS_MAX : m->nfds;
    if (!usuario_ok((void *)m->dados, m->tamanho, true)) return ERRO_ENDERECO;
    if (!usuario_ok((void *)m->fds, cabem * sizeof(int), true)) return ERRO_ENDERECO;
    par_carga_t c;
    int32_t r = par_ler(a->par, a->lado, (void *)m->dados, m->tamanho, (m->flags & PAR_ESPIAR) != 0, &c);
    if (r < 0) return r;
    /* Los que caben pasan a la tabla con la referencia que traían; los demás se cierran. */
    processo_t *l = processo_recursos();
    uint32_t n = 0;
    for (; n < c.n && n < cabem; n++) {
        int fd = fd_livre(l);
        if (fd < 0) break;
        l->arquivos[fd] = c.v[n];
        fe_poner(l, fd, (m->flags & PAR_FECHAR_EXEC) != 0);
        ((int *)m->fds)[n] = fd;
    }
    volta->nfds = n;
    volta->saida = n < c.n ? PAR_SAIDA_CORTADO : 0;
    while (c.n > n) arquivo_soltar(c.v[--c.n]);   /* puede dormir: lo del programa ya está escrito */
    return r;
}

int32_t sis_par(uint32_t op, uint32_t x, uint32_t y, uint32_t d, uint32_t e)
{
    (void)d; (void)e;
    if (op == PAR_CRIAR) return par_nova((int *)x, y);
    arquivo_t *a = pegar(x);
    if (!a) return ERRO_DESCRITOR;
    bool espiar_socket = a->tipo == A_SOCKET && op == PAR_RECEBER;   /* MSG_PEEK en TCP y UDP */
    if (a->tipo != A_PAR && !espiar_socket) return ERRO_INVALIDO;
    if (op == PAR_DESLIGAR) {
        if (y > 2) return ERRO_INVALIDO;
        a->refs++;
        par_desligar(a->par, a->lado, y != 1, y != 0);
        arquivo_soltar(a);
        return 0;
    }
    if (op != PAR_ENVIAR && op != PAR_RECEBER) return ERRO_INVALIDO;
    par_mensagem_t *pm = (par_mensagem_t *)y, m;
    if (!usuario_ok(pm, sizeof *pm, op == PAR_RECEBER)) return ERRO_ENDERECO;
    m = *pm;   /* otro hilo podría cambiarlo mientras se usa */
    if (espiar_socket) {
        if ((m.flags & ~(uint32_t)PAR_NAO_BLOQUEAR) != PAR_ESPIAR) return ERRO_INVALIDO;
        if (!usuario_ok((void *)m.dados, m.tamanho, true)) return ERRO_ENDERECO;
    }
    a->refs++;   /* D167: como sis_ler */
    int32_t r = espiar_socket ? socket_espiar(a->sock, (char *)m.dados, m.tamanho)
              : op == PAR_ENVIAR ? par_mandar(a, &m) : par_receber(a, &m, pm);
    if (a->nao_bloquear || (m.flags & PAR_NAO_BLOQUEAR)) r = sem_esperar(r);
    if (r == ERRO_PIPE_QUEBRADO && op == PAR_ENVIAR && !(m.flags & PAR_SEM_SINAL))
        sinais_enviar_hilo(processo_atual(), SINAL_PIPE, processo_recursos()->pid, processo_recursos()->uid, SINAL_SI_KERNEL);
    arquivo_soltar(a);
    return r;
}
