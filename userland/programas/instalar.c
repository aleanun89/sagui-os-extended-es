// SPDX-License-Identifier: GPL-2.0-or-later
/* instalar - copia SaguiOS a un disco duro o a otro pendrive (D179).
 *
 *   instalar                         los discos donde se puede instalar
 *   instalar <disco> [--entero | --hueco MB | --particion N] [--sin-jogos] [--sin-apps]
 *            [--copiar-jogos] [--mbr | --gpt | --auto] [--esp] [--sin-home] [-s]
 *   instalar --ventana               el asistente gráfico (Inicio > Sistema)
 *
 * Qué queda en el disco de destino (arranca por BIOS):
 *   LBA 0      el MBR de SaguiOS (el mismo del disco de arranque) y la tabla
 *   LBA 1      la cabecera de arranque, con un identificador propio de esta instalación
 *   partición  SaguiOS (tipo 0xDA, activa): etapa 2, kernel y ramdisk, copiados del
 *              disco del que arrancó el sistema (y releídos para compararlos)
 *   extendida  con las lógicas de datos, que el sistema monta por ETIQUETA:
 *                SAGUI-DATOS (ext2)  -> /home
 *                SAGUI-JOGOS (ext2)  -> /jogos, lectura y escritura: igual que la partición de
 *                                       juegos de la imagen (D181, D228), un juego por carpeta;
 *                                       800 MB, o lo que quepa (la mitad de lo que queda)
 *                SAGUI-APPS  (ext2)  -> /apps, lectura y escritura: igual que la partición de
 *                                       aplicaciones de la imagen (D194), con lo que haya en /apps
 *                SAGUI-CONF  (ext2, 16 MB) la configuración del sistema (D256, mejora 098), la última;
 *                                       si el destino ya tenía una, su contenido se conserva
 *                                       (--formatear-conf la borra)
 * D379: si el sistema que corre tiene la raíz en disco (las imágenes de serie desde la v8.5.3.1), en
 * lugar de SAGUI-APPS y SAGUI-CONF va SAGUI-RAIZ (ext2) con todo el sistema, copiado por ficheros.
 * Reinstalar sobre un disco con SaguiOS (M1): la SAGUI-DATOS que ya hay se conserva tal cual (sus
 * archivos, su sitio y su tamaño; --formatear-home la borra) y la configuración de la instalación
 * anterior (de SAGUI-CONF o de SAGUI-RAIZ: lo cambiado en /etc y todo /root) pasa a la nueva.
 * Con "disco entero" la partición de SaguiOS empieza en el LBA 1, como en las imágenes de
 * mkimagem.py; en un hueco libre empieza en el hueco y la cabecera del LBA 1 apunta allí.
 *
 * D266 (v8.0): tabla MBR (BIOS, como arriba) o GPT (UEFI). Con --esp, el MBR lleva además una partición
 * EFI (tipo 0xEF, FAT32) para la imagen híbrida. Con --gpt (solo disco entero) se crea una GPT con su MBR
 * protector, cabecera de respaldo y CRC, y cuatro particiones alineadas a 1 MiB:
 *   1 ESP (256 MB, FAT32 "SAGUI-ESP", tipo EFI)  con lo que haya en /sistema/efi (EFI/BOOT/BOOTX64.EFI...)
 *   2 SaguiOS (tipo propio): primer sector = la cabecera de arranque, luego etapa 2, kernel y ramdisk
 *   3 /home (ext2 "SAGUI-DATOS", opcional: --sin-home)   4 SAGUI-CONF (ext2, 16 MB, D256)
 * Sin juegos ni /apps (el kernel solo ve las cuatro primeras entradas de una GPT). --auto (por defecto) elige
 * GPT si el disco pasa de 2 TB o se arrancó por UEFI, y MBR si no. Una GPT con la BIOS clásica no arranca: hace
 * falta el cargador UEFI de la ESP. Si no hay /sistema/efi, un MBR se instala solo para BIOS (con aviso).
 *
 * Desde un CD (D207): el disco de origen es la imagen El Torito de dentro del CD ("cd0img",
 * que el kernel ve como un disco entero de solo lectura y reconoce por la cabecera); se
 * copia igual, y la cabecera escrita pierde el bit OPC_CD (el disco instalado no es un CD).
 *
 * Seguridad: nunca el disco del que arrancó el sistema; nada montado del destino; un
 * disco GPT solo en modo "disco entero"; antes de nada, el disco se marca como no
 * arrancable (cabecera borrada y un MBR que solo dice "no arrancable") y solo se hace
 * arrancable al final, después de verificarlo todo. Si algo falla a medias, el disco
 * queda no arrancable y se dice claramente. */
#include "sagui.h"
#include "contas.h"
#include "gui.h"
#include "particoes.h"
#include "gpt.h"
#include "pbkdf2.h"

#define MB 2048u
#define CAB_ASSINATURA 0x44484753u
#define CAB_SIS_SETORES   136      /* sectores de las particiones del sistema: juegos y aplicaciones (D181, D194) */
#define CAB_ID_INSTALACAO 144      /* 'SGIN', aleatorio, hora (boot/cabecalho.inc) */
#define CAB_OPCOES        6        /* u16 (boot/cabecalho.inc) */
#define OPC_CD            8        /* imagen de CD: el disco de arranque es de solo lectura (D077) */
#define JOGOS_ORIGEM "/jogos"             /* la partición de juegos montada, o el /jogos del ramdisk (D181, D228) */
#define JOGOS_INSTALAR_MB 800u            /* D228: sitio para meter la versión completa de un juego */
#define APPS_ORIGEM  "/apps"               /* las aplicaciones fuera de la base (D194) */
#define EFI_ORIGEM "/sistema/efi"          /* D266: lo que se copia a la ESP (EFI/BOOT/BOOTX64.EFI...); D270: va en el ramdisk */
#define MBR_ORIGEM "/sistema/arranque/mbr.bin"   /* D270: el MBR de SaguiOS (BIOS), para instalar con MBR desde un disco GPT */
#define ESP_ROTULO "SAGUI-ESP"
#define ESP_PUNTO  "/mnt/instalar-esp"
#define CAB_RAIZ_OPC      163      /* D379: modo de la raíz (kernel/inc/bootinfo.h) */
#define RAIZ_OPC_DISCO    2
#define RAIZ_MIN_MB       128u     /* D379: la raíz instalada, como mínimo (sitio para crecer) */
#define CONF_MB 16u                        /* D256: la partición SAGUI-CONF (configuración del sistema, mejora 098) */
#define CONF_RESPALDO "/tmp/instalar-conf" /* donde se guarda (en RAM) la SAGUI-CONF vieja mientras se reparte el disco */
/* UTF-8 explícito (octal): el mismo texto y codificación que el LEEME de mkimagem.py */
#define CONF_LEEME \
    "SAGUI-CONF: la configuraci\303\263n del sistema de SaguiOS.\n\n" \
    "Esta partici\303\263n guarda lo que el sistema necesita recordar entre arranques:\n" \
    "usuarios y contrase\303\261as, claves de root y del servidor SSH, la contrase\303\261a\n" \
    "del VNC, los servicios cambiados y la red.\n\n" \
    "No la borres ni la formatees: sin ella SaguiOS arranca con los valores de\n" \
    "f\303\241brica y se pierden las contrase\303\261as y las claves.\n"

enum { M_ENTERO, M_HUECO, M_PARTICION };
enum { T_AUTO, T_MBR, T_GPT };   /* D266: la tabla que se crea */

typedef struct {
    char     destino[12];
    int      modo;
    uint32_t hueco_ini;          /* M_HUECO: cualquier sector dentro del hueco */
    int      particao;           /* M_PARTICION */
    bool     apps, jogos, copiar_jogos;
    bool     formatear_conf;     /* D256: formatear también la SAGUI-CONF vieja; si no, se conserva su contenido */
    char     conf_vieja[16];     /* el volumen de una SAGUI-CONF que ya hay en el destino ("hdb7"), o "" */
    char     raiz_vieja[16];     /* D379: el de una SAGUI-RAIZ (su /etc cambiado y su /root se conservan), o "" */
    bool     formatear_home;     /* D379: borrar también la SAGUI-DATOS que ya hay; si no, se conserva entera */
    bool     con_cambios;        /* v8.5.4.2: desde la live, copiar la raíz que se ve (con lo cambiado en la sesión) */
    bool     home_conservar;     /* D379: hay una SAGUI-DATOS en el destino y se deja tal cual */
    char     home_vieja[16];     /* su volumen ("hdb5") */
    uint32_t home_vieja_ini, home_vieja_set;   /* su sitio en el disco (no cambia) */
    bool     home_ao_fim;        /* D388: /home la última (las del sistema delante); false = la disposición de antes,
                                  * solo al conservar una SAGUI-DATOS que está la primera */
    /* calculado por planejar() */
    char     origem[12];
    uint8_t  cab[512], mbr_origem[512];
    uint32_t blob_src, blob_set;   /* etapa 2 + kernel + ramdisk en el origen */
    uint32_t blob_dst;
    uint32_t sys_ini, sys_set, ext_ini, ext_set;
    uint32_t home_set, jogos_set, apps_set, conf_set;
    bool     gpt;                /* el destino ya tiene una GPT */
    /* D266 */
    int      tabela;             /* T_AUTO (se resuelve en planejar), T_MBR o T_GPT */
    bool     esp;                /* crear la partición EFI (siempre con GPT; con MBR, si se pide y hay cargador) */
    bool     sin_home;           /* GPT: sin /home (la configuración va justo detrás del sistema) */
    bool     efi_ok;             /* hay algo que copiar en EFI_ORIGEM */
    uint32_t esp_ini, esp_set, home_ini, conf_ini;
    char     aviso[240];         /* lo que no será como se esperaba (p. ej. sin cargador UEFI) */
    bool     desde_cd;           /* D207: el origen es la imagen El Torito de un CD */
    uint32_t cab_origem;         /* D270: sector de la cabecera en el origen: 1, o el de su partición GPT de SaguiOS */
    bool     tabela_auto;        /* D270: la tabla la eligió el modo automático */
    char     perde[400];         /* qué se borra, dicho para la persona */
    /* D318: tamaños elegidos (MB; 0 = automático: /home, lo que sobre), sistema de archivos de cada
     * partición de datos (PA_FS_EXT2 o PA_FS_FAT32; 0 = ext2) y /tmp y /logs en disco */
    uint32_t home_mb, apps_mb, jogos_mb, tmp_mb, logs_mb;
    bool     tmp, logs;
    int      fs_home, fs_apps, fs_jogos, fs_tmp, fs_logs;
    uint32_t tmp_set, logs_set;
    /* D318: «junto a lo que hay»: antes de instalar, la partición reduzir_part se encoge a
     * reduzir_set sectores (primero su sistema de archivos) y se instala en el hueco que deja */
    bool     reduzir;
    int      reduzir_part;
    uint32_t reduzir_set, reduzir_antes;
    char     reduzir_txt[160];
    /* D318: opciones del sistema instalado (van a SAGUI-CONF y a /home) */
    char     nome_equipo[32];
    char     zona[40];
    int      teclado;            /* -1 = el de ahora; TECLADO_ES o TECLADO_ABNT2 */
    char     senha_root[64], senha_usuario[64];
    char     conta[32];          /* D371: la cuenta de la persona (uid 1000); "" = sagui */
    bool     conta_admin;        /* D371 (P1 b): la cuenta es administradora (grupo admin, su propia contraseña) */
    bool     inicio_auto;        /* D371 (P5): entrar sin pedir la cuenta (de serie, no) */
    bool     sshd, vncd;
    unsigned copiar_conf;        /* CC_* */
    bool     sem_copiar_apps;    /* crear /apps vacía (sin copiar las aplicaciones de este sistema) */
} plano_t;

/* D318: lo que se copia de la sesión en vivo al /home instalado */
enum { CC_PREFS = 1, CC_WIFI = 2, CC_SSH = 4, CC_CORREO = 8, CC_IA = 16, CC_IA_CHAVE = 32, CC_DOCS = 64 };

/* ------------------------------------------------------------ utilidades */

static void txt(char *m, int max, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    formatar_lista(m, (size_t)max, fmt, ap);
    va_end(ap);
}

static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void po32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static uint32_t alinhar_cima(uint32_t x) { return (x + MB - 1) / MB * MB; }

/* D318: ¿aparece "palavra" como elemento de una lista separada por comas ("home,apps")? */
static bool acha_texto(const char *lista, const char *palavra)
{
    int n = (int)tam_texto(palavra);
    for (const char *l = lista; *l; ) {
        const char *f = acha_char(l, ',');
        int len = f ? (int)(f - l) : (int)tam_texto(l);
        if (len == n && memcmp(l, palavra, (unsigned)n) == 0) return true;
        l += len;
        if (*l == ',') l++;
    }
    return false;
}

static bool info_de(const char *nome, info_disco_t *out)
{
    for (int i = 0; listar_discos(i, out) == 1; i++) if (compara_texto(out->nome, nome) == 0) return true;
    return false;
}

static void tamanho(uint32_t setores, char *s, int max)
{
    uint32_t mb = setores / MB;
    if (mb >= 1024) formatar_texto(s, (size_t)max, "%u,%u GB", mb / 1024, (mb % 1024) * 10 / 1024);
    else formatar_texto(s, (size_t)max, "%u MB", mb);
}

/* El disco del que arrancó el sistema (el kernel lo sabe por la cabecera del LBA 1). */
static bool achar_origem(char *nome, int max)
{
    info_disco_t d;
    for (int i = 0; listar_discos(i, &d) == 1; i++)
        if (!d.particao && (d.flags & DISCO_ARRANQUE_REAL)) {
            info_bloco_t b;   /* el de verdad (por la cabecera), no uno que "podría serlo" */
            if (blocos_info(d.nome, &b) == 0 && b.arranque_real) { copia_texto(nome, d.nome, (size_t)max); return true; }
        }
    return false;
}

/* ¿Se puede instalar en este disco? Si no, por qué. */
static bool destino_valido(const info_disco_t *d, char *por, int max)
{
    if (d->particao) { txt(por, max, "es una partición, no un disco"); return false; }
    if (d->flags & DISCO_ARRANQUE_REAL) { txt(por, max, "es el disco de arranque (el sistema está corriendo desde él)"); return false; }
    if (d->flags & DISCO_CD) { txt(por, max, "es un CD/DVD (solo lectura)"); return false; }
    if (d->setores < 160u * MB) { txt(por, max, "es demasiado pequeño (hacen falta 160 MB)"); return false; }
    return true;
}

static bool existe_pasta(const char *c)
{
    info_arquivo_t i;
    return info_arquivo(c, &i) == 0 && i.tipo == TIPO_PASTA;
}

/* D266, D270: ¿se arrancó por UEFI? El cargador UEFI lo dice en la boot_info (campo firmware, D264) y
 * el kernel lo devuelve en INFO_ARRANQUE. */
static bool arrancou_por_uefi(void)
{
    info_arranque_t a;
    memset(&a, 0, sizeof a);
    return info_sistema(INFO_ARRANQUE, &a, sizeof a) == 0 && a.firmware != 0;
}

/* D266: «automático»: GPT si el disco pasa de 2 TB (el MBR no llega) o se arrancó por UEFI. */
static int tabela_automatica(uint32_t setores) { return setores >= 0xFFFF0000u || arrancou_por_uefi() ? T_GPT : T_MBR; }

/* KB que ocupan los archivos de una carpeta (y sus subcarpetas). */
/* D380: los modelos de IA (.gguf) nunca van dentro del sistema: en la raíz, /apps y /jogos no se cuentan
 * para el tamaño de SAGUI-RAIZ ni de SAGUI-APPS, no se copian y se avisa (van en /home/compartido/modelos).
 * Los de /root y /home (los datos de las cuentas) se copian y cuentan como siempre. */
static uint32_t modelos_n, modelos_kb;
static bool e_modelo_ia(const char *nome)
{
    size_t n = tam_texto(nome);
    if (n <= 5) return false;
    const char *f = nome + n - 5, *m = ".gguf";
    for (int i = 0; i < 5; i++) {
        char c = f[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        if (c != m[i]) return false;
    }
    return true;
}
static bool prefixo_pasta(const char *c, const char *p)
{
    size_t n = tam_texto(p);
    return compara_texto_n(c, p, n) == 0 && (c[n] == 0 || c[n] == '/');
}
/* ¿El fichero es del sistema (raíz, /apps, /jogos) y no de los datos de una cuenta? */
static bool e_do_sistema(const char *c)
{
    if (prefixo_pasta(c, "/sistema/serie")) c += tam_texto("/sistema/serie");   /* la capa de serie de la live */
    static const char *const dados[] = { "/root", "/home", "/mnt", "/tmp", "/usb", "/media" };
    for (unsigned i = 0; i < sizeof dados / sizeof dados[0]; i++)
        if (prefixo_pasta(c, dados[i])) return false;
    return true;
}

/* Cuenta los modelos que hay dentro del sistema (para el aviso), cada vez desde cero. */
static void modelos_somar(const char *c, int nivel)
{
    entrada_pasta_t e;
    if (nivel > 12) return;
    for (int i = 0; listar(c, i, &e) > 0; i++) {
        if (compara_texto(e.nome, ".") == 0 || compara_texto(e.nome, "..") == 0) continue;
        char f[256];
        caminho_juntar(f, sizeof f, c, e.nome);
        if (!e_do_sistema(f)) continue;
        if (e.tipo == TIPO_PASTA) modelos_somar(f, nivel + 1);
        else if (e_modelo_ia(e.nome)) { modelos_n++; modelos_kb += e.tamanho / 1024 + 1; }
    }
}
static void modelos_contar(void)
{
    modelos_n = modelos_kb = 0;
    entrada_pasta_t e;
    for (int i = 0; listar("/", i, &e) > 0; i++) {   /* la raíz sin lo montado de los datos */
        if (compara_texto(e.nome, ".") == 0 || compara_texto(e.nome, "..") == 0 || compara_texto(e.nome, "proc") == 0
            || compara_texto(e.nome, "dev") == 0 || compara_texto(e.nome, "initrd") == 0) continue;
        char f[80];
        caminho_juntar(f, sizeof f, "/", e.nome);
        if (!e_do_sistema(f)) continue;
        if (e.tipo == TIPO_PASTA) modelos_somar(f, 1);
        else if (e_modelo_ia(e.nome)) { modelos_n++; modelos_kb += e.tamanho / 1024 + 1; }
    }
}

static uint32_t kb_pasta(const char *c, int nivel)
{
    uint32_t kb = 0;
    entrada_pasta_t e;
    if (nivel > 12) return 0;
    for (int i = 0; listar(c, i, &e) > 0; i++) {
        if (compara_texto(e.nome, ".") == 0 || compara_texto(e.nome, "..") == 0) continue;
        char f[256];
        caminho_juntar(f, sizeof f, c, e.nome);
        if (e.tipo != TIPO_PASTA && e_modelo_ia(e.nome) && e_do_sistema(f)) continue;
        kb += e.tipo == TIPO_PASTA ? kb_pasta(f, nivel + 1) : e.tamanho / 1024 + 1;
    }
    return kb;
}

/* D228: lo que el ramdisk trae en /jogos (los juegos de la base). La partición de juegos
 * se monta encima de /jogos y los tapa, así que el instalador los copia SIEMPRE a la
 * partición nueva (como hace el make con la de la imagen); el resto de /jogos (los datos
 * del OpenTyrian, de OpenJazz, lo que haya metido el usuario) solo con --copiar-jogos. */
static const char *const jogos_base[] = { "chip8", "jclic", "sagui3d" };
#define N_JOGOS_BASE ((int)(sizeof jogos_base / sizeof jogos_base[0]))

static bool e_jogo_base(const char *nome)
{
    for (int i = 0; i < N_JOGOS_BASE; i++)
        if (compara_texto(nome, jogos_base[i]) == 0) return true;
    return false;
}

/* KB de /jogos: con «todo», todo; sin él, solo los juegos de la base. D318: se recuerda (el
 * asistente rehace el plan a cada tecla y recorrer /jogos entero cada vez sería lento). */
static uint32_t kb_jogos_de_verdade(bool todo);
static uint32_t kb_jogos(bool todo)
{
    static uint32_t cache[2] = { 0xFFFFFFFFu, 0xFFFFFFFFu };
    if (cache[todo] == 0xFFFFFFFFu) cache[todo] = kb_jogos_de_verdade(todo);
    return cache[todo];
}

static uint32_t kb_jogos_de_verdade(bool todo)
{
    uint32_t kb = 0;
    entrada_pasta_t e;
    for (int i = 0; listar(JOGOS_ORIGEM, i, &e) > 0; i++) {
        if (compara_texto(e.nome, ".") == 0 || compara_texto(e.nome, "..") == 0
            || compara_texto(e.nome, "lost+found") == 0) continue;
        if (!todo && !e_jogo_base(e.nome)) continue;
        char f[256];
        caminho_juntar(f, sizeof f, JOGOS_ORIGEM, e.nome);
        if (e.tipo != TIPO_PASTA && e_modelo_ia(e.nome) && e_do_sistema(f)) continue;   /* D380 */
        kb += e.tipo == TIPO_PASTA ? kb_pasta(f, 1) : e.tamanho / 1024 + 1;
    }
    return kb;
}

/* ¿Hay datos de juegos que copiar (algo más que los juegos de la base)? */
static bool ha_jogos(void) { return existe_pasta(JOGOS_ORIGEM) && kb_jogos(true) > kb_jogos(false); }
/* ¿Hay aplicaciones en /apps (la partición SAGUI-APPS o, con APPS=0, el ramdisk)? D194 */
/* D266: ¿hay un cargador UEFI que copiar a la ESP? (la ruta acordada con la rama UEFI: D266) */
static bool efi_disponivel(void) { return existe_pasta(EFI_ORIGEM) && kb_pasta(EFI_ORIGEM, 0) > 0; }
static uint32_t kb_apps(void)   /* D318: recordado, como kb_jogos */
{
    static uint32_t kb = 0xFFFFFFFFu;
    if (kb == 0xFFFFFFFFu) kb = existe_pasta(APPS_ORIGEM) ? kb_pasta(APPS_ORIGEM, 0) : 0;
    return kb;
}
static bool ha_apps(void) { return kb_apps() > 0; }

/* D379: el sistema que corre tiene la raíz en un disco (su initramfs está en /initrd). Entonces se
 * instala igual: initramfs en la partición de SaguiOS y la raíz por ficheros en SAGUI-RAIZ, que ocupa
 * el sitio de SAGUI-CONF (la absorbe, P2 A) y lleva /apps dentro. Si no (ramdisk de siempre), como antes. */
static int modo_raiz_cache = -1;
static bool modo_raiz(void)
{
    if (modo_raiz_cache < 0) {
        info_arquivo_t i;
        modo_raiz_cache = info_arquivo("/initrd/etc/raiz.conf", &i) == 0;
    }
    return modo_raiz_cache == 1;
}

/* Lo de "/" que no es el sistema: puntos de montaje y carpetas de la RAM. */
static bool fora_da_raiz(const char *nome)
{
    static const char *const fora[] = { "home", "tmp", "initrd", "jogos", "usb", "mnt", "cd", "logs", "dev", "proc", "lost+found" };
    for (unsigned i = 0; i < sizeof fora / sizeof fora[0]; i++)
        if (compara_texto(nome, fora[i]) == 0) return true;
    return false;
}

/* v8.5.4.2: en la live, el sistema de serie (la capa de abajo, sin lo cambiado en la sesión) está
 * montado aquí (raiz.c); en lo demás (instalado, toram, el ramdisk de siempre) no existe. */
#define RAIZ_SERIE "/sistema/serie"
static bool ha_serie(void) { return existe_pasta(RAIZ_SERIE "/bin") && existe_pasta(RAIZ_SERIE "/etc"); }

/* D378 (revisión de la integración): en «todo a RAM» (toram) la raíz es la copia en ram0 y no hay sistema de
 * serie debajo: lo que se copia lleva lo cambiado en la sesión. Eso solo se hace si se pide (--con-cambios). */
static bool raiz_toram(void)
{
    if (!modo_raiz() || ha_serie()) return false;
    info_montagem_t m[16];
    int n = info_sistema(INFO_MONTAGENS, m, 16);
    for (int i = 0; i < n; i++)
        if (compara_texto(m[i].ponto, "/") == 0)
            return m[i].dispositivo[0] == 'r' && m[i].dispositivo[1] == 'a' && m[i].dispositivo[2] == 'm';
    return false;
}

static uint32_t kb_raiz(void)
{
    static uint32_t kb = 0xFFFFFFFFu;
    if (kb != 0xFFFFFFFFu) return kb;
    kb = 0;
    /* v8.5.4.2: con el sistema de serie montado se mide ese (si no, /sistema/serie contaría la raíz dos veces);
     * lo cambiado en la sesión es poco al lado y la partición lleva el doble de margen. */
    const char *de = ha_serie() ? RAIZ_SERIE : "/";
    entrada_pasta_t e;
    for (int i = 0; listar(de, i, &e) > 0; i++) {
        if (compara_texto(e.nome, ".") == 0 || compara_texto(e.nome, "..") == 0 || fora_da_raiz(e.nome)) continue;
        char f[80];
        caminho_juntar(f, sizeof f, de, e.nome);
        if (e.tipo != TIPO_PASTA && e_modelo_ia(e.nome) && e_do_sistema(f)) continue;   /* D380 */
        kb += e.tipo == TIPO_PASTA ? kb_pasta(f, 1) : e.tamanho / 1024 + 1;
    }
    return kb;
}

/* MB de la partición del final: SAGUI-CONF (16), o la raíz (el doble de lo que ocupa, y al menos 128). */
static uint32_t mb_ultima(void)
{
    if (!modo_raiz()) return CONF_MB;
    uint32_t mb = (kb_raiz() / 1024 + 1) * 2 + 32;
    return mb < RAIZ_MIN_MB ? RAIZ_MIN_MB : mb;
}

/* ------------------------------------------------------------ el plan */

static bool planejar(plano_t *p, char *erro, int max)
{
    info_disco_t d;
    if (!achar_origem(p->origem, sizeof p->origem)) {
        txt(erro, max, "no se sabe de qué disco arrancó el sistema: no hay de dónde copiarlo "
                       "(si arrancó de un CD, su lector no se ha encontrado: mira \"discos\" y el log [ATAPI])");
        return false;
    }
    info_disco_t o;
    p->desde_cd = info_de(p->origem, &o) && (o.flags & DISCO_CD);
    if (!info_de(p->destino, &d)) { txt(erro, max, "no existe el disco %s", p->destino); return false; }
    char por[96];
    if (!destino_valido(&d, por, sizeof por)) { txt(erro, max, "no se instala en %s: %s", p->destino, por); return false; }
    if (compara_texto(p->origem, p->destino) == 0) { txt(erro, max, "%s es el disco de arranque", p->destino); return false; }
    /* La cabecera y el MBR del origen. D270: si el sistema arrancó de un disco instalado con GPT, su
     * cabecera está en el primer sector de la partición de SaguiOS (el kernel dice cuál) y el LBA 0
     * es el MBR protector: el código de arranque por BIOS se toma del ramdisk. */
    info_bloco_t bo;
    p->cab_origem = blocos_info(p->origem, &bo) == 0 && bo.cab_lba ? bo.cab_lba : 1;
    if (blocos_ler(p->origem, p->cab_origem, 1, p->cab) < 0 || le32(p->cab) != CAB_ASSINATURA) {
        txt(erro, max, "la cabecera de arranque de %s no se puede leer", p->origem);
        return false;
    }
    bool mbr_ok = false;
    if (p->cab_origem == 1) mbr_ok = blocos_ler(p->origem, 0, 1, p->mbr_origem) == 0;
    else {
        int fd = abrir(MBR_ORIGEM, ABRIR_LER);
        if (fd >= 0) { mbr_ok = ler(fd, p->mbr_origem, 512) == 512 && p->mbr_origem[510] == 0x55 && p->mbr_origem[511] == 0xAA; fechar(fd); }
    }
    p->blob_src = le32(p->cab + 8);
    uint32_t total = le32(p->cab + 48);
    /* D392: «arranque etapa2» o «arranque confirmar» pueden haber dejado la etapa 2 o el kernel en otro
     * sitio de la partición (detrás del ramdisk): se copia desde la primera de las tres partes hasta el
     * final de la última. Las ranuras del kernel de prueba y del último bueno (bytes 256-511) no se copian
     * (van a cero abajo): el disco nuevo arranca el kernel original. */
    static const int partes[3] = { 8, 16, 32 };   /* CAB_E2_LBA, CAB_K_LBA, CAB_R_LBA (y sus sectores detrás) */
    for (int k = 0; k < 3; k++) {
        uint32_t ini = le32(p->cab + partes[k]), n = le32(p->cab + partes[k] + 4);
        if (ini > p->cab_origem && ini < p->blob_src) p->blob_src = ini;
        if (ini + n > total && n < 1024u * MB) total = ini + n;
    }
    memset(p->cab + 256, 0, 256);
    if (p->blob_src <= p->cab_origem || total <= p->blob_src || total - p->blob_src > 1024u * MB) {
        txt(erro, max, "la cabecera de arranque de %s es incoherente", p->origem);
        return false;
    }
    p->blob_set = total - p->blob_src;
    uint32_t sys_mb = (p->blob_set * 2 + MB - 1) / MB;
    if (sys_mb < 64) sys_mb = 64;

    pt_tabela_t t;
    int r = pt_ler(p->destino, &t);
    if (r < 0) { txt(erro, max, "no se puede leer %s: %s", p->destino, nome_erro(r)); return false; }
    p->gpt = t.esquema == PT_GPT;
    p->perde[0] = 0;
    p->aviso[0] = 0;
    /* D266: la tabla que se creará, y la ESP. */
    p->tabela_auto = p->tabela == T_AUTO;
    if (p->tabela == T_AUTO) p->tabela = p->modo == M_ENTERO ? tabela_automatica(d.setores) : T_MBR;   /* D270: una GPT, solo en el disco entero */
    /* D283: en un NVMe de bloques de 4096 el LBA 1 del arranque por BIOS no existe (la BIOS no arranca de NVMe) y el cargador
     * UEFI busca la cabecera en la partición de SaguiOS de una GPT: allí solo se instala con GPT. */
    if (d.flags & DISCO_BLOCO4K) {
        if (p->tabela_auto && p->modo == M_ENTERO) p->tabela = T_GPT;
        if (p->tabela != T_GPT) { txt(erro, max, "%s tiene bloques de 4096 bytes: solo se instala con GPT, en el disco entero (--gpt)", p->destino); return false; }
    }
    if (p->tabela == T_MBR && !mbr_ok) {
        txt(erro, max, "no se encuentra el código de arranque por BIOS (%s): instala con --gpt (arranque UEFI)", MBR_ORIGEM);
        return false;
    }
    if (p->tabela == T_GPT && p->modo != M_ENTERO) { txt(erro, max, "una GPT solo se crea en el disco entero (no en un hueco ni sustituyendo una partición)"); return false; }
    if (p->tabela == T_GPT) { p->jogos = p->apps = p->copiar_jogos = false; p->esp = true; }
    p->efi_ok = efi_disponivel();
    if (p->esp && !p->efi_ok) {
        if (p->tabela == T_MBR) {
            p->esp = false;
            txt(p->aviso, sizeof p->aviso, "no hay cargador UEFI en " EFI_ORIGEM ": se instala solo para BIOS, sin partición EFI");
        } else
            txt(p->aviso, sizeof p->aviso, "no hay cargador UEFI en " EFI_ORIGEM ": la ESP queda vacía y el disco GPT no arrancará hasta que copies BOOTX64.EFI en EFI/BOOT");
    }
    uint32_t esp_set = (p->tabela == T_GPT && d.setores >= 1024u * MB ? 256u : 64u) * MB;
    if (p->esp && p->efi_ok && kb_pasta(EFI_ORIGEM, 0) > esp_set / 2 - 4096) { txt(erro, max, "el cargador UEFI de " EFI_ORIGEM " no cabe en la partición EFI (%u MB)", esp_set / MB); return false; }
    uint32_t ini, fim;
    if (p->modo == M_ENTERO) {
        p->sys_ini = 1;
        p->blob_dst = 1 + (p->blob_src - p->cab_origem);   /* la cabecera en el LBA 1 y el resto detrás, como en el origen */
        ini = 1;
        fim = t.setores / MB * MB;
        if (t.esquema == PT_MBR || (t.esquema == PT_GPT && !t.gpt_mala)) {
            /* D256: ¿ya hay una SAGUI-CONF (reinstalación)? Su contenido se conserva (también en una GPT, D266).
             * D379: lo mismo con una SAGUI-RAIZ (su /etc cambiado y su /root) y SAGUI-DATOS se deja entera. */
            p->conf_vieja[0] = p->raiz_vieja[0] = p->home_vieja[0] = 0;
            p->home_conservar = false;
            for (int i = 0; i < 4 + t.nlog; i++) {
                const pt_part_t *x = i < 4 ? &t.prim[i] : &t.log[i - 4];
                char n[16];
                info_disco_t q;
                if (!x->tipo || pt_tipo_extendida(x->tipo)) continue;
                pt_nome_particao(p->destino, i < 4 ? i + 1 : i + 1, n, sizeof n);
                if (!info_de(n, &q) || !q.suportado) continue;
                if (compara_texto(q.rotulo, "SAGUI-CONF") == 0 && !p->conf_vieja[0])
                    copia_texto(p->conf_vieja, n, sizeof p->conf_vieja);
                if (compara_texto(q.rotulo, "SAGUI-RAIZ") == 0 && !p->raiz_vieja[0])
                    copia_texto(p->raiz_vieja, n, sizeof p->raiz_vieja);
                if (compara_texto(q.rotulo, "SAGUI-DATOS") == 0 && !p->home_vieja[0] && !p->formatear_home) {
                    if (comeca_com(q.tipo_fs, "ext")) p->fs_home = PA_FS_EXT2;
                    else if (compara_texto(q.tipo_fs, "fat32") == 0) p->fs_home = PA_FS_FAT32;
                    else { txt(erro, max, "%s (SAGUI-DATOS) es %s: no se sabe conservarla; usa --formatear-home para borrarla", n, q.formato); return false; }
                    copia_texto(p->home_vieja, n, sizeof p->home_vieja);
                    p->home_vieja_ini = x->inicio;
                    p->home_vieja_set = x->setores;
                    p->home_conservar = true;
                }
            }
            /* D379: la SAGUI-DATOS se conserva solo si su sitio sirve tal cual (las tablas de SaguiOS van a 1 MB):
             * nunca se mueve ni se recorta. Si no, no se instala sin --formatear-home (nada se borra sin pedirlo). */
            if (p->home_conservar && (p->home_vieja_ini % MB || p->home_vieja_set % MB || p->home_vieja_set < 16u * MB)) {
                txt(erro, max, "la SAGUI-DATOS de %s (%s) no está alineada a 1 MB: no se puede conservar en su sitio; "
                               "cópiala a otro disco y usa «instalar ... --formatear-home» en el Terminal", p->destino, p->home_vieja);
                return false;
            }
            for (int i = 0; i < 4; i++) if (t.prim[i].tipo) {
                char n[16], x[80], tm[16];
                info_disco_t q;
                pt_nome_particao(p->destino, i + 1, n, sizeof n);
                if (p->home_conservar && compara_texto(n, p->home_vieja) == 0) continue;   /* D379: se conserva */
                tamanho(t.prim[i].setores, tm, sizeof tm);
                if (info_de(n, &q) && q.suportado) txt(x, sizeof x, "%s%s (%s, %s \"%s\")", p->perde[0] ? ", " : "", n, tm, q.formato, q.rotulo);
                else txt(x, sizeof x, "%s%s (%s, %s)", p->perde[0] ? ", " : "", n, tm, pt_nome_tipo(t.prim[i].tipo));
                junta_texto(p->perde, x, sizeof p->perde);
            }
            if (t.nlog) { char x[40]; txt(x, sizeof x, " y %d lógica%s", t.nlog, t.nlog == 1 ? "" : "s"); junta_texto(p->perde, x, sizeof p->perde); }
            if (p->home_conservar) { char x[80]; txt(x, sizeof x, " (salvo %s, SAGUI-DATOS: /home se conserva)", p->home_vieja); junta_texto(p->perde, x, sizeof p->perde); }
            if (t.esquema == PT_GPT && t.ngpt > 4) { char x[48]; txt(x, sizeof x, " y %d más", t.ngpt - 4); junta_texto(p->perde, x, sizeof p->perde); }
            if (t.esquema == PT_GPT && p->perde[0]) { char x[48]; txt(x, sizeof x, " (todo en una GPT)"); junta_texto(p->perde, x, sizeof p->perde); }
        } else if (t.esquema == PT_GPT) txt(p->perde, sizeof p->perde, "toda la GPT (dañada) y lo que contenga");
        else if (t.esquema == PT_VOLUME) txt(p->perde, sizeof p->perde, "el volumen %s que ocupa todo el disco", d.formato);
        if (!p->perde[0]) copia_texto(p->perde, "nada (el disco está vacío)", sizeof p->perde);
    if (p->tabela == T_GPT) {   /* D266: ESP, SaguiOS, /home y SAGUI-CONF, alineadas a 1 MiB, dentro de la zona utilizable */
        uint32_t blob_total = p->blob_src - p->cab_origem + p->blob_set;
        uint32_t smb = (blob_total * 2 + MB - 1) / MB;
        if (smb < 64) smb = 64;
        p->esp_ini = MB; p->esp_set = esp_set;
        p->sys_ini = p->esp_ini + p->esp_set;
        p->sys_set = smb * MB;
        p->blob_dst = p->sys_ini + (p->blob_src - p->cab_origem);   /* la cabecera va en el primer sector de la partición */
        uint32_t fim_s = p->sys_ini + p->sys_set;   /* el final del sistema */
        uint32_t fim_g = (t.setores - ((d.flags & DISCO_BLOCO4K) ? 41u : 33u)) / MB * MB;   /* D283: en 4096 la GPT final ocupa 5 bloques de 4096 */
        p->conf_set = mb_ultima() * MB;   /* D379: o SAGUI-RAIZ */
        if (p->home_conservar) {   /* D379: la SAGUI-DATOS de antes, en su sitio */
            if (p->sin_home) { txt(erro, max, "--sin-home borraría la SAGUI-DATOS que ya hay (%s): usa también --formatear-home", p->home_vieja); return false; }
            p->home_ini = p->home_vieja_ini;
            p->home_set = p->home_vieja_set;
            if (p->home_vieja_ini >= fim_s + p->conf_set) { p->conf_ini = fim_s; p->home_ao_fim = true; return true; }   /* D388: delante */
            if (p->home_vieja_ini < fim_s || p->home_vieja_ini + p->home_vieja_set + p->conf_set > fim_g) {
                txt(erro, max, "la SAGUI-DATOS que ya hay (%s) no deja sitio en su lugar para el sistema y %s: "
                               "cópiala a otro disco y usa «instalar ... --formatear-home» en el Terminal", p->home_vieja, modo_raiz() ? "SAGUI-RAIZ" : "SAGUI-CONF");
                return false;
            }
            p->conf_ini = p->home_ini + p->home_set;   /* la disposición de antes: detrás de /home */
            return true;
        }
        if (fim_g < fim_s + p->conf_set + (p->sin_home ? 0u : 16u * MB)) { txt(erro, max, "no cabe: hacen falta al menos %u MB para ESP, sistema, configuración%s", (fim_s + p->conf_set) / MB + (p->sin_home ? 0u : 16u), p->sin_home ? "" : " y /home"); return false; }
        /* D388: la configuración (o la raíz) justo detrás del sistema y /home la última, hasta el final */
        p->conf_ini = fim_s;
        p->home_ini = fim_s + p->conf_set;
        p->home_ao_fim = true;
        p->home_set = p->sin_home ? 0 : fim_g - p->home_ini;
        if (!p->sin_home && p->home_mb && p->home_mb * MB < p->home_set) p->home_set = p->home_mb * MB;   /* D318 */
        if (p->home_set > 0xFFFFFFFFu - MB) p->home_set = 0xFFFFFFFFu - MB;
        p->home_set = p->home_set / MB * MB;
            return true;
    }
        p->sys_set = sys_mb * MB - 1;
        p->ext_ini = sys_mb * MB;
        if (p->esp) { p->esp_ini = p->ext_ini; p->esp_set = esp_set; p->ext_ini += esp_set; }
    } else {
        if (t.esquema != PT_MBR && t.esquema != PT_SEM_TABELA) {
            txt(erro, max, "%s no tiene tabla MBR: solo se puede instalar en el disco entero", p->destino);
            return false;
        }
        if (p->reduzir) {   /* D318: «junto a lo que hay»: el hueco sale de encoger una partición */
            pt_part_t *x = pt_achar(&t, p->reduzir_part);
            char n[16], e[160], tp[16];
            info_disco_t q;
            if (!x || pt_tipo_extendida(x->tipo) || x->tipo == 0xDA || x->tipo == 0xEF) { txt(erro, max, "esa partición no se puede reducir"); return false; }
            pt_nome_particao(p->destino, p->reduzir_part, n, sizeof n);
            if (x->tipo == 0x07) { txt(erro, max, "%s es NTFS: SaguiOS no escribe en NTFS y no la reduce (redúcela desde Windows y usa el espacio libre)", n); return false; }
            uint32_t ocupa = fs_tamanho(n, tp, sizeof tp);
            if (!ocupa) { txt(erro, max, "%s no es FAT32 ni ext2: SaguiOS no sabe reducirla", n); return false; }
            uint32_t min = fs_minimo(n);
            if (!min || p->reduzir_set < min) { txt(erro, max, "%s no se puede reducir por debajo de %u MB sin mover datos", n, min / MB); return false; }
            p->reduzir_antes = x->setores;
            if (p->reduzir_set >= x->setores) { txt(erro, max, "el tamaño nuevo de %s tiene que ser menor que el de ahora (%u MB)", n, x->setores / MB); return false; }
            if (pt_redimensionar(&t, p->reduzir_part, p->reduzir_set, e, sizeof e) < 0) { txt(erro, max, "%s: %s", n, e); return false; }
            x = pt_achar(&t, p->reduzir_part);
            p->reduzir_set = x->setores;
            p->hueco_ini = alinhar_cima(x->inicio + x->setores);
            if (p->modo == M_ENTERO || p->modo == M_PARTICION) p->modo = M_HUECO;
            tamanho(p->reduzir_antes, e, 16);
            char d2[16];
            tamanho(p->reduzir_set, d2, sizeof d2);
            txt(p->reduzir_txt, sizeof p->reduzir_txt, "%s (%s%s%s%s) se reduce de %s a %s: sus archivos se conservan", n, tp,
                info_de(n, &q) && q.rotulo[0] ? " \"" : "", info_de(n, &q) ? q.rotulo : "", info_de(n, &q) && q.rotulo[0] ? "\"" : "", e, d2);
        }
        if (p->modo == M_PARTICION) {
            pt_part_t *x = pt_achar(&t, p->particao);
            if (!x || p->particao > 4) { txt(erro, max, "elige una partición primaria (1 a 4)"); return false; }
            char n[16], tm[16];
            info_disco_t q;
            pt_nome_particao(p->destino, p->particao, n, sizeof n);
            tamanho(x->setores, tm, sizeof tm);
            if (pt_tipo_extendida(x->tipo)) txt(p->perde, sizeof p->perde, "%s (extendida, %s) y sus %d lógicas", n, tm, t.nlog);
            else if (info_de(n, &q) && q.suportado) txt(p->perde, sizeof p->perde, "%s (%s, %s \"%s\")", n, tm, q.formato, q.rotulo);
            else txt(p->perde, sizeof p->perde, "%s (%s, %s)", n, tm, pt_nome_tipo(x->tipo));
            p->hueco_ini = alinhar_cima(x->inicio);
            char e[120];
            if (pt_apagar(&t, p->particao, e, sizeof e) < 0) { txt(erro, max, "%s", e); return false; }
        }
        if (pt_extendida(&t) >= 0) {
            txt(erro, max, "%s ya tiene una partición extendida: instala en el disco entero o bórrala antes", p->destino);
            return false;
        }
        int libres = 0;
        for (int i = 0; i < 4; i++) if (!t.prim[i].tipo) libres++;
        if (libres < (p->esp ? 3 : 2)) { txt(erro, max, "hacen falta %s entradas libres en la tabla de %s (SaguiOS%s y la extendida)", p->esp ? "tres" : "dos", p->destino, p->esp ? ", EFI" : ""); return false; }
        for (int i = 0; i < 4; i++)
            if (t.prim[i].tipo && t.prim[i].inicio <= 1) { txt(erro, max, "la partición %d empieza en el sector 1, donde va la cabecera de arranque", i + 1); return false; }
        pt_livre_t v[24];
        int n = pt_livres(&t, v, 24), k = -1;
        for (int i = 0; i < n; i++)
            if (!v[i].logica && p->hueco_ini >= v[i].inicio && p->hueco_ini < v[i].inicio + v[i].setores) k = i;
        if (k < 0) { txt(erro, max, "no hay un hueco libre en esa posición de %s", p->destino); return false; }
        ini = v[k].inicio;
        fim = v[k].inicio + v[k].setores;
        p->sys_ini = ini;
        p->blob_dst = ini;
        p->sys_set = sys_mb * MB;
        p->ext_ini = ini + sys_mb * MB;
        if (p->esp) { p->esp_ini = p->ext_ini; p->esp_set = esp_set; p->ext_ini += esp_set; }
        if (!p->perde[0]) copia_texto(p->perde, "nada: solo se usa espacio libre", sizeof p->perde);
    }
    if (p->ext_ini >= fim) { txt(erro, max, "no cabe: SaguiOS necesita al menos %u MB más espacio para los datos", sys_mb); return false; }
    uint32_t ult = mb_ultima();   /* D379: SAGUI-CONF, o SAGUI-RAIZ con la raíz en disco */
    uint32_t disp;
    p->home_ao_fim = true;   /* D388: /home la última lógica: crece luego sin mover nada */
    if (p->home_conservar && p->modo == M_ENTERO && p->home_vieja_ini >= p->ext_ini + (3 + ult) * MB &&
        p->home_vieja_ini + p->home_vieja_set <= fim) {
        /* D388: la SAGUI-DATOS de antes se queda donde está y las demás lógicas van delante de ella (la
         * disposición nueva; también la de un disco instalado así): sitio entre la extendida y su EBR. */
        p->ext_set = fim - p->ext_ini;
        disp = (p->home_vieja_ini - MB - p->ext_ini) / MB;
        disp -= 1 + ult;  /* el EBR de la primera (SAGUI-CONF o SAGUI-RAIZ) y ella */
    } else if (p->home_conservar) {
        /* D379: la SAGUI-DATOS de antes (la primera lógica, disposición de antes de la v8.5.4.10r2) se queda donde
         * está: la extendida empieza en su EBR (1 MB antes; lo que quede entre el sistema y ella no se usa) y el
         * resto de lógicas van detrás de ella. */
        p->home_ao_fim = false;
        if (!p->aviso[0])
            txt(p->aviso, sizeof p->aviso, "la SAGUI-DATOS que se conserva (%s) está la primera: queda la disposición de antes y /home no se "
                                          "podrá ampliar luego; para la nueva, copia /home a otro disco e instala con --formatear-home", p->home_vieja);
        if (p->modo != M_ENTERO || p->home_vieja_ini < p->ext_ini + MB || p->home_vieja_ini + p->home_vieja_set >= fim) {
            txt(erro, max, "la SAGUI-DATOS que ya hay (%s) no deja sitio en su lugar para el sistema: cópiala a otro disco y usa «instalar ... --formatear-home» en el Terminal",
                p->home_vieja);
            return false;
        }
        p->ext_ini = p->home_vieja_ini - MB;
        p->ext_set = fim - p->ext_ini;
        disp = (fim - p->home_vieja_ini - p->home_vieja_set) / MB;
        if (disp < 1 + ult) { txt(erro, max, "no cabe %s (%u MB) detrás de la SAGUI-DATOS que se conserva (%s)", modo_raiz() ? "SAGUI-RAIZ" : "SAGUI-CONF", ult, p->home_vieja); return false; }
        disp -= 1 + ult;  /* el EBR de la última y ella */
    } else {
        p->ext_set = fim - p->ext_ini;
        /* Los datos: /home se queda con lo que sobre (o lo pedido); /jogos y /apps según el espacio (o lo
         * pedido); /tmp y /logs (D318) con lo pedido. Cada lógica gasta 1 MB de EBR. */
        disp = p->ext_set / MB;
        if (disp < 2 + ult + 16) { txt(erro, max, "no cabe: falta sitio para %s (%u MB) y /home", modo_raiz() ? "SAGUI-RAIZ" : "SAGUI-CONF", ult); return false; }
        disp -= 2 + ult;      /* los EBR de /home y SAGUI-CONF, y D256: SAGUI-CONF, la última de las lógicas */
    }
    p->conf_set = ult * MB;
    if (modo_raiz()) p->apps = false;   /* D379: /apps va dentro de SAGUI-RAIZ */
    uint32_t tm = 0, lg = 0;
    if (p->tmp) { tm = p->tmp_mb ? p->tmp_mb : 256; disp = disp > tm + 1 ? disp - tm - 1 : 0; }
    if (p->logs) { lg = p->logs_mb ? p->logs_mb : 128; disp = disp > lg + 1 ? disp - lg - 1 : 0; }
    uint32_t jg = 0, ap = 0;
    uint32_t dados_apps = p->apps && ha_apps() ? kb_apps() / 1024 + 1 : 0;
    if (p->apps && p->apps_mb) {
        ap = p->apps_mb;
        if (ap < dados_apps + 16) { txt(erro, max, "/apps necesita al menos %u MB (lo que ocupan las aplicaciones más 16)", dados_apps + 16); return false; }
        disp = disp > 1 ? disp - 1 : 0;
    } else if (p->apps && disp >= 16 + 40 + 40) {
        disp -= 1;
        ap = disp * 15 / 100; if (ap < 40) ap = 40; if (ap > 4096) ap = 4096;
        /* D194: al menos el doble de lo que hay en /apps más 16 MB, para instalar otras. */
        if (ap < dados_apps * 2 + 16) ap = dados_apps * 2 + 16;
    } else p->apps = false;
    /* Juegos (D181, D228): 800 MB, para meter desde el SaguiOS la versión completa de un
     * juego, o lo que quepa: como mucho la mitad de lo que queda tras /apps (el resto es
     * para /home). Nunca menos del doble de lo que se copia más 8 MB (o 32 MB). */
    if (p->jogos) {
        uint32_t dados = kb_jogos(p->copiar_jogos && ha_jogos()) / 1024 + 1;
        uint32_t minimo = dados * 2 + 8;
        if (minimo < 32) minimo = 32;
        if (p->jogos_mb) {
            jg = p->jogos_mb;
            if (jg < dados + 8) { txt(erro, max, "la partición de juegos necesita al menos %u MB", dados + 8); return false; }
            disp = disp > 1 ? disp - 1 : 0;
        } else {
            uint32_t resto = disp > ap + 1 ? disp - ap - 1 : 0;
            jg = JOGOS_INSTALAR_MB;
            if (jg < minimo) jg = minimo;
            if (jg > (p->home_conservar ? resto : resto / 2)) jg = p->home_conservar ? resto : resto / 2;   /* D379: /home ya está */
            if (jg < minimo) { p->jogos = false; p->copiar_jogos = false; jg = 0; }
            else disp -= 1;
        }
    }
    /* Un FAT32 de SaguiOS necesita al menos 34 MB (formatacao.c). */
    struct { bool usa; int fs; uint32_t mb; const char *nome; } fat[] = {
        { p->apps, p->fs_apps, ap, "/apps" }, { p->jogos, p->fs_jogos, jg, "juegos" },
        { p->tmp, p->fs_tmp, tm, "/tmp" }, { p->logs, p->fs_logs, lg, "/logs" } };
    for (int i = 0; i < 4; i++)
        if (fat[i].usa && fat[i].fs == PA_FS_FAT32 && fat[i].mb < 34) { txt(erro, max, "%s en FAT32 necesita al menos 34 MB", fat[i].nome); return false; }
    uint32_t fixo = jg + ap;
    if (p->home_conservar) {   /* D379 */
        if (disp < fixo) { txt(erro, max, "no cabe detrás de la SAGUI-DATOS que se conserva: hacen falta %u MB más", fixo - disp); return false; }
        p->apps_set = ap * MB;
        p->jogos_set = jg * MB;
        p->tmp_set = tm * MB;
        p->logs_set = lg * MB;
        p->home_set = p->home_vieja_set;
        return true;
    }
    if (disp < fixo + 16) { txt(erro, max, "no cabe: hacen falta al menos %u MB más", fixo + 16 - disp); return false; }
    uint32_t hm = p->home_mb ? p->home_mb : disp - fixo;
    if (hm > disp - fixo) { txt(erro, max, "no cabe: /home puede tener como mucho %u MB con lo demás que se ha pedido", disp - fixo); return false; }
    if (hm < 16 || (p->fs_home == PA_FS_FAT32 && hm < 34)) { txt(erro, max, "/home necesita al menos %u MB", p->fs_home == PA_FS_FAT32 ? 34 : 16); return false; }
    p->apps_set = ap * MB;
    p->jogos_set = jg * MB;
    p->tmp_set = tm * MB;
    p->logs_set = lg * MB;
    p->home_set = hm * MB;
    if (p->home_set > 0xFFFFFFFFu - MB) p->home_set = 0xFFFFFFFFu - MB;
    return true;
}

static void descrever_plano(const plano_t *p, char *s, int max)
{
    char a[16], h[16], e[16], parte[96];
    tamanho(p->sys_set + 1, a, sizeof a);
    tamanho(p->home_set, h, sizeof h);
    tamanho(p->esp_set, e, sizeof e);
    txt(s, max, "SaguiOS %s", a);
    /* D318: cada partición de datos con su tamaño y su sistema de archivos */
    struct { bool usa; uint32_t set; int fs; const char *nome; } v[] = {
        { p->home_set != 0, p->home_set, p->fs_home, "/home" }, { p->tmp, p->tmp_set, p->fs_tmp, "/tmp" },
        { p->logs, p->logs_set, p->fs_logs, "/logs" }, { p->jogos, p->jogos_set, p->fs_jogos, "juegos" },
        { p->apps, p->apps_set, p->fs_apps, "/apps" } };
    for (int i = 0; i < 5; i++) {
        if (!v[i].usa) continue;
        tamanho(v[i].set, h, sizeof h);
        txt(parte, sizeof parte, "  |  %s %s (%s)", v[i].nome, h, v[i].fs == PA_FS_FAT32 ? "FAT32" : "ext2");
        junta_texto(s, parte, (size_t)max);
    }
    if (modo_raiz()) { tamanho(p->conf_set, h, sizeof h); txt(parte, sizeof parte, "  |  SAGUI-RAIZ %s (ext2)", h); junta_texto(s, parte, (size_t)max); }   /* D379 */
    else junta_texto(s, "  |  SAGUI-CONF 16 MB", (size_t)max);
    if (p->esp) { txt(parte, sizeof parte, "  |  EFI %s (FAT32)", e); junta_texto(s, parte, (size_t)max); }
    if (p->tabela == T_GPT) junta_texto(s, "  |  tabla GPT (UEFI)", (size_t)max);
}

/* ------------------------------------------------------------ la instalación */

typedef void (*informar_t)(int fase, int por_cento, const char *texto);
static informar_t informar;
static int fase_atual;
#define FASES 6
static const char *const nome_fase[FASES] = {
    "Preparar el disco (no arrancable mientras tanto)", "Crear y formatear las particiones", "Copiar el sistema",
    "Verificar lo copiado", "Datos: /home, juegos, /apps y SAGUI-CONF", "Hacer el disco arrancable" };

static void fase(int f, int pc, const char *t)
{
    fase_atual = f;
    if (informar) informar(f, pc, t);
}

static void prog_fmt(int pc, void *ctx) { (void)ctx; if (informar) informar(fase_atual, pc, NULL); }

/* Deja el destino sin cabecera: el MBR de SaguiOS dice "Cabecera invalida" y no sigue. */
static void marcar_nao_arrancavel(const char *disco)
{
    static const uint8_t zero[512];
    bool tinha = blocos_escrever(disco, 1, 1, zero) == 0;
    if (!tinha && blocos_reservar(disco, 0) == 0) { blocos_escrever(disco, 1, 1, zero); blocos_liberar(disco); }
    registrar("instalar: %s marcado como no arrancable", disco);
}

/* El código de arranque provisional: "int 18h" (la BIOS pasa al siguiente disco) y parar. */
/* D266: tras un fallo en una GPT no se toca el LBA 1 (es la cabecera de la GPT): se borra la cabecera
 * de arranque, que va en el primer sector de la partición de SaguiOS. */
static void marcar_nao_arrancavel_gpt(const plano_t *p, bool reservado)
{
    static const uint8_t zero[512];
    if (!reservado && blocos_reservar(p->destino, DBLOCO_CONF_GPT) < 0) return;
    blocos_escrever(p->destino, p->sys_ini, 1, zero);
    if (!reservado) blocos_liberar(p->destino);
    registrar("instalar: %s (GPT): cabecera de arranque borrada, no arrancable", p->destino);
}

static void mbr_provisional(uint8_t *s)
{
    memset(s, 0, 446);
    s[0] = 0xCD; s[1] = 0x18; s[2] = 0xF4; s[3] = 0xEB; s[4] = 0xFD;
}

static int copiar_blob(plano_t *p, bool verificar, char *erro, int max)
{
    enum { PASSO = 128 };
    uint8_t *a = aloca(PASSO * 512), *b = aloca(PASSO * 512);
    if (!a || !b) { if (a) libera(a); if (b) libera(b); return ERRO_SEM_MEMORIA; }
    int r = 0;
    for (uint32_t feito = 0; feito < p->blob_set && r == 0; ) {
        uint32_t q = p->blob_set - feito > PASSO ? PASSO : p->blob_set - feito;
        r = blocos_ler(p->origem, p->blob_src + feito, q, a);
        if (r < 0) { txt(erro, max, "error al leer %s (sector %u): %s", p->origem, p->blob_src + feito, nome_erro(r)); break; }
        if (!verificar) {
            r = blocos_escrever(p->destino, p->blob_dst + feito, q, a);
            if (r < 0) { txt(erro, max, "error al escribir %s (sector %u): %s", p->destino, p->blob_dst + feito, nome_erro(r)); break; }
        } else {
            r = blocos_ler(p->destino, p->blob_dst + feito, q, b);
            if (r < 0) { txt(erro, max, "error al releer %s (sector %u): %s", p->destino, p->blob_dst + feito, nome_erro(r)); break; }
            if (memcmp(a, b, q * 512) != 0) {
                txt(erro, max, "lo releído de %s no es igual al original (cerca del sector %u)", p->destino, p->blob_dst + feito);
                r = ERRO_FORMATO;
                break;
            }
        }
        feito += q;
        fase(fase_atual, (int)(feito / 64 * 100 / (p->blob_set / 64 + 1)), NULL);
    }
    libera(a);
    libera(b);
    return r;
}

/* ---- copia de archivos (los datos de juegos) ---- */
static uint32_t bytes_copiados, arquivos_copiados;

/* D282: la copia conserva dueño, grupo y permisos (el instalador corre como root).
 * En FAT32 (la ESP) no se puede y no importa. */
static void copiar_permisos(const char *de, const char *para)
{
    info_permisos_t p;
    if (permisos_arquivo(de, &p) < 0 || !p.com_donos) return;
    mudar_dono(para, (int)p.uid, (int)p.gid);
    mudar_permisos(para, p.modo);
}

static int copiar_arquivo(const char *de, const char *para, char *erro, int max)
{
    int fi = abrir(de, ABRIR_LER);
    if (fi < 0) { txt(erro, max, "no se puede abrir %s: %s", de, nome_erro(fi)); return fi; }
    int fo = abrir(para, ABRIR_ESCREVER | ABRIR_CRIAR | ABRIR_TRUNCAR);
    if (fo < 0) { fechar(fi); txt(erro, max, "no se puede crear %s: %s", para, nome_erro(fo)); return fo; }
    static uint8_t buf[32768], buf2[32768];
    int r = 0;
    uint32_t total = 0;
    for (;;) {
        int n = ler(fi, buf, sizeof buf);
        if (n < 0) { r = n; txt(erro, max, "error al leer %s", de); break; }
        if (!n) break;
        if (escrever_tudo(fo, buf, (unsigned)n) < 0) { r = ERRO_LIMITE; txt(erro, max, "error al escribir %s (¿lleno?)", para); break; }
        total += (uint32_t)n;
    }
    fechar(fi);
    fechar(fo);
    if (r < 0) return r;
    /* Verificación: se relee la copia y se compara con el original. */
    fi = abrir(de, ABRIR_LER);
    fo = abrir(para, ABRIR_LER);
    if (fi < 0 || fo < 0) { if (fi >= 0) fechar(fi); if (fo >= 0) fechar(fo); txt(erro, max, "no se puede releer %s", para); return ERRO_ACESSO; }
    for (;;) {
        int n = ler(fi, buf, sizeof buf), m = ler(fo, buf2, sizeof buf2);
        if (n != m || (n > 0 && memcmp(buf, buf2, (unsigned)n) != 0)) { r = ERRO_FORMATO; txt(erro, max, "la copia de %s no es igual al original", de); break; }
        if (n <= 0) break;
    }
    fechar(fi);
    fechar(fo);
    if (r == 0) copiar_permisos(de, para);
    bytes_copiados += total;
    arquivos_copiados++;
    return r;
}

static int copiar_pasta(const char *de, const char *para, char *erro, int max, int nivel)
{
    if (nivel > 12) return 0;
    criar_pasta(para);
    copiar_permisos(de, para);
    entrada_pasta_t e;
    for (int i = 0; listar(de, i, &e) > 0; i++) {
        if (compara_texto(e.nome, ".") == 0 || compara_texto(e.nome, "..") == 0) continue;
        /* La lost+found del ext2 de origen no se copia: el formateo ya hace la suya. */
        if (nivel == 0 && compara_texto(e.nome, "lost+found") == 0) continue;
        char a[256], b[256];
        caminho_juntar(a, sizeof a, de, e.nome);
        caminho_juntar(b, sizeof b, para, e.nome);
        if (e.tipo != TIPO_PASTA && e_modelo_ia(e.nome) && e_do_sistema(a)) continue;   /* D380: no dentro del sistema */
        int r = e.tipo == TIPO_PASTA ? copiar_pasta(a, b, erro, max, nivel + 1) : copiar_arquivo(a, b, erro, max);
        if (r < 0) return r;
        fase(fase_atual, (int)(arquivos_copiados % 100), NULL);
    }
    return 0;
}

static int escrever_texto_arquivo(const char *caminho, const char *t)
{
    int fd = abrir(caminho, ABRIR_ESCREVER | ABRIR_CRIAR | ABRIR_TRUNCAR);
    if (fd < 0) return fd;
    int r = escrever_tudo(fd, t, (unsigned)tam_texto(t));
    fechar(fd);
    return r < 0 ? r : 0;
}

/* ---- D318: copiar la configuración de la sesión en vivo y escribir las opciones ---- */
static int escrever_texto_arquivo(const char *caminho, const char *t);

/* ¿Existe la ruta? */
static bool existe(const char *c) { info_arquivo_t i; return info_arquivo(c, &i) == 0; }

/* KB de un archivo o una carpeta (0 si no existe). */
static uint32_t kb_de(const char *c)
{
    info_arquivo_t i;
    if (info_arquivo(c, &i) < 0) return 0;
    return i.tipo == TIPO_PASTA ? kb_pasta(c, 0) : i.tamanho / 1024 + 1;
}

/* Lo que va en «preferencias»: /home/.config sin lo que tiene su propia casilla. */
static bool conf_propia(const char *nome)
{
    static const char *const v[] = { "wifi.conf", "correo", "correo.libreta", "agentes", "ia" };
    for (unsigned i = 0; i < sizeof v / sizeof v[0]; i++) if (compara_texto(nome, v[i]) == 0) return true;
    return false;
}

/* KB que se copiarían con cada casilla (para la ventana y el resumen). */
static uint32_t kb_copia(unsigned cc)
{
    uint32_t kb = 0;
    entrada_pasta_t e;
    char c[256];
    if (cc & CC_PREFS)
        for (int i = 0; listar("/home/.config", i, &e) > 0; i++) {
            if (e.nome[0] == '.' && (!e.nome[1] || e.nome[1] == '.')) continue;
            if (conf_propia(e.nome)) continue;
            caminho_juntar(c, sizeof c, "/home/.config", e.nome);
            kb += kb_de(c);
        }
    if (cc & CC_WIFI) kb += kb_de("/home/.config/wifi.conf");
    if (cc & CC_SSH) kb += kb_de("/home/.ssh");
    if (cc & CC_CORREO) kb += kb_de("/home/.config/correo") + kb_de("/home/.config/correo.libreta") + kb_de("/home/correo");
    if (cc & CC_IA) {
        kb += kb_de("/home/.config/agentes") + kb_de("/home/.config/ia");
        if (!(cc & CC_IA_CHAVE)) { uint32_t k = kb_de("/home/.config/ia/chave"); kb = kb > k ? kb - k : 0; }
    }
    if (cc & CC_DOCS)
        for (int i = 0; listar("/home", i, &e) > 0; i++) {
            if (e.nome[0] == '.' || compara_texto(e.nome, "lost+found") == 0 || compara_texto(e.nome, "correo") == 0) continue;
            caminho_juntar(c, sizeof c, "/home", e.nome);
            kb += kb_de(c);
        }
    return kb;
}

/* Copia un archivo o una carpeta de /home (rel = ".ssh", ".config/wifi.conf"...) al /home nuevo. */
static int copiar_rel(const char *ponto, const char *rel, char *erro, int max)
{
    char de[160], para[160];
    caminho_juntar(de, sizeof de, "/home", rel);
    caminho_juntar(para, sizeof para, ponto, rel);
    info_arquivo_t i;
    if (info_arquivo(de, &i) < 0) return 0;
    return i.tipo == TIPO_PASTA ? copiar_pasta(de, para, erro, max, 1) : copiar_arquivo(de, para, erro, max);
}

static uint32_t arquivos_conf;
static int copiar_configuracao(plano_t *p, const char *ponto, char *erro, int max)
{
    if (!p->copiar_conf) return 0;
    uint32_t antes = arquivos_copiados;
    int r = 0;
    char c[160];
    caminho_juntar(c, sizeof c, ponto, ".config");
    criar_pasta(c);
    entrada_pasta_t e;
    if (p->copiar_conf & CC_PREFS) {
        fase(fase_atual, 0, "Copiando las preferencias (/home/.config)...");
        for (int i = 0; r == 0 && listar("/home/.config", i, &e) > 0; i++) {
            if ((e.nome[0] == '.' && (!e.nome[1] || e.nome[1] == '.')) || conf_propia(e.nome)) continue;
            char rel[96];
            txt(rel, sizeof rel, ".config/%s", e.nome);
            r = copiar_rel(ponto, rel, erro, max);
        }
    }
    if (r == 0 && (p->copiar_conf & CC_WIFI)) r = copiar_rel(ponto, ".config/wifi.conf", erro, max);
    if (r == 0 && (p->copiar_conf & CC_SSH)) { fase(fase_atual, 0, "Copiando las claves SSH (/home/.ssh)..."); r = copiar_rel(ponto, ".ssh", erro, max); }
    if (r == 0 && (p->copiar_conf & CC_CORREO)) {
        fase(fase_atual, 0, "Copiando las cuentas de correo...");
        if ((r = copiar_rel(ponto, ".config/correo", erro, max)) == 0 && (r = copiar_rel(ponto, ".config/correo.libreta", erro, max)) == 0)
            r = copiar_rel(ponto, "correo", erro, max);
    }
    if (r == 0 && (p->copiar_conf & CC_IA)) {
        fase(fase_atual, 0, "Copiando los agentes de IA y su configuración...");
        if ((r = copiar_rel(ponto, ".config/agentes", erro, max)) == 0) {
            caminho_juntar(c, sizeof c, ponto, ".config/ia");
            criar_pasta(c);
            for (int i = 0; r == 0 && listar("/home/.config/ia", i, &e) > 0; i++) {
                if (e.nome[0] == '.' && (!e.nome[1] || e.nome[1] == '.')) continue;
                if (compara_texto(e.nome, "chave") == 0 && !(p->copiar_conf & CC_IA_CHAVE)) continue;   /* la clave de la API, solo si se pide */
                char rel[96];
                txt(rel, sizeof rel, ".config/ia/%s", e.nome);
                r = copiar_rel(ponto, rel, erro, max);
            }
        }
    }
    if (r == 0 && (p->copiar_conf & CC_DOCS)) {
        fase(fase_atual, 0, "Copiando los documentos de /home...");
        for (int i = 0; r == 0 && listar("/home", i, &e) > 0; i++) {
            if (e.nome[0] == '.' || compara_texto(e.nome, "lost+found") == 0 || compara_texto(e.nome, "correo") == 0
                || compara_texto(e.nome, "leeme.txt") == 0) continue;
            r = copiar_rel(ponto, e.nome, erro, max);
        }
    }
    arquivos_conf = arquivos_copiados - antes;
    registrar("instalar: configuración copiada (%x): %u archivos", p->copiar_conf, arquivos_conf);
    return r;
}

/* Cambia (o añade) "clave=valor" en un archivo de líneas; el resto se conserva. */
static int fixar_linha(const char *caminho, const char *chave, const char *valor, char sep)
{
    char novo[4096];
    int k = 0;
    bool feito = false;
    int fd = abrir(caminho, ABRIR_LER);
    if (fd >= 0) {
        unsigned tam;
        char *b = ler_todo_fd(fd, &tam);
        fechar(fd);
        if (b) {
            int n = (int)tam_texto(chave);
            for (char *l = b; *l && k < (int)sizeof novo - 200; ) {
                char *f = acha_char(l, '\n');
                int len = f ? (int)(f - l) : (int)tam_texto(l);
                bool esta = len > n && memcmp(l, chave, (unsigned)n) == 0 && l[n] == sep;
                if (esta && !feito) { k += formatar_texto(novo + k, sizeof novo - (size_t)k, "%s%c%s\n", chave, sep, valor); feito = true; }
                else if (!esta && len < (int)sizeof novo - 200 - k) { memcpy(novo + k, l, (unsigned)len); k += len; novo[k++] = '\n'; }
                l += len;
                if (*l == '\n') l++;
            }
            libera(b);
        }
    }
    if (!feito) k += formatar_texto(novo + k, sizeof novo - (size_t)k, "%s%c%s\n", chave, sep, valor);
    fd = abrir(caminho, ABRIR_ESCREVER | ABRIR_CRIAR | ABRIR_TRUNCAR);
    if (fd < 0) return fd;
    int r = escrever_tudo(fd, novo, (unsigned)k);
    fechar(fd);
    return r < 0 ? r : 0;
}

/* El texto de /etc/zona para una zona de la tabla. */
static bool texto_zona(const char *nome, char *t, int max)
{
    const zona_info_t *z = zona_achar(nome);
    if (!z) return false;
    txt(t, max, "# Zona horaria de SaguiOS (la escribió el instalador; se cambia con \"zona\", D080).\n"
                "zona=%s\ntz=%s\nformato=24\n", z->nome, z->tz);
    return true;
}

/* D371: la cuenta de la persona (la principal, uid 1000): sagui salvo que se elija otro nombre. */
static const char *conta_de(const plano_t *p) { return p->conta[0] ? p->conta : "sagui"; }
static bool conta_e_sagui(const plano_t *p) { return compara_texto(conta_de(p), "sagui") == 0; }

/* D371: ¿nombre válido para la cuenta? [a-z0-9_-]{1,31}, que no sea root, servicio ni admin. */
static bool nome_conta_valido(const char *n)
{
    int k = 0;
    for (; n[k]; k++)
        if (!((n[k] >= 'a' && n[k] <= 'z') || (n[k] >= '0' && n[k] <= '9') || n[k] == '_' || n[k] == '-')) return false;
    return k > 0 && k < 32 && compara_texto(n, "root") != 0 && compara_texto(n, "servicio") != 0 &&
           compara_texto(n, "admin") != 0;
}

/* D371: /etc/usuarios con la cuenta elegida como la principal (uid 1000, /home/<nombre>): sin la línea de
 * sagui ni otra con el uid 1000; el resto (de una SAGUI-CONF conservada) se queda. */
static int usuarios_com_conta(const plano_t *p, const char *arq)
{
    static char novo[4096];
    int k = formatar_texto(novo, sizeof novo, "# /etc/usuarios - las cuentas de SaguiOS (D255, D371). nombre:uid:gid:carpeta:shell:descripción\n");
    bool tem_root = false, tem_serv = false;
    int fd = abrir(arq, ABRIR_LER);
    if (fd >= 0) {
        unsigned tam;
        char *b = ler_todo_fd(fd, &tam);
        fechar(fd);
        for (char *l = b; b && *l && k < (int)sizeof novo - 200; ) {
            char *f = acha_char(l, '\n');
            int len = f ? (int)(f - l) : (int)tam_texto(l);
            char lin[200];
            int ln = len < (int)sizeof lin - 1 ? len : (int)sizeof lin - 1;
            memcpy(lin, l, (unsigned)ln);
            lin[ln] = 0;
            char *c1 = acha_char(lin, ':');
            bool fora = lin[0] == '#' || !c1;
            if (!fora) {
                *c1 = 0;
                fora = compara_texto(lin, "sagui") == 0 || compara_texto(lin, conta_de(p)) == 0 || comeca_com(c1 + 1, "1000:");
                if (compara_texto(lin, "root") == 0) tem_root = true;
                if (compara_texto(lin, "servicio") == 0) tem_serv = true;
            }
            if (!fora && len < (int)sizeof novo - 200 - k) { memcpy(novo + k, l, (unsigned)len); k += len; novo[k++] = '\n'; }
            l += len;
            if (*l == '\n') l++;
        }
        if (b) libera(b);
    }
    if (!tem_root) k += formatar_texto(novo + k, sizeof novo - (size_t)k, "root:0:0:/root:/bin/sagsh:Administrador\n");
    if (!tem_serv) k += formatar_texto(novo + k, sizeof novo - (size_t)k, "servicio:100:100:/::Servicios sin escritorio\n");
    k += formatar_texto(novo + k, sizeof novo - (size_t)k, "%s:1000:1000:/home/%s:/bin/sagsh:Usuario del escritorio\n",
                        conta_de(p), conta_de(p));
    return escrever_texto_arquivo(arq, novo);
}

/* D282: todo el /home nuevo es de sagui (como en las imágenes, mkimagem.py), sin cambiar los modos: lo
 * que escribe el instalador lo crea root, y una clave SSH copiada sigue con su 0600. */
static void dono_sagui(const char *c, int nivel)
{
    if (nivel > 16) return;
    mudar_dono(c, UID_SAGUI, GID_SAGUI);
    entrada_pasta_t e;
    for (int i = 0; listar(c, i, &e) > 0; i++) {
        if (compara_texto(e.nome, ".") == 0 || compara_texto(e.nome, "..") == 0 || compara_texto(e.nome, "lost+found") == 0) continue;
        char f[256];
        caminho_juntar(f, sizeof f, c, e.nome);
        if (e.tipo == TIPO_PASTA) dono_sagui(f, nivel + 1);
        else mudar_dono(f, UID_SAGUI, GID_SAGUI);
    }
}

/* En el /home nuevo: el teclado (configuración del escritorio, D112) y la zona (D080). */
static int opcoes_home(plano_t *p, const char *ponto)
{
    char c[160], t[300];
    caminho_juntar(c, sizeof c, ponto, ".config");
    criar_pasta(c);
    if (p->teclado >= 0) {
        caminho_juntar(c, sizeof c, ponto, ".config/sagui.conf");
        int r = fixar_linha(c, "teclado", p->teclado == TECLADO_ABNT2 ? "abnt2" : "es", '=');
        if (r < 0) return r;
    }
    if (p->zona[0] && texto_zona(p->zona, t, sizeof t)) {
        caminho_juntar(c, sizeof c, ponto, ".zona");
        int r = escrever_texto_arquivo(c, t);
        if (r < 0) return r;
    }
    return 0;
}

/* En SAGUI-CONF nueva (su etc/ se copia sobre /etc al arrancar, D255): contraseñas, nombre del
 * equipo, zona y servicios. La sombra solo lleva hashes PBKDF2 (pbkdf2.h); la contraseña en claro
 * no se escribe en ningún sitio y se borra de la memoria al acabar. */
static int opcoes_conf(plano_t *p, const char *ponto, char *erro, int max)
{
    char c[160], t[300];
    caminho_juntar(c, sizeof c, ponto, "etc");
    criar_pasta(c);
    caminho_juntar(c, sizeof c, ponto, "etc/servicios");
    criar_pasta(c);
    int r = 0;
    (void)pbkdf2_conferir;   /* pbkdf2.h trae también la comprobación, que aquí no hace falta */
    struct { const char *conta, *senha; } s[] = { { "root", p->senha_root }, { conta_de(p), p->senha_usuario } };
    for (int i = 0; i < 2 && r == 0; i++) {
        if (!s[i].senha[0]) continue;
        char h[PBKDF2_TEXTO_MAX];
        if (pbkdf2_gerar(s[i].senha, h, sizeof h) < 0) { txt(erro, max, "no se puede preparar la contraseña de %s", s[i].conta); return ERRO_INVALIDO; }
        caminho_juntar(c, sizeof c, ponto, "etc/sombra");
        r = fixar_linha(c, s[i].conta, h, ':');
        if (r == 0) mudar_permisos(c, 0600);   /* D282: la sombra, solo root */
        memset(h, 0, sizeof h);
    }
    if (r == 0 && !conta_e_sagui(p)) {   /* D371: la cuenta elegida es la principal (uid 1000) */
        caminho_juntar(c, sizeof c, ponto, "etc/usuarios");
        r = usuarios_com_conta(p, c);
    }
    if (r == 0 && p->conta_admin) {   /* D371 (P1 b): «la misma contraseña»: la cuenta es administradora */
        char lin[64];
        caminho_juntar(c, sizeof c, ponto, "etc/grupos");
        txt(lin, sizeof lin, "10:%s", conta_de(p));
        r = fixar_linha(c, "admin", lin, ':');
    }
    if (r == 0) {   /* D371: la configuración de la máquina ya va en /etc (sistema.conf es además la marca) */
        caminho_juntar(c, sizeof c, ponto, "etc/sistema.conf");
        info_arquivo_t ia;
        /* P5: en lo instalado, sin inicio automático de serie (la pantalla o «login» piden la cuenta). */
        if (info_arquivo(c, &ia) < 0)
            r = escrever_texto_arquivo(c, p->inicio_auto ? "# Configuración de la máquina (D371): solo la cambia el administrador.\ninicio_automatico=si\n"
                                                         : "# Configuración de la máquina (D371): solo la cambia el administrador.\ninicio_automatico=no\n");
        if (r == 0 && p->teclado >= 0) r = fixar_linha(c, "teclado", p->teclado == TECLADO_ABNT2 ? "abnt2" : "es", '=');
    }
    if (r == 0 && p->nome_equipo[0]) {
        caminho_juntar(c, sizeof c, ponto, "etc/hostname");
        txt(t, sizeof t, "%s\n", p->nome_equipo);
        r = escrever_texto_arquivo(c, t);
    }
    if (r == 0 && p->zona[0] && texto_zona(p->zona, t, sizeof t)) {
        caminho_juntar(c, sizeof c, ponto, "etc/zona");
        r = escrever_texto_arquivo(c, t);
    }
    if (r == 0) {   /* D250: el sshd, apagado salvo que se pida; lo mismo el VNC */
        caminho_juntar(c, sizeof c, ponto, "etc/servicios/activados");
        if ((r = fixar_linha(c, "sshd", p->sshd ? "si" : "no", '=')) == 0) r = fixar_linha(c, "vncd", p->vncd ? "si" : "no", '=');
    }
    if (r < 0) txt(erro, max, "no se pueden escribir las opciones en SAGUI-CONF: %s", nome_erro(r));
    registrar("instalar: opciones en SAGUI-CONF: claves %s/%s, cuenta '%s'%s, equipo '%s', zona '%s', sshd %d, vncd %d", p->senha_root[0] ? "root" : "-",
              p->senha_usuario[0] ? conta_de(p) : "-", conta_de(p), p->conta_admin ? " (administradora)" : "", p->nome_equipo, p->zona, p->sshd, p->vncd);
    return r;
}

/* Monta una partición del destino, la prepara y la desmonta. jogos: copia los datos del
 * juego (si se pidió); apps: copia lo que haya en /apps (D194). */
static uint32_t arquivos_jogos, arquivos_apps;

/* D379 (M1): /sistema sin lo que no es del sistema de serie: /sistema/conf es el punto de montaje de la
 * SAGUI-CONF de la live (en lo instalado, una carpeta vacía) y /sistema/raiz/versao, la marca de versión, se
 * copia la última de toda la instalación (marcar_raiz): una copia cortada a medias no lleva marca y el núcleo
 * no la usa como raíz (raiz.c). */
#define MARCA_RAIZ "/sistema/raiz/versao"
static int copiar_sistema(const char *de, const char *para, char *erro, int max)
{
    criar_pasta(para);
    copiar_permisos(de, para);
    entrada_pasta_t e;
    int r = 0;
    for (int i = 0; r == 0 && listar(de, i, &e) > 0; i++) {
        if (compara_texto(e.nome, ".") == 0 || compara_texto(e.nome, "..") == 0) continue;
        char a[128], b[160];
        caminho_juntar(a, sizeof a, de, e.nome);
        caminho_juntar(b, sizeof b, para, e.nome);
        if (compara_texto(e.nome, "conf") == 0 && e.tipo == TIPO_PASTA) { criar_pasta(b); mudar_dono(b, UID_ROOT, GID_ROOT); mudar_permisos(b, 0700); continue; }
        if (compara_texto(e.nome, "serie") == 0 && e.tipo == TIPO_PASTA) continue;   /* v8.5.4.2: el montaje del sistema de serie */
        if (compara_texto(e.nome, "raiz") == 0 && e.tipo == TIPO_PASTA) {
            criar_pasta(b);
            copiar_permisos(a, b);
            entrada_pasta_t f;
            for (int k = 0; r == 0 && listar(a, k, &f) > 0; k++) {
                /* la marca y el id (v8.5.4.2) del sistema que corre no: los escribe marcar_raiz, al final */
                if (f.tipo == TIPO_PASTA || compara_texto(f.nome, "versao") == 0 || compara_texto(f.nome, "id") == 0) continue;
                char a2[160], b2[192];
                caminho_juntar(a2, sizeof a2, a, f.nome);
                caminho_juntar(b2, sizeof b2, b, f.nome);
                r = copiar_arquivo(a2, b2, erro, max);
            }
            continue;
        }
        if (e.tipo != TIPO_PASTA && e_modelo_ia(e.nome) && e_do_sistema(a)) continue;   /* D380: no dentro del sistema */
        r = e.tipo == TIPO_PASTA ? copiar_pasta(a, b, erro, max, 2) : copiar_arquivo(a, b, erro, max);
    }
    return r;
}

/* v8.5.4.2 (D379): el identificador de esta instalación: va en la cabecera del disco (CAB_ID_INSTALACAO,
 * "SGIN", aleatorio, hora) y en /sistema/raiz/id de su raíz. El núcleo solo usa como raíz la SAGUI-RAIZ
 * cuyo id es el de la cabecera con la que arrancó (raiz.c): con dos discos SaguiOS (este y un pendrive
 * live, o dos instalados) nunca monta la del otro. Se decide al empezar, antes de copiar la raíz. */
static uint32_t id_inst, hora_inst;
static void gerar_id_instalacao(void)
{
    id_inst = 0;
    bytes_aleatorios(&id_inst, 4);
    if (!id_inst) id_inst = tempo_ms() | 1;
    hora_inst = hora_utc(NULL);
}

#define ID_RAIZ "/sistema/raiz/id"

/* D379 (M1): lo último de la instalación con la raíz en disco: el identificador (v8.5.4.2) y la marca de
 * versión del sistema que corre (la marca la última de todas). */
static int marcar_raiz(const char *ponto, char *erro, int max)
{
    char b[128], t[32];
    caminho_juntar(b, sizeof b, ponto, ID_RAIZ);
    txt(t, sizeof t, "%08x%08x\n", id_inst, hora_inst);
    int r = escrever_texto_arquivo(b, t);
    if (r < 0) { txt(erro, max, "no se puede escribir %s: %s", ID_RAIZ, nome_erro(r)); return r; }
    mudar_dono(b, UID_ROOT, GID_ROOT);
    mudar_permisos(b, 0600);
    registrar("instalar: identificador de la instalación en la raíz: %08x%08x", id_inst, hora_inst);
    caminho_juntar(b, sizeof b, ponto, MARCA_RAIZ);
    r = copiar_arquivo(MARCA_RAIZ, b, erro, max);
    if (r == 0) registrar("instalar: marca de versión escrita en la raíz (%s)", MARCA_RAIZ);
    return r;
}

/* D378 (revisión): las bibliotecas que carga el intérprete (/lib, /apps/lib y lo de dentro) tienen
 * que quedar de root y sin escritura de grupo ni de otros, o el kernel no carga /lib/ld-sagui.so.1 y el
 * ligador las rechaza en los procesos seguros. La copia conserva los dueños del origen, que en un
 * medio sin dueños pueden no ser esos: aquí se fuerzan; un fichero con dueño que no sea root no se
 * promueve a root, se quita (vale igual para la copia de /sistema/serie y para --con-cambios). /apps solo la carpeta
 * (/apps/vps es de sagui, D297). */
static int blindar_bibliotecas(const char *pasta, int nivel, char *erro, int max)
{
    if (!existe_pasta(pasta)) return 0;
    if (nivel > 12) { txt(erro, max, "%s: demasiadas carpetas anidadas en las bibliotecas", pasta); return ERRO_INVALIDO; }
    info_permisos_t p;
    int r = mudar_dono(pasta, UID_ROOT, GID_ROOT);
    if (r == 0) r = mudar_permisos(pasta, permisos_arquivo(pasta, &p) == 0 && p.com_donos ? (p.modo & 0755u) | 0700u : 0755u);
    if (r < 0) { txt(erro, max, "no se puede dejar %s de root: %s", pasta, nome_erro(r)); return r; }
    if (nivel < 0) return 0;
    /* Se lee la carpeta entera antes: borrar mientras se lista con un índice se saltaría la entrada siguiente. */
    entrada_pasta_t *v = NULL;
    int n = listar_tudo(pasta, &v);
    if (n < 0) { txt(erro, max, "no se puede leer %s: %s", pasta, nome_erro(n)); return n; }
    r = 0;
    for (int i = 0; r == 0 && i < n; i++) {
        entrada_pasta_t *e = &v[i];
        if (compara_texto(e->nome, ".") == 0 || compara_texto(e->nome, "..") == 0) continue;
        char c[256];
        if (tam_texto(pasta) + 1 + tam_texto(e->nome) >= sizeof c) {
            txt(erro, max, "%s/%s: ruta demasiado larga en las bibliotecas", pasta, e->nome);
            r = ERRO_INVALIDO;
            break;
        }
        caminho_juntar(c, sizeof c, pasta, e->nome);
        if (e->tipo == TIPO_PASTA) { r = blindar_bibliotecas(c, nivel + 1, erro, max); continue; }
        bool ok = permisos_arquivo(c, &p) == 0;
        if (!ok || (p.com_donos && p.uid != UID_ROOT)) {
            /* Copiado con dueño que no es root (p. ej. con --con-cambios, algo que dejó otra cuenta en la
             * sesión live) o sin poder saberlo: no se le da la confianza de root; se quita. */
            int a = apagar(c);
            if (a < 0 || permisos_arquivo(c, &p) == 0) {
                txt(erro, max, "no se puede quitar %s (no es de root): %s", c, nome_erro(a < 0 ? a : ERRO_INVALIDO));
                r = a < 0 ? a : ERRO_INVALIDO;
                break;
            }
            registrar("instalar: %s no era de root: no se instala (D378)", c);
            continue;
        }
        r = mudar_dono(c, UID_ROOT, GID_ROOT);
        if (r == 0) r = mudar_permisos(c, p.com_donos ? (p.modo & 0755u) : 0644u);
        if (r < 0) txt(erro, max, "no se puede dejar %s de root: %s", c, nome_erro(r));
    }
    libera(v);
    return r;
}

/* Comprueba que lo blindado quedó bien: de root, sin escritura de grupo ni de otros, con dueños. */
static int exigir_de_root(const char *ponto, const char *rel, bool obrigatorio, char *erro, int max)
{
    char c[128];
    info_permisos_t p;
    caminho_juntar(c, sizeof c, ponto, rel);
    if (permisos_arquivo(c, &p) < 0) {
        if (!obrigatorio) return 0;
        txt(erro, max, "falta %s en la raíz instalada", c);
        return ERRO_INVALIDO;
    }
    if (!p.com_donos || p.uid != UID_ROOT || (p.modo & 022)) {
        txt(erro, max, "%s no quedó de root sin escritura de otros (uid %d, modo %o)", c, (int)p.uid, (unsigned)p.modo);
        return ERRO_INVALIDO;
    }
    return 0;
}

static int blindar_raiz(const char *ponto, char *erro, int max)
{
    static const char *const recursivas[] = { "lib", "apps/lib" };
    char c[128];
    caminho_juntar(c, sizeof c, ponto, "apps");
    int r = blindar_bibliotecas(c, -1, erro, max);
    for (unsigned i = 0; r == 0 && i < sizeof recursivas / sizeof recursivas[0]; i++) {
        caminho_juntar(c, sizeof c, ponto, recursivas[i]);
        r = blindar_bibliotecas(c, 0, erro, max);
    }
    if (r == 0) r = exigir_de_root(ponto, "lib", true, erro, max);
    if (r == 0) r = exigir_de_root(ponto, "lib/ld-sagui.so.1", true, erro, max);
    if (r == 0) r = exigir_de_root(ponto, "apps/lib", false, erro, max);
    if (r == 0) registrar("instalar: /lib y /apps/lib de root, sin escritura de otros (D378)");
    return r;
}

/* D379: la raíz del sistema que corre, por ficheros (comparados uno a uno al copiarlos), sin lo que no es
 * sistema (montajes, RAM); esas carpetas se crean vacías: son puntos de montaje del sistema instalado.
 * v8.5.4.2: desde la live, por defecto, el sistema de serie (RAIZ_SERIE); con_cambios, la raíz que se ve. */
static int copiar_raiz(const char *ponto, bool con_cambios, char *erro, int max)
{
    if (!con_cambios && raiz_toram()) {
        txt(erro, max, "la raíz está en la RAM (todo a RAM) y no hay sistema de serie: se copiaría lo cambiado en la sesión; usa --con-cambios");
        return ERRO_INVALIDO;
    }
    const char *de = !con_cambios && ha_serie() ? RAIZ_SERIE : "/";
    fase(fase_atual, 0, de[1] ? "Copiando el sistema de serie..." : "Copiando la raíz del sistema...");
    registrar("instalar: la raíz se copia de %s", de);
    uint32_t antes = arquivos_copiados;
    entrada_pasta_t e;
    int r = 0;
    for (int i = 0; r == 0 && listar(de, i, &e) > 0; i++) {
        if (compara_texto(e.nome, ".") == 0 || compara_texto(e.nome, "..") == 0) continue;
        char a[80], b[128];
        caminho_juntar(a, sizeof a, de, e.nome);
        caminho_juntar(b, sizeof b, ponto, e.nome);
        if (fora_da_raiz(e.nome)) {
            if (e.tipo == TIPO_PASTA && compara_texto(e.nome, "lost+found") != 0) { criar_pasta(b); copiar_permisos(a, b); }
            continue;
        }
        if (compara_texto(e.nome, "sistema") == 0 && e.tipo == TIPO_PASTA) { r = copiar_sistema(a, b, erro, max); continue; }
        if (e.tipo != TIPO_PASTA && e_modelo_ia(e.nome) && e_do_sistema(a)) continue;   /* D380: no dentro del sistema */
        r = e.tipo == TIPO_PASTA ? copiar_pasta(a, b, erro, max, 1) : copiar_arquivo(a, b, erro, max);
    }
    static const char *const vazias[] = { "home", "tmp", "initrd", "jogos", "mnt", "logs", "root" };
    for (unsigned i = 0; r == 0 && i < sizeof vazias / sizeof vazias[0]; i++) {
        char b[128];
        caminho_juntar(b, sizeof b, ponto, vazias[i]);
        if (!existe_pasta(b)) criar_pasta(b);
    }
    if (r == 0) {
        char b[128];
        caminho_juntar(b, sizeof b, ponto, "tmp");
        mudar_permisos(b, 01777);
        caminho_juntar(b, sizeof b, ponto, "root");
        mudar_dono(b, UID_ROOT, GID_ROOT);
        mudar_permisos(b, 0700);
        mudar_dono(ponto, UID_ROOT, GID_ROOT);
        mudar_permisos(ponto, 0755);
        r = blindar_raiz(ponto, erro, max);   /* D378: antes de marcar_raiz; si falla, la instalación falla */
    }
    arquivos_apps += arquivos_copiados - antes;
    registrar("instalar: raíz copiada por ficheros: %u archivos", arquivos_copiados - antes);
    return r;
}
/* D379 (revisión): lo que se funde de la SAGUI-CONF vieja en /etc queda como lo deja el kernel al
 * superponerla (conf_sistema.c, modo_de): de root, sin escritura para el grupo ni los otros y los
 * secretos (sombra, claves de ssh y de vnc) en 0600/0700. En la partición vieja pueden estar mal y, con
 * la raíz en disco, el kernel ya no los corrige al arrancar: sin esto /etc/sombra podía quedar legible. */
static void normalizar_etc(const char *de, const char *para, const char *rel, int nivel)
{
    /* Solo lo que vino de la SAGUI-CONF vieja ("de"): el resto de /etc es el del sistema nuevo. */
    if (nivel > 12) return;
    entrada_pasta_t e;
    for (int i = 0; listar(de, i, &e) > 0; i++) {
        if (compara_texto(e.nome, ".") == 0 || compara_texto(e.nome, "..") == 0) continue;
        char a[256], c[256], r[160];
        caminho_juntar(a, sizeof a, de, e.nome);
        caminho_juntar(c, sizeof c, para, e.nome);
        if (rel[0]) caminho_juntar(r, sizeof r, rel, e.nome); else copia_texto(r, e.nome, sizeof r);
        info_permisos_t p;
        unsigned modo = e.tipo == TIPO_PASTA ? 0755u : 0644u;
        if (permisos_arquivo(c, &p) == 0 && p.com_donos) modo = p.modo & 0755u;
        if (e.tipo == TIPO_PASTA) modo |= 0700u;
        if (comeca_com(r, "sombra") || comeca_com(r, "ssh/ssh_host_") || comeca_com(r, "vnc/vncd.passwd")) modo &= 0700u;
        mudar_dono(c, UID_ROOT, GID_ROOT);
        mudar_permisos(c, (int)modo);
        if (e.tipo == TIPO_PASTA) normalizar_etc(a, c, r, nivel + 1);
    }
}

static bool conf_respaldada;   /* hay una copia de la SAGUI-CONF vieja en CONF_RESPALDO */

/* ---- D379 (M1): reinstalar sobre una SAGUI-RAIZ: lo que la persona cambió en /etc y todo /root ---- */
#define RAIZ_VIEJA_PONTO "/mnt/instalar-raizvieja"
#define SOMAS_ETC        "/sistema/raiz/etc.sha256"   /* las sumas del /etc de serie (mkimagem.py, marcar_raiz) */
#define RESPALDO_MAX_KB  (24u * 1024u)                /* en la RAM (/tmp) mientras se reparte el disco */
#define RESPALDO_CONF_KB (12u * 1024u)                /* si va a una SAGUI-CONF (16 MB; el sistema que corre no tiene raíz en disco) */

static bool contem(const char *s, const char *t)
{
    size_t n = tam_texto(t);
    for (; *s; s++) if (*s == *t && memcmp(s, t, n) == 0) return true;
    return false;
}

/* ¿Es este archivo de /etc el de serie de la instalación anterior (su suma está en sus SOMAS_ETC)? */
static bool etc_de_serie(const char *somas, const char *real, const char *rel)
{
    if (!somas) return false;
    int fd = abrir(real, ABRIR_LER);
    if (fd < 0) return false;
    sha256_t c;
    sha256_iniciar(&c);
    static uint8_t buf[8192];
    for (;;) {
        int n = ler(fd, buf, sizeof buf);
        if (n < 0) { fechar(fd); return false; }
        if (!n) break;
        sha256_somar(&c, buf, (unsigned)n);
    }
    fechar(fd);
    unsigned char h[SHA256_TAM];
    sha256_fim(&c, h);
    char linha[320];
    int k = 0;
    for (int i = 0; i < SHA256_TAM; i++) k += formatar_texto(linha + k, sizeof linha - (size_t)k, "%02x", h[i]);
    formatar_texto(linha + k, sizeof linha - (size_t)k, "  %s\n", rel);
    return contem(somas, linha);
}

/* Copia de "de" (el /etc viejo) a "para" lo que no es de serie: lo que se cambió o se creó después. */
static int respaldar_etc(const char *de, const char *para, const char *rel, const char *somas, int nivel,
                         uint32_t *n, char *erro, int max)
{
    if (nivel > 12) return 0;
    criar_pasta(para);
    entrada_pasta_t e;
    int r = 0;
    for (int i = 0; r == 0 && listar(de, i, &e) > 0; i++) {
        if (compara_texto(e.nome, ".") == 0 || compara_texto(e.nome, "..") == 0) continue;
        char a[256], b[256], rr[200];
        caminho_juntar(a, sizeof a, de, e.nome);
        caminho_juntar(b, sizeof b, para, e.nome);
        caminho_juntar(rr, sizeof rr, rel, e.nome);
        if (e.tipo == TIPO_PASTA) r = respaldar_etc(a, b, rr, somas, nivel + 1, n, erro, max);
        else if (!etc_de_serie(somas, a, rr)) { r = copiar_arquivo(a, b, erro, max); (*n)++; }
    }
    return r;
}

/* Al empezar, antes de tocar el disco: el /etc cambiado y /root de la SAGUI-RAIZ vieja van a CONF_RESPALDO
 * (etc/ y raiz/, como una SAGUI-CONF), y de ahí a la raíz nueva (preparar_dados), igual que una SAGUI-CONF.
 * Si algo falla, o no cabe en la RAM, no se toca nada y se dice por qué. */
static int respaldar_raiz_vieja(plano_t *p, char *erro, int max)
{
    criar_pasta(RAIZ_VIEJA_PONTO);
    int r = montar_em(p->raiz_vieja, RAIZ_VIEJA_PONTO, MONTAR_SO_LEITURA);
    if (r < 0) { txt(erro, max, "no se puede leer la SAGUI-RAIZ de %s (%s): no se ha tocado nada; "
                                "usa --formatear-conf si no quieres conservar su configuración", p->raiz_vieja, nome_erro(r)); return r; }
    uint32_t kb = kb_pasta(RAIZ_VIEJA_PONTO "/etc", 0) + kb_pasta(RAIZ_VIEJA_PONTO "/root", 0);
    uint32_t lim = modo_raiz() ? RESPALDO_MAX_KB : RESPALDO_CONF_KB;
    if (kb > lim) {
        desmontar(RAIZ_VIEJA_PONTO);
        txt(erro, max, "/etc y /root de la instalación anterior (%s) ocupan %u MB (más de %u): no se ha tocado nada; "
                       "pasa lo que tengas en /root a /home (se conserva) o usa --formatear-conf", p->raiz_vieja, kb / 1024 + 1, lim / 1024);
        return ERRO_LIMITE;
    }
    unsigned tam = 0;
    char *somas = NULL;
    int fd = abrir(RAIZ_VIEJA_PONTO SOMAS_ETC, ABRIR_LER);
    if (fd >= 0) { somas = ler_todo_fd(fd, &tam); fechar(fd); }
    if (!somas) registrar("instalar: la SAGUI-RAIZ de %s no tiene " SOMAS_ETC ": se conserva todo su /etc", p->raiz_vieja);
    criar_pasta(CONF_RESPALDO);
    uint32_t n = 0;
    r = respaldar_etc(RAIZ_VIEJA_PONTO "/etc", CONF_RESPALDO "/etc", "etc", somas, 0, &n, erro, max);
    if (somas) libera(somas);
    if (r == 0 && existe_pasta(RAIZ_VIEJA_PONTO "/root")) r = copiar_pasta(RAIZ_VIEJA_PONTO "/root", CONF_RESPALDO "/raiz", erro, max, 1);
    desmontar(RAIZ_VIEJA_PONTO);
    if (r < 0) return r;
    registrar("instalar: SAGUI-RAIZ de %s: %u archivo(s) de /etc cambiados y /root guardados en %s", p->raiz_vieja, n, CONF_RESPALDO);
    return 0;
}
static int preparar_dados(plano_t *p, int num, const char *ponto, const char *leeme, bool jogos, bool apps,
                          char *erro, int max, bool conf)
{
    char vol[16];
    pt_nome_particao(p->destino, num, vol, sizeof vol);
    int r = montar_em(vol, ponto, MONTAR_LEITURA_ESCRITA);
    if (r < 0) { txt(erro, max, "no se puede montar %s (recién formateada): %s", vol, nome_erro(r)); return r; }
    char c[96];
    caminho_juntar(c, sizeof c, ponto, conf ? "LEEME" : "leeme.txt");   /* D256: en SAGUI-CONF se llama LEEME */
    r = leeme ? escrever_texto_arquivo(c, leeme) : 0;
    if (r == 0 && jogos) {
        /* D181, D228: un juego por carpeta, como en la partición de la imagen: todo /jogos
         * con --copiar-jogos; si no, solo los juegos de la base (el montaje los tapa). */
        uint32_t antes = arquivos_copiados;
        if (p->copiar_jogos && ha_jogos()) {
            fase(fase_atual, 0, "Copiando los datos de " JOGOS_ORIGEM "...");
            r = copiar_pasta(JOGOS_ORIGEM, ponto, erro, max, 0);
        } else {
            for (int i = 0; i < N_JOGOS_BASE && r == 0; i++) {
                char de[64], para[96];
                caminho_juntar(de, sizeof de, JOGOS_ORIGEM, jogos_base[i]);
                if (!existe_pasta(de)) continue;
                caminho_juntar(para, sizeof para, ponto, jogos_base[i]);
                r = copiar_pasta(de, para, erro, max, 1);
            }
        }
        arquivos_jogos += arquivos_copiados - antes;
        if (r == 0) mudar_dono(ponto, UID_SAGUI, GID_SAGUI);   /* D282: la persona añade juegos ahí */
    } else if (r == 0 && apps) {
        /* D194: las aplicaciones van con el sistema (con su leeme.txt, si lo traen). */
        if (ha_apps()) {
            fase(fase_atual, 0, "Copiando las aplicaciones de " APPS_ORIGEM "...");
            uint32_t antes = arquivos_copiados;
            r = copiar_pasta(APPS_ORIGEM, ponto, erro, max, 0);
            arquivos_apps += arquivos_copiados - antes;
        }
        if (r == 0) {   /* D282: /apps es de root, pero /apps/vps es de sagui (VisualPythonS guarda ahí, D297), también vacía */
            char v[96];
            caminho_juntar(v, sizeof v, ponto, "vps");
            criar_pasta(v);
            mudar_dono(v, UID_SAGUI, GID_SAGUI);
            mudar_dono(ponto, UID_ROOT, GID_ROOT);
            mudar_permisos(ponto, 0755);
            caminho_juntar(v, sizeof v, ponto, "lib");
            r = blindar_bibliotecas(v, 0, erro, max);   /* D378: /apps/lib de root, sin escritura de otros */
        }
    } else if (r < 0) txt(erro, max, "no se puede escribir en %s: %s", vol, nome_erro(r));
    if (r == 0 && conf && modo_raiz()) r = copiar_raiz(ponto, p->con_cambios, erro, max);   /* D379 */
    if (r == 0 && conf && conf_respaldada && modo_raiz()) {
        /* D379 (P6 A): la SAGUI-CONF vieja se funde en la raíz: su etc/ sobre /etc y su raiz/ en /root. */
        fase(fase_atual, 0, "Pasando la configuración de SAGUI-CONF a la raíz...");
        char de[96], para[96];
        caminho_juntar(de, sizeof de, CONF_RESPALDO, "etc");
        caminho_juntar(para, sizeof para, ponto, "etc");
        if (existe_pasta(de)) r = copiar_pasta(de, para, erro, max, 1);
        if (r == 0 && existe_pasta(de)) { mudar_dono(para, UID_ROOT, GID_ROOT); mudar_permisos(para, 0755); normalizar_etc(de, para, "", 0); }
        caminho_juntar(de, sizeof de, CONF_RESPALDO, "raiz");
        caminho_juntar(para, sizeof para, ponto, "root");
        if (r == 0 && existe_pasta(de)) r = copiar_pasta(de, para, erro, max, 1);
        if (r == 0) { mudar_dono(para, UID_ROOT, GID_ROOT); mudar_permisos(para, 0700); }
    } else if (r == 0 && conf && conf_respaldada) {
        /* D256: reinstalación: se devuelve lo que había (contraseñas, claves), también su LEEME. */
        fase(fase_atual, 0, "Devolviendo el contenido de SAGUI-CONF...");
        r = copiar_pasta(CONF_RESPALDO, ponto, erro, max, 0);
    }
    if (r == 0 && conf) r = opcoes_conf(p, ponto, erro, max);   /* D318 */
    if (r == 0 && conf && modo_raiz()) r = marcar_raiz(ponto, erro, max);   /* D379 (M1): lo último */
    if (r == 0 && compara_texto(ponto, "/mnt/instalar-home") == 0) {
        /* D371: con otra cuenta que sagui, lo de la persona va a su carpeta /home/<cuenta> (0700). */
        char casa[96];
        if (conta_e_sagui(p)) copia_texto(casa, ponto, sizeof casa);
        else { caminho_juntar(casa, sizeof casa, ponto, conta_de(p)); criar_pasta(casa); }
        if ((r = copiar_configuracao(p, casa, erro, max)) == 0 && (r = opcoes_home(p, casa)) < 0)
            txt(erro, max, "no se pueden escribir el teclado y la zona en /home: %s", nome_erro(r));
        if (r == 0) dono_sagui(ponto, 0);   /* D282: todo de la cuenta principal (uid 1000) */
        if (r == 0 && !conta_e_sagui(p)) mudar_permisos(casa, 0700);
    }
    int d = desmontar(ponto);
    if (r == 0 && d < 0) { txt(erro, max, "no se puede desmontar %s: %s", vol, nome_erro(d)); r = d; }
    return r;
}

/* D266: la ESP: se monta, se le copia lo que haya en EFI_ORIGEM (EFI/BOOT/BOOTX64.EFI...) y se desmonta. */
static int preparar_esp(plano_t *p, int num, char *erro, int max)
{
    if (!p->efi_ok) return 0;
    char vol[16];
    pt_nome_particao(p->destino, num, vol, sizeof vol);
    criar_pasta(ESP_PUNTO);
    int r = montar_em(vol, ESP_PUNTO, MONTAR_LEITURA_ESCRITA);
    if (r < 0) { txt(erro, max, "no se puede montar la partición EFI %s (recién formateada): %s", vol, nome_erro(r)); return r; }
    fase(fase_atual, 0, "Copiando el cargador UEFI a la partición EFI...");
    uint32_t antes = arquivos_copiados;
    r = copiar_pasta(EFI_ORIGEM, ESP_PUNTO, erro, max, 0);
    registrar("instalar: ESP: %u archivos copiados de " EFI_ORIGEM, arquivos_copiados - antes);
    int d = desmontar(ESP_PUNTO);
    if (r == 0 && d < 0) { txt(erro, max, "no se puede desmontar la partición EFI %s: %s", vol, nome_erro(d)); r = d; }
    return r;
}

static int instalar(plano_t *p, char *erro, int max)
{
    char e[200];
    int r;
    int num_sys = 0, num_ext = 0, num_home = 0, num_jogos = 0, num_apps = 0, num_conf = 0, num_esp = 0, num_tmp = 0, num_logs = 0;
    bool gpt_novo = p->tabela == T_GPT;
    bool reservado = false, tocado = false;
    bytes_copiados = arquivos_copiados = arquivos_jogos = arquivos_apps = 0;
    gerar_id_instalacao();
    registrar("instalar: de %s a %s, modo %d, tabla %s, sistema %u+%u, extendida %u+%u, home %u jogos %u apps %u, esp %u+%u",
              p->origem, p->destino, p->modo, gpt_novo ? "GPT" : "MBR", p->sys_ini, p->sys_set, p->ext_ini, p->ext_set, p->home_set, p->jogos_set, p->apps_set,
              p->esp_ini, p->esp_set);

    /* 0a. D318: «junto a lo que hay»: primero se encoge la partición elegida (pt_executar comprueba su
     * sistema de archivos, lo encoge y después cambia la tabla; si algo falla, el disco queda como
     * estaba). Hasta aquí el disco no se ha marcado como no arrancable: su otro sistema sigue igual. */
    if (p->reduzir) {
        fase(0, 0, p->reduzir_txt);
        pt_acao_t a;
        memset(&a, 0, sizeof a);
        a.op = PA_REDIMENSIONAR;
        copia_texto(a.disco, p->destino, sizeof a.disco);
        a.numero = p->reduzir_part;
        a.setores = p->reduzir_set;
        a.progresso = prog_fmt;
        r = pt_executar(&a, e, sizeof e);
        if (r < 0) { txt(erro, max, "no se ha podido reducir la partición %d: %s. No se ha tocado nada más", p->reduzir_part, e); return r; }
        registrar("instalar: %s", e);
        fase(0, 0, e);
    }

    /* 0. D256: una SAGUI-CONF que ya hay en el destino se conserva: se copia a la RAM antes de
     * tocar nada (y se devuelve a la nueva); solo se pierde si se pidió formatear todo. */
    conf_respaldada = false;
    if (p->conf_vieja[0] && !p->formatear_conf) {
        fase(0, 0, "Guardando la configuración de SAGUI-CONF...");
        criar_pasta("/mnt/instalar-confvieja");
        criar_pasta(CONF_RESPALDO);
        r = montar_em(p->conf_vieja, "/mnt/instalar-confvieja", MONTAR_SO_LEITURA);
        if (r < 0) { txt(erro, max, "no se puede leer la SAGUI-CONF de %s (%s): no se ha tocado nada; "
                                    "usa --formatear-conf si no la quieres", p->conf_vieja, nome_erro(r)); return r; }
        r = copiar_pasta("/mnt/instalar-confvieja", CONF_RESPALDO, erro, max, 0);
        desmontar("/mnt/instalar-confvieja");
        if (r < 0) return r;
        conf_respaldada = true;
        registrar("instalar: SAGUI-CONF de %s guardada en %s", p->conf_vieja, CONF_RESPALDO);
    }
    /* D379 (M1): una SAGUI-RAIZ de antes: su /etc cambiado y su /root, igual que una SAGUI-CONF. */
    if (p->raiz_vieja[0] && !p->formatear_conf) {
        fase(0, 0, "Guardando la configuración de la instalación anterior (SAGUI-RAIZ)...");
        if ((r = respaldar_raiz_vieja(p, erro, max)) < 0) return r;
        conf_respaldada = true;
    }

    /* 1. Reservar y dejar el disco no arrancable. */
    fase(0, 0, NULL);
    r = blocos_reservar(p->destino, (p->gpt || gpt_novo) && p->modo == M_ENTERO ? DBLOCO_CONF_GPT : 0);
    if (r < 0) {
        txt(erro, max, r == ERRO_OCUPADO ? "%s tiene particiones montadas o lo usa otro programa: no se ha tocado nada"
                                         : "no se puede usar %s: %s; no se ha tocado nada", p->destino, nome_erro(r));
        return r;
    }
    reservado = true;
    tocado = true;
    static const uint8_t zero[512];
    if ((r = blocos_escrever(p->destino, 1, 1, zero)) < 0) { txt(erro, max, "no se puede escribir en %s: %s", p->destino, nome_erro(r)); goto falha; }
    if (p->gpt && p->modo == M_ENTERO) {
        blocos_zerar(p->destino, 1, 33);
        info_bloco_t i;
        if (blocos_info(p->destino, &i) == 0) blocos_zerar(p->destino, i.setores - 33, 33);
    }
    fase(0, 100, NULL);

    /* 2. La tabla nueva y los sistemas de archivos. */
    fase(1, 0, NULL);
    pt_tabela_t t;
    if (gpt_novo) {   /* D266: la GPT entera, validada antes de escribir; respaldo, principal y MBR protector; CRC releídos */
        gpt_t *g = aloca(sizeof *g);
        if (!g) { txt(erro, max, "sin memoria"); r = ERRO_SEM_MEMORIA; goto falha; }
        uint8_t cod[512];
        mbr_provisional(cod);
        info_bloco_t ib;
        blocos_info(p->destino, &ib);
        gpt_nova(g, p->destino, ib.setores);
        int sl;
        if ((sl = gpt_adicionar(g, GPT_TIPO_ESP, p->esp_ini, p->esp_set, "EFI System", e, sizeof e)) < 0) { libera(g); txt(erro, max, "la GPT (ESP): %s", e); r = sl; goto falha; }
        num_esp = gpt_numero_kernel(g, sl);
        if ((sl = gpt_adicionar(g, GPT_TIPO_SAGUI, p->sys_ini, p->sys_set, "SaguiOS", e, sizeof e)) < 0) { libera(g); txt(erro, max, "la GPT (sistema): %s", e); r = sl; goto falha; }
        num_sys = gpt_numero_kernel(g, sl);
        /* D388: las entradas en el orden del disco (con /home la última, o la disposición de antes si se conserva así) */
        for (int k = 0; k < 2; k++) {
            bool conf_agora = (k == 0) == p->home_ao_fim;
            if (conf_agora) {
                if ((sl = gpt_adicionar(g, GPT_TIPO_LINUX, p->conf_ini, p->conf_set, modo_raiz() ? "SAGUI-RAIZ" : "SAGUI-CONF", e, sizeof e)) < 0) { libera(g); txt(erro, max, "la GPT (SAGUI-CONF): %s", e); r = sl; goto falha; }
                num_conf = gpt_numero_kernel(g, sl);
            } else if (p->home_set) {
                if ((sl = gpt_adicionar(g, p->fs_home == PA_FS_FAT32 ? GPT_TIPO_DADOS_MS : GPT_TIPO_LINUX, p->home_ini, p->home_set, "SAGUI-DATOS", e, sizeof e)) < 0) { libera(g); txt(erro, max, "la GPT (/home): %s", e); r = sl; goto falha; }
                num_home = gpt_numero_kernel(g, sl);
            }
        }
        r = gpt_gravar(g, true, cod, e, sizeof e);
        libera(g);
        if (r < 0) { txt(erro, max, "la tabla GPT: %s", e); goto falha; }
        goto tabela_pronta;
    }
    if ((r = pt_ler(p->destino, &t)) < 0) { txt(erro, max, "no se puede leer la tabla: %s", nome_erro(r)); goto falha; }
    if (p->modo == M_ENTERO) { memset(t.prim, 0, sizeof t.prim); t.nlog = 0; t.esquema = PT_MBR; }
    else if (p->modo == M_PARTICION && pt_apagar(&t, p->particao, e, sizeof e) < 0) { txt(erro, max, "%s", e); r = ERRO_INVALIDO; goto falha; }
    if (t.esquema == PT_SEM_TABELA) t.esquema = PT_MBR;
    mbr_provisional(t.setor0);
    int slot = -1;
    for (int i = 0; i < 4; i++) { t.prim[i].ativa = false; if (!t.prim[i].tipo && slot < 0) slot = i; }
    if (slot < 0) { txt(erro, max, "no queda ninguna entrada libre en la tabla"); r = ERRO_LIMITE; goto falha; }
    t.prim[slot] = (pt_part_t){ 0xDA, true, p->sys_ini, p->sys_set, 0 };
    num_sys = slot + 1;
    if (p->esp) {   /* D266: partición EFI primaria (0xEF) entre SaguiOS y la extendida */
        num_esp = pt_criar(&t, p->esp_ini, p->esp_set, 0xEF, false, e, sizeof e);
        if (num_esp < 0) { txt(erro, max, "la partición EFI: %s", e); r = num_esp; goto falha; }
    }
    num_ext = pt_criar(&t, p->ext_ini, p->ext_set, 0x0F, false, e, sizeof e);
    if (num_ext < 0) { txt(erro, max, "la extendida: %s", e); r = num_ext; goto falha; }
    uint32_t pos = p->ext_ini + MB;   /* D379: con /home conservada la primera, ext_ini es su EBR: pos es su sitio de siempre */
    /* D388: el orden de las imágenes (mkimagem): CONF (o RAIZ), TMP, LOGS, JOGOS, APPS y /home la última, que
     * así crece después sin mover nada. Con una SAGUI-DATOS conservada que está la primera (la disposición de
     * antes), la de antes: DATOS, TMP, LOGS, JOGOS, APPS, CONF. */
    if (!p->home_ao_fim) {
        if (pos != p->home_vieja_ini || p->home_set != p->home_vieja_set) { txt(erro, max, "error interno: /home no queda en su sitio"); r = ERRO_INVALIDO; goto falha; }
        num_home = pt_criar(&t, pos, p->home_set, p->fs_home == PA_FS_FAT32 ? 0x0C : 0x83, true, e, sizeof e);
        if (num_home < 0) { txt(erro, max, "/home: %s", e); r = num_home; goto falha; }
        pos += p->home_set + MB;
    } else {
        num_conf = pt_criar(&t, pos, p->conf_set, 0x83, true, e, sizeof e);
        if (num_conf < 0) { txt(erro, max, "%s: %s", modo_raiz() ? "SAGUI-RAIZ" : "SAGUI-CONF", e); r = num_conf; goto falha; }
        pos += p->conf_set + MB;
    }
    if (p->tmp) {
        num_tmp = pt_criar(&t, pos, p->tmp_set, p->fs_tmp == PA_FS_FAT32 ? 0x0C : 0x83, true, e, sizeof e);
        if (num_tmp < 0) { txt(erro, max, "/tmp: %s", e); r = num_tmp; goto falha; }
        pos += p->tmp_set + MB;
    }
    if (p->logs) {
        num_logs = pt_criar(&t, pos, p->logs_set, p->fs_logs == PA_FS_FAT32 ? 0x0C : 0x83, true, e, sizeof e);
        if (num_logs < 0) { txt(erro, max, "/logs: %s", e); r = num_logs; goto falha; }
        pos += p->logs_set + MB;
    }
    if (p->jogos) {
        num_jogos = pt_criar(&t, pos, p->jogos_set, p->fs_jogos == PA_FS_FAT32 ? 0x0C : 0x83, true, e, sizeof e);
        if (num_jogos < 0) { txt(erro, max, "juegos: %s", e); r = num_jogos; goto falha; }
        pos += p->jogos_set + MB;
    }
    if (p->apps) {
        num_apps = pt_criar(&t, pos, p->apps_set, p->fs_apps == PA_FS_FAT32 ? 0x0C : 0x83, true, e, sizeof e);   /* D194: ext2, como en la imagen */
        if (num_apps < 0) { txt(erro, max, "/apps: %s", e); r = num_apps; goto falha; }
        pos += p->apps_set + MB;
    }
    if (!p->home_ao_fim) {   /* D256: SAGUI-CONF, la última de las lógicas (la disposición de antes) */
        num_conf = pt_criar(&t, pos, p->conf_set, 0x83, true, e, sizeof e);
        if (num_conf < 0) { txt(erro, max, "SAGUI-CONF: %s", e); r = num_conf; goto falha; }
    } else {   /* D388: /home la última, hasta el final de la extendida (o en su sitio, si se conserva) */
        uint32_t ph = p->home_conservar ? p->home_vieja_ini : pos;
        if (ph < pos || (p->home_conservar && p->home_set != p->home_vieja_set)) { txt(erro, max, "error interno: /home no queda en su sitio"); r = ERRO_INVALIDO; goto falha; }
        num_home = pt_criar(&t, ph, p->home_set, p->fs_home == PA_FS_FAT32 ? 0x0C : 0x83, true, e, sizeof e);
        if (num_home < 0) { txt(erro, max, "/home: %s", e); r = num_home; goto falha; }
    }
    if ((r = pt_gravar(&t, "instalar SaguiOS", e, sizeof e)) < 0) { txt(erro, max, "la tabla: %s", e); goto falha; }
tabela_pronta: ;
    char vol[16];
    if (num_esp) {   /* D266 */
        pt_nome_particao(p->destino, num_esp, vol, sizeof vol);
        fase(1, 0, "Formateando la partición EFI (FAT32)...");
        if ((r = fs_formatar_fat32(vol, ESP_ROTULO, prog_fmt, NULL, e, sizeof e)) < 0) { txt(erro, max, "%s", e); goto falha; }
    }
    /* D318: cada partición de datos con el sistema de archivos elegido (ext2 por defecto). */
    struct { int num, fs; const char *rotulo, *nome; } dados[] = {
        { num_home, p->fs_home, "SAGUI-DATOS", "/home" }, { num_tmp, p->fs_tmp, "SAGUI-TMP", "/tmp" },
        { num_logs, p->fs_logs, "SAGUI-LOGS", "/logs" }, { num_jogos, p->fs_jogos, "SAGUI-JOGOS", "la partición de juegos" },
        { num_apps, p->fs_apps, "SAGUI-APPS", "/apps" } };
    for (int i = 0; i < 5; i++) {
        if (!dados[i].num) continue;
        if (i == 0 && p->home_conservar) { registrar("instalar: /home (%s) se conserva sin formatear", p->home_vieja); continue; }   /* D379 */
        char t2[80];
        bool fat = dados[i].fs == PA_FS_FAT32;
        pt_nome_particao(p->destino, dados[i].num, vol, sizeof vol);
        txt(t2, sizeof t2, "Formateando %s (%s)...", dados[i].nome, fat ? "FAT32" : "ext2");
        fase(1, 0, t2);
        r = fat ? fs_formatar_fat32(vol, dados[i].rotulo, prog_fmt, NULL, e, sizeof e) : fs_formatar_ext2(vol, dados[i].rotulo, prog_fmt, NULL, e, sizeof e);
        if (r < 0) { txt(erro, max, "%s", e); goto falha; }
    }
    pt_nome_particao(p->destino, num_conf, vol, sizeof vol);
    fase(1, 0, modo_raiz() ? "Formateando SAGUI-RAIZ (ext2)..." : "Formateando SAGUI-CONF (ext2)...");
    if ((r = fs_formatar_ext2(vol, modo_raiz() ? "SAGUI-RAIZ" : "SAGUI-CONF", prog_fmt, NULL, e, sizeof e)) < 0) { txt(erro, max, "%s", e); goto falha; }

    /* 3 y 4. El sistema: copiar y releer. */
    fase(2, 0, NULL);
    if ((r = copiar_blob(p, false, erro, max)) < 0) goto falha;
    fase(3, 0, NULL);
    if ((r = copiar_blob(p, true, erro, max)) < 0) goto falha;
    registrar("instalar: sistema copiado y verificado (%u sectores)", p->blob_set);

    /* 5. Los datos: se sueltan el disco y se montan las particiones nuevas. */
    fase(4, 0, NULL);
    blocos_liberar(p->destino);
    reservado = false;
    if (num_esp && (r = preparar_esp(p, num_esp, erro, max)) < 0) goto falha;
    if (num_home && !p->home_conservar && (r = preparar_dados(p, num_home, "/mnt/instalar-home",
                            "Esta es la carpeta personal (/home) de SaguiOS instalado en este disco.\n"
                            "Lo que guardes aquí sigue aquí al reiniciar.\n", false, false, erro, max, false)) < 0) goto falha;
    if (num_jogos && (r = preparar_dados(p, num_jogos, "/mnt/instalar-jogos",
                            NULL, true, false, erro, max, false)) < 0) goto falha;
    if (num_apps && (r = preparar_dados(p, num_apps, "/mnt/instalar-apps",
                            "Aplicaciones de SaguiOS fuera de la RAM (/apps, D194): los ejecutables en /apps/bin\n"
                            "y los datos de cada una en /apps/<app>.\n", false, !p->sem_copiar_apps, erro, max, false)) < 0) goto falha;
    if ((r = preparar_dados(p, num_conf, "/mnt/instalar-conf", modo_raiz() ? NULL : CONF_LEEME, false, false, erro, max, true)) < 0) goto falha;
    fase(4, 100, NULL);

    /* 6. Arrancable: primero la cabecera, luego el código del MBR, y se relee todo. */
    fase(5, 0, NULL);
    if ((r = blocos_reservar(p->destino, gpt_novo ? DBLOCO_CONF_GPT : 0)) < 0) { txt(erro, max, "no se puede volver a reservar %s: %s", p->destino, nome_erro(r)); goto falha; }
    reservado = true;
    uint8_t cab[512], s[512];
    memcpy(cab, p->cab, 512);
    int32_t delta = (int32_t)(p->blob_dst - p->blob_src);
    po32(cab + 8, le32(cab + 8) + (uint32_t)delta);     /* etapa 2 */
    po32(cab + 16, le32(cab + 16) + (uint32_t)delta);   /* kernel */
    po32(cab + 32, le32(cab + 32) + (uint32_t)delta);   /* ramdisk */
    po32(cab + 48, le32(cab + 48) + (uint32_t)delta);   /* final */
    uint32_t id = id_inst;   /* v8.5.4.2: el mismo que se escribió en /sistema/raiz/id de la raíz */
    /* D207: la cabecera de una imagen de CD lleva OPC_CD; el disco instalado no es un CD. */
    {
        uint16_t op = (uint16_t)(cab[CAB_OPCOES] | cab[CAB_OPCOES + 1] << 8);
        op &= (uint16_t)~OPC_CD;
        cab[CAB_OPCOES] = (uint8_t)op;
        cab[CAB_OPCOES + 1] = (uint8_t)(op >> 8);
    }
    po32(cab + CAB_SIS_SETORES, (p->jogos ? p->jogos_set : 0) + (p->apps ? p->apps_set : 0) + p->conf_set);   /* para «Acerca de» (D181, D194, D256) */
    /* D379: el disco instalado monta su raíz con escritura, diga lo que diga el raiz.conf del initramfs (live). */
    if (modo_raiz()) cab[CAB_RAIZ_OPC] = RAIZ_OPC_DISCO;
    po32(cab + CAB_ID_INSTALACAO, 0x4E494753u);   /* "SGIN" */
    po32(cab + CAB_ID_INSTALACAO + 4, id_inst);
    po32(cab + CAB_ID_INSTALACAO + 8, hora_inst);
    uint32_t cab_lba = gpt_novo ? p->sys_ini : 1;   /* D266: en una GPT, el LBA 1 es su cabecera */
    if ((r = blocos_escrever(p->destino, cab_lba, 1, cab)) < 0 || (r = blocos_ler(p->destino, cab_lba, 1, s)) < 0 || memcmp(s, cab, 512) != 0) {
        txt(erro, max, "la cabecera de arranque no se ha podido escribir");
        if (r >= 0) r = ERRO_FORMATO;
        goto falha;
    }
    fase(5, 50, NULL);
    if (gpt_novo) {   /* D266: la GPT, otra vez entera y con sus CRC, y el MBR protector tal como se escribió */
        gpt_t *g = aloca(sizeof *g);
        if (!g) { txt(erro, max, "sin memoria"); r = ERRO_SEM_MEMORIA; goto falha; }
        bool ok = gpt_ler(p->destino, g, e, sizeof e) == 0 && g->origem == GPT_PRINCIPAL && g->respaldo_ok &&
                  gpt_num_usadas(g) == (num_esp ? 1 : 0) + 1 + (num_home ? 1 : 0) + 1;
        libera(g);
        if (!ok) { txt(erro, max, "la GPT releída al final no es la esperada"); r = ERRO_FORMATO; goto falha; }
        blocos_liberar(p->destino);
        reservado = false;
        fase(5, 100, NULL);
        registrar("instalar: terminado en %s (GPT), %u archivos de /apps copiados", p->destino, arquivos_apps);
        return 0;
    }
    if ((r = pt_ler(p->destino, &t)) < 0) goto falha;
    memcpy(t.setor0, p->mbr_origem, 440);
    po32(t.setor0 + 440, id ^ 0x53414755u);   /* firma del disco propia */
    t.setor0[444] = t.setor0[445] = 0;
    if ((r = pt_gravar(&t, "código de arranque de SaguiOS", e, sizeof e)) < 0) { txt(erro, max, "el MBR: %s", e); goto falha; }
    if (blocos_ler(p->destino, 0, 1, s) < 0 || memcmp(s, p->mbr_origem, 440) != 0) { txt(erro, max, "el MBR releído no coincide"); r = ERRO_FORMATO; goto falha; }
    blocos_liberar(p->destino);
    fase(5, 100, NULL);
    (void)num_sys; (void)num_ext;
    registrar("instalar: terminado en %s (id %x), %u archivos de juegos y %u de /apps copiados", p->destino, id,
              arquivos_jogos, arquivos_apps);
    return 0;

falha:
    for (int i = 1; i <= 3; i++) {   /* las carpetas de trabajo, si quedó algo montado */
        static const char *const c[] = { NULL, "/mnt/instalar-home", "/mnt/instalar-jogos", "/mnt/instalar-apps" };
        desmontar(c[i]);
    }
    desmontar("/mnt/instalar-conf");
    desmontar(ESP_PUNTO);
    if (tocado && gpt_novo) marcar_nao_arrancavel_gpt(p, reservado);
    else if (tocado) marcar_nao_arrancavel(p->destino);
    if (reservado) blocos_liberar(p->destino);
    registrar("instalar: FALLO en la fase %d: %s", fase_atual + 1, erro);
    return r < 0 ? r : ERRO_INVALIDO;
}

/* ------------------------------------------------------------ terminal */

static void inf_texto(int f, int pc, const char *t)
{
    static int ult_f = -1, ult_pc = -1;
    if (f != ult_f) { imprimir("%s[%d/%d] %s\n", ult_f >= 0 ? "\n" : "", f + 1, FASES, nome_fase[f]); ult_f = f; ult_pc = -1; }
    if (t) imprimir("      %s\n", t);
    if (pc / 20 != ult_pc / 20) { imprimir("  %d%%", pc); ult_pc = pc; }
}

static int listar_destinos(void)
{
    char origem[12] = "";
    bool tem = achar_origem(origem, sizeof origem);
    info_disco_t o;
    bool cd = tem && info_de(origem, &o) && (o.flags & DISCO_CD);
    imprimir("Disco de arranque (origen de la copia): %s%s\n", tem ? origem : "no se sabe: no se puede instalar",
             cd ? " (la imagen de arranque del CD)" : "");
    info_disco_t d;
    int n = 0;
    for (int i = 0; listar_discos(i, &d) == 1; i++) {
        if (d.particao) continue;
        char tm[16], por[96];
        tamanho(d.setores, tm, sizeof tm);
        bool ok = destino_valido(&d, por, sizeof por);
        imprimir("  %-6s %s %s, %s, %s: %s\n", d.nome, d.fabricante, d.produto, tm,
                 (d.flags & DISCO_CD) ? "CD/DVD" : (d.flags & DISCO_REMOVIVEL) ? "pendrive" : "disco interno", ok ? "se puede instalar" : por);
        n += ok;
    }
    if (!n) imprimir("No hay ningún disco donde instalar.\n");
    return 0;
}

static int terminal(int argc, char **argv)
{
    plano_t p;
    memset(&p, 0, sizeof p);
    p.modo = M_ENTERO;
    p.jogos = p.apps = true;
    p.teclado = -1;
    bool sim = false;
    for (int i = 1; i < argc; i++) {
        /* D318: tamaños, sistemas de archivos, reducir, opciones y configuración que se copia */
        int v;
        if (i + 1 < argc && (compara_texto(argv[i], "--home-mb") == 0 || compara_texto(argv[i], "--apps-mb") == 0 ||
                             compara_texto(argv[i], "--jogos-mb") == 0 || compara_texto(argv[i], "--tmp-mb") == 0 ||
                             compara_texto(argv[i], "--logs-mb") == 0)) {
            if (!texto_para_numero(argv[i + 1], &v) || v < 0) { imprimir_em(ERROS, "instalar: %s: número no válido\n", argv[i]); return 2; }
            char o = argv[i][2];
            if (o == 'h') p.home_mb = (uint32_t)v;
            else if (o == 'a') p.apps_mb = (uint32_t)v;
            else if (o == 'j') p.jogos_mb = (uint32_t)v;
            else if (o == 't') { p.tmp_mb = (uint32_t)v; p.tmp = v > 0; }
            else { p.logs_mb = (uint32_t)v; p.logs = v > 0; }
            i++;
            continue;
        }
        if (compara_texto(argv[i], "--fat32") == 0 && i + 1 < argc) {   /* --fat32 home,apps,jogos,tmp,logs */
            const char *l = argv[++i];
            if (acha_texto(l, "home")) p.fs_home = PA_FS_FAT32;
            if (acha_texto(l, "apps")) p.fs_apps = PA_FS_FAT32;
            if (acha_texto(l, "jogos") || acha_texto(l, "juegos")) p.fs_jogos = PA_FS_FAT32;
            if (acha_texto(l, "tmp")) p.fs_tmp = PA_FS_FAT32;
            if (acha_texto(l, "logs")) p.fs_logs = PA_FS_FAT32;
            continue;
        }
        if (compara_texto(argv[i], "--reducir") == 0 && i + 1 < argc) {   /* --reducir N:MB */
            const char *l = argv[++i], *dp = acha_char(l, ':');
            int n2, mb;
            char a[8];
            copia_texto(a, l, dp && dp - l < 7 ? (size_t)(dp - l + 1) : sizeof a);
            if (!dp || !texto_para_numero(a, &n2) || !texto_para_numero(dp + 1, &mb) || n2 < 1 || mb < 1) {
                imprimir_em(ERROS, "instalar: --reducir N:MB (la partición N se reduce a MB y se instala en el hueco)\n");
                return 2;
            }
            p.reduzir = true; p.reduzir_part = n2; p.reduzir_set = (uint32_t)mb * MB; p.modo = M_HUECO;
            continue;
        }
        if (compara_texto(argv[i], "--nombre") == 0 && i + 1 < argc) { copia_texto(p.nome_equipo, argv[++i], sizeof p.nome_equipo); continue; }
        if (compara_texto(argv[i], "--zona") == 0 && i + 1 < argc) {
            if (!zona_achar(argv[i + 1])) { imprimir_em(ERROS, "instalar: zona desconocida: %s (mira \"zona lista\")\n", argv[i + 1]); return 2; }
            copia_texto(p.zona, zona_achar(argv[++i])->nome, sizeof p.zona);
            continue;
        }
        if (compara_texto(argv[i], "--teclado") == 0 && i + 1 < argc) { p.teclado = compara_texto(argv[++i], "abnt2") == 0 ? TECLADO_ABNT2 : TECLADO_ES; continue; }
        if (compara_texto(argv[i], "--clave-root") == 0 && i + 1 < argc) { copia_texto(p.senha_root, argv[++i], sizeof p.senha_root); continue; }
        if (compara_texto(argv[i], "--clave-usuario") == 0 && i + 1 < argc) { copia_texto(p.senha_usuario, argv[++i], sizeof p.senha_usuario); continue; }
        if (compara_texto(argv[i], "--cuenta") == 0 && i + 1 < argc) {   /* D371 */
            if (!nome_conta_valido(argv[i + 1])) { imprimir_em(ERROS, "instalar: nombre de cuenta no válido: %s (a-z, 0-9, _ y -)\n", argv[i + 1]); return 2; }
            copia_texto(p.conta, argv[++i], sizeof p.conta);
            continue;
        }
        if (compara_texto(argv[i], "--cuenta-admin") == 0) { p.conta_admin = true; continue; }
        if (compara_texto(argv[i], "--inicio-automatico") == 0) { p.inicio_auto = true; continue; }
        if (compara_texto(argv[i], "--sshd") == 0) { p.sshd = true; continue; }
        if (compara_texto(argv[i], "--vncd") == 0) { p.vncd = true; continue; }
        if (compara_texto(argv[i], "--copiar-config") == 0 && i + 1 < argc) {   /* prefs,wifi,ssh,correo,ia,ia-clave,docs | todo */
            const char *l = argv[++i];
            bool todo = compara_texto(l, "todo") == 0;
            if (todo || acha_texto(l, "prefs")) p.copiar_conf |= CC_PREFS;
            if (todo || acha_texto(l, "wifi")) p.copiar_conf |= CC_WIFI;
            if (todo || acha_texto(l, "ssh")) p.copiar_conf |= CC_SSH;
            if (todo || acha_texto(l, "correo")) p.copiar_conf |= CC_CORREO;
            if (todo || acha_texto(l, "ia")) p.copiar_conf |= CC_IA;
            if (acha_texto(l, "ia-clave")) p.copiar_conf |= CC_IA | CC_IA_CHAVE;
            if (todo || acha_texto(l, "docs")) p.copiar_conf |= CC_DOCS;
            continue;
        }
        if (compara_texto(argv[i], "--entero") == 0) p.modo = M_ENTERO;
        else if (compara_texto(argv[i], "--hueco") == 0 && i + 1 < argc) { int v; texto_para_numero(argv[++i], &v); p.modo = M_HUECO; p.hueco_ini = (uint32_t)v * MB; }
        else if (compara_texto(argv[i], "--particion") == 0 && i + 1 < argc) { int v; texto_para_numero(argv[++i], &v); p.modo = M_PARTICION; p.particao = v; }
        else if (compara_texto(argv[i], "--sin-jogos") == 0) p.jogos = false;
        else if (compara_texto(argv[i], "--sin-apps") == 0) p.apps = false;
        else if (compara_texto(argv[i], "--copiar-jogos") == 0) p.copiar_jogos = true;
        else if (compara_texto(argv[i], "--formatear-conf") == 0) p.formatear_conf = true;
        else if (compara_texto(argv[i], "--formatear-home") == 0) p.formatear_home = true;   /* D379 */
        else if (compara_texto(argv[i], "--con-cambios") == 0) p.con_cambios = true;         /* v8.5.4.2 */
        else if (compara_texto(argv[i], "--mbr") == 0) p.tabela = T_MBR;       /* D266 */
        else if (compara_texto(argv[i], "--gpt") == 0) p.tabela = T_GPT;
        else if (compara_texto(argv[i], "--auto") == 0) p.tabela = T_AUTO;
        else if (compara_texto(argv[i], "--esp") == 0) p.esp = true;
        else if (compara_texto(argv[i], "--sin-home") == 0) p.sin_home = true;
        else if (compara_texto(argv[i], "-s") == 0 || compara_texto(argv[i], "--si") == 0) sim = true;
        else if (argv[i][0] == '-') {
            imprimir_em(ERROS, "uso: instalar [disco [--entero | --hueco MB | --particion N | --reducir N:MB] [--sin-jogos] [--sin-apps]\n"
                               "                      [--copiar-jogos] [--formatear-conf] [--formatear-home] [--con-cambios] [--mbr | --gpt | --auto] [--esp] [--sin-home]\n"
                               "                      [--home-mb N] [--apps-mb N] [--jogos-mb N] [--tmp-mb N] [--logs-mb N] [--fat32 home,apps,...]\n"
                               "                      [--nombre EQUIPO] [--zona Z] [--teclado es|abnt2] [--clave-root X] [--clave-usuario X]\n"
                               "                      [--sshd] [--vncd] [--copiar-config prefs,wifi,ssh,correo,ia,ia-clave,docs|todo] [-s]]\n"
                               "     instalar --ventana   (el asistente; también «instalar» sin nada fuera del Terminal)\n");
            return 2;
        } else copia_texto(p.destino, argv[i], sizeof p.destino);
    }
    if (!p.destino[0]) return listar_destinos();
    if (falta_admin("instalar")) return 1;   /* D255 */
    char e[300], d[300];
    if (!planejar(&p, e, sizeof e)) { imprimir_em(ERROS, "instalar: %s\n", e); return 1; }
    descrever_plano(&p, d, sizeof d);
    imprimir("Instalar SaguiOS de %s en %s\n  %s\n  Se borra: %s\n", p.origem, p.destino, d, p.perde);
    imprimir("  Tabla de particiones: %s%s\n", p.tabela == T_GPT ? "GPT (arranque UEFI; con la BIOS clásica no arranca)" : "MBR (arranque BIOS)",
             !p.tabela_auto ? "" : arrancou_por_uefi() ? " [automática: se arrancó por UEFI]" : " [automática: se arrancó por BIOS]");
    if (p.aviso[0]) imprimir("  AVISO: %s\n", p.aviso);
    modelos_contar();
    if (modelos_n)   /* D380 */
        imprimir("  AVISO: hay %u modelos de IA (.gguf, %u MB) dentro del sistema: no se copian; muévelos a "
                 "/home/compartido/modelos\n", modelos_n, modelos_kb / 1024);
    if (p.conf_vieja[0])
        imprimir(p.formatear_conf ? "  AVISO: se BORRA también SAGUI-CONF (%s): contraseñas y claves del sistema\n"
                                  : "  Se conserva el contenido de SAGUI-CONF (%s): contraseñas y claves (--formatear-conf lo borra)\n", p.conf_vieja);
    if (p.raiz_vieja[0])   /* D379 (M1) */
        imprimir(p.formatear_conf ? "  AVISO: se BORRA la configuración de la instalación anterior (SAGUI-RAIZ %s): contraseñas y claves\n"
                                  : "  Se conserva la configuración de la instalación anterior (SAGUI-RAIZ %s): lo cambiado en /etc y /root (--formatear-conf lo borra)\n", p.raiz_vieja);
    if (p.home_conservar)
        imprimir("  Se conserva /home (SAGUI-DATOS %s, %u MB) tal cual, sin formatear (--formatear-home la borra)\n", p.home_vieja, p.home_vieja_set / MB);
    if (p.copiar_jogos) imprimir("  Se copian también los datos de " JOGOS_ORIGEM "%s\n", ha_jogos() ? "" : " (no hay datos: nada que copiar)");
    if (raiz_toram()) {   /* D378: en toram no hay sistema de serie */
        if (!p.con_cambios) {
            imprimir_em(ERROS, "instalar: la raíz está en la RAM (todo a RAM) y no hay sistema de serie: se copiaría el sistema con lo\n"
                               "cambiado en esta sesión. Si es lo que quieres, añade --con-cambios (o arranca en live desde el medio).\n");
            return 2;
        }
        imprimir("  AVISO: todo a RAM: se copia el sistema tal como está ahora, con lo cambiado en esta sesión\n");
    }
    if (modo_raiz() && ha_serie())   /* v8.5.4.2 */
        imprimir(p.con_cambios ? "  Se copia el sistema tal como está ahora, con lo cambiado en esta sesión\n"
                               : "  Se copia el sistema de serie, sin lo cambiado en esta sesión (--con-cambios lo incluye)\n");
    if (p.reduzir) imprimir("  Antes: %s\n", p.reduzir_txt);
    if (p.copiar_conf) imprimir("  Se copia de esta sesión a /home: %u KB de configuración y documentos\n", kb_copia(p.copiar_conf));
    if (!sim) {
        char r[16];
        imprimir("Escribe el nombre del disco (%s) para seguir: ", p.destino);
        if (ler_linha(ENTRADA, r, sizeof r) < 0 || compara_texto(r, p.destino) != 0) { imprimir("No se ha tocado nada.\n"); return 1; }
    }
    informar = inf_texto;
    int r = instalar(&p, e, sizeof e);
    imprimir("\n");
    if (r < 0) {
        imprimir_em(ERROS, "instalar: HA FALLADO: %s\n", e);
        imprimir_em(ERROS, "instalar: el disco %s ha quedado NO ARRANCABLE.\n", p.destino);
        return 1;
    }
    imprimir("SaguiOS instalado en %s y verificado.\n  %s\n", p.destino, d);
    if (p.copiar_conf) imprimir("  Configuración de la sesión copiada: %u archivos\n", arquivos_conf);
    if (p.copiar_jogos) imprimir("  Datos de juegos copiados: %u archivos\n", arquivos_jogos);
    if (modo_raiz()) {   /* D379: el sistema entero, con /apps dentro, en SAGUI-RAIZ */
        imprimir("  Sistema copiado por ficheros a SAGUI-RAIZ (%u MB, con /apps): %u archivos\n", p.conf_set / MB, arquivos_apps);
        if (conf_respaldada) imprimir("  Configuración de la instalación anterior conservada (/etc cambiado y /root)\n");
    } else {
        if (p.apps) imprimir("  Aplicaciones de " APPS_ORIGEM " copiadas: %u archivos\n", arquivos_apps);
        imprimir("  SAGUI-CONF (configuración del sistema, %u MB)%s\n", CONF_MB, conf_respaldada ? ": contenido anterior conservado" : "");
    }
    if (p.home_conservar) imprimir("  /home (SAGUI-DATOS %s) conservada tal cual\n", p.home_vieja);
    if (p.esp) imprimir("  Partición EFI (%u MB, FAT32): %s\n", p.esp_set / MB, p.efi_ok ? "con el cargador UEFI de " EFI_ORIGEM : "vacía (no había cargador UEFI)");
    if (p.tabela == T_GPT) imprimir("  Tabla GPT verificada (principal y respaldo, CRC releídos).\n");
    imprimir(p.desde_cd ? "Apaga, saca el CD y arranca desde %s.\n" : "Apaga, quita el disco de arranque y arranca desde %s.\n", p.destino);
    if (p.tabela == T_GPT) imprimir("Recuerda: el disco es GPT y arranca por UEFI (activa UEFI en la BIOS del PC).\n");
    return 0;
}

/* ------------------------------------------------------------ ventana (D318: el asistente) */

#include "instalar_asistente.h"

/* ¿Lo lanzó el escritorio (icono) y no un shell? Desde el icono la salida es la consola del kernel, que
 * cuenta como terminal: sin esto el asistente no abría desde el escritorio. El padre de un programa del
 * terminal es sagsh (como en «discos»). */
static bool lanzado_por_escritorio(void)
{
    static info_processo_t v[64];
    int n = info_sistema(INFO_PROCESSOS, v, 64);
    int yo = meu_pid(), pai = -1;
    for (int i = 0; i < n; i++) if (v[i].pid == yo) pai = v[i].pai;
    for (int i = 0; i < n; i++)
        if (v[i].pid == pai) return !comeca_com(v[i].nome, "sagsh") && !comeca_com(v[i].nome, "sshd");
    return false;
}

int principal(int argc, char **argv)
{
    if (argc >= 2 && (compara_texto(argv[1], "--ventana") == 0 || compara_texto(argv[1], "-v") == 0 ||
                      compara_texto(argv[1], "--asistente") == 0)) return janela();
    /* D318: sin nada y fuera del Terminal (Inicio, el icono del escritorio), el asistente, como «discos» (D121). */
    if (argc == 1 && (!eh_terminal(SAIDA) || lanzado_por_escritorio())) return janela();
    return terminal(argc, argv);
}
