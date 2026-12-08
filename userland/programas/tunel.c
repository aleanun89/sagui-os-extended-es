// SPDX-License-Identifier: GPL-2.0-or-later
/* tunel - «llamar a casa» (D603): acceso remoto de pruebas por un túnel SSH inverso.
 *
 *   tunel                      el servicio (lo lanza el gestor de servicios: «servicio iniciar tunel»)
 *   tunel --estado             cómo está: desactivado, conectando, conectado o esperando para volver a llamar
 *   tunel --activar            (root) activado=si, arranque automático y en marcha ya
 *   tunel --desactivar         (root) activado=no y parado
 *   tunel --ajustar clave=valor...   (root) servidor, puerto, usuario, puerto_remoto, escucha_remota, vivo, espera_max
 *   tunel --instalar-clave ARCHIVO   (root) copia una clave privada ed25519 (formato OpenSSH, sin frase) como la del túnel
 *
 * Un portátil con SaguiOS fuera de casa abre «ssh -N -R 127.0.0.1:2222:127.0.0.1:22 usuario@servidor»: el
 * servidor de casa puede entonces entrar en el sshd de este SaguiOS por su puerto 2222 (solo desde él mismo)
 * y probar en el hardware real. Si la conexión se cae o no hay red, se vuelve a llamar con espera creciente
 * (5 s, 10 s, 20 s... hasta espera_max).
 *
 * Seguridad:
 *   - APAGADO de serie, con el servidor y el usuario VACÍOS y sin clave: nada se conecta hasta que alguien lo
 *     configura y lo activa (Configuración > Red > Acceso remoto de pruebas, o tunel --ajustar / --activar).
 *     Solo las imágenes de DEPURACIÓN (make debug_variantes DEBUG_TUNEL_CLAVE=...) lo traen activado y con clave.
 *   - El túnel solo expone el sshd de esta máquina (127.0.0.1 y el puerto de /etc/ssh/sshd.conf); el destino no se
 *     puede cambiar. El sshd sigue pidiendo su propia autenticación (clave pública).
 *   - La clave del servidor de casa se comprueba: con known_hosts (por defecto /etc/ssh/tunel_known_hosts) fijo, si
 *     cambia no se conecta; sin él, se guarda la primera (accept-new) en /home/.ssh/known_hosts.
 *   - La clave privada (/etc/ssh/tunel_ed25519) solo la lee root (permisos.c) y va a SAGUI-CONF.
 *
 * Configuración: /etc/ssh/tunel.conf (lo que haya en SAGUI-CONF gana: conf_gravar). Registro: la salida del
 * servicio, /logs/servicios/tunel.log. Estado: /tmp/.tunel/estado (lo lee Configuración). */
#include "sagui.h"
#include "contas.h"
#include "servicos.h"

#define ARQ_CONF      "/etc/ssh/tunel.conf"
#define REL_CONF      "ssh/tunel.conf"
#define CHAVE_PADRAO  "/etc/ssh/tunel_ed25519"
#define REL_CHAVE     "ssh/tunel_ed25519"
#define KH_PADRAO     "/etc/ssh/tunel_known_hosts"
#define ARQ_SSHD      "/etc/ssh/sshd.conf"
#define DIR_ESTADO    "/tmp/.tunel"
#define ARQ_ESTADO    DIR_ESTADO "/estado"
#define ESPERA_BASE   5u          /* s antes de volver a llamar la primera vez */
#define VIDA_BOA      120000u     /* una conexión que dura más de esto vuelve a empezar la espera */

typedef struct {
    bool     activado;
    char     servidor[128], usuario[64], escuta[64], chave[96], kh[96];
    unsigned porta, porta_remota, vivo, espera_max;
} conf_t;

static conf_t conf;

static const char *AYUDA =
    "uso: tunel [--estado | --activar | --desactivar | --ajustar clave=valor... | --instalar-clave ARCHIVO]\n"
    "Llamar a casa (D603): acceso remoto de pruebas por un túnel SSH inverso. Este SaguiOS se conecta a\n"
    "un servidor SSH y le abre un puerto (ssh -N -R 127.0.0.1:2222:127.0.0.1:22) por el que el servidor\n"
    "entra en el sshd de esta máquina. Se reconecta solo si se cae la conexión o no hay red.\n"
    "APAGADO de serie, sin servidor, usuario ni clave: solo las imágenes de depuración privadas\n"
    "(make debug_variantes DEBUG_TUNEL_CLAVE=...) lo traen activado.\n"
    "  --estado          desactivado, conectando, conectado o esperando para volver a llamar\n"
    "  --activar         (root) activarlo y arrancarlo; necesita servidor, usuario y clave\n"
    "  --desactivar      (root) apagarlo\n"
    "  --ajustar k=v     (root) servidor=NOMBRE puerto=22 usuario=NOMBRE puerto_remoto=2222\n"
    "                    escucha_remota=127.0.0.1 vivo=30 (s entre «¿sigues ahí?») espera_max=300 (s)\n"
    "  --instalar-clave ARCHIVO   (root) la clave privada ed25519 (formato OpenSSH, sin frase de paso)\n"
    "El túnel solo lleva al sshd de esta máquina, que sigue pidiendo su clave: actívalo también\n"
    "(«servicio activar sshd») y pon en /etc/ssh/authorized_keys la clave de quien vaya a entrar.\n"
    "Configuración: " ARQ_CONF "; clave: " CHAVE_PADRAO "; registro: /logs/servicios/tunel.log.\n";

/* ------------------------------------------------------------ configuración */

static bool valor_sim(const char *v)
{
    return compara_texto(v, "si") == 0 || compara_texto(v, "sí") == 0 || compara_texto(v, "1") == 0 ||
           compara_texto(v, "yes") == 0;
}

static bool porta_ok(const char *v, unsigned *p)
{
    int n = texto_para_int(v);
    if (n <= 0 || n > 65535) return false;
    for (const char *c = v; *c; c++) if (*c < '0' || *c > '9') return false;
    *p = (unsigned)n;
    return true;
}

/* Nombres de máquina y de usuario: solo lo que no puede romper la orden ni el registro. */
static bool nome_ok(const char *v, bool maquina)
{
    if (!v[0] || tam_texto(v) > 120 || v[0] == '-') return false;
    for (const char *c = v; *c; c++) {
        char x = *c;
        bool ok = (x >= 'a' && x <= 'z') || (x >= 'A' && x <= 'Z') || (x >= '0' && x <= '9') || x == '-' || x == '_' ||
                  (maquina && x == '.') || (!maquina && x == '.');
        if (!ok) return false;
    }
    return true;
}

static void conf_padrao(void)
{
    memset(&conf, 0, sizeof conf);
    conf.porta = 22;
    conf.porta_remota = 2222;
    conf.vivo = 30;
    conf.espera_max = 300;
    copia_texto(conf.escuta, "127.0.0.1", sizeof conf.escuta);
    copia_texto(conf.chave, CHAVE_PADRAO, sizeof conf.chave);
    copia_texto(conf.kh, KH_PADRAO, sizeof conf.kh);
}

static void conf_ler(void)
{
    conf_padrao();
    int fd = abrir(ARQ_CONF, ABRIR_LER);
    if (fd < 0) return;
    static leitor_linhas_t l;
    static char linha[512];
    leitor_iniciar(&l, fd, false);
    while (leitor_linha(&l, linha, sizeof linha, NULL) >= 0) {
        char *p = linha;
        while (eh_espaco(*p)) p++;
        if (!*p || *p == '#') continue;
        char *v = acha_char(p, '=');
        if (!v) continue;
        *v++ = 0;
        char *f = p + tam_texto(p);
        while (f > p && eh_espaco(f[-1])) *--f = 0;
        while (eh_espaco(*v)) v++;
        f = v + tam_texto(v);
        while (f > v && eh_espaco(f[-1])) *--f = 0;
        unsigned n;
        if (compara_texto(p, "activado") == 0) conf.activado = valor_sim(v);
        else if (compara_texto(p, "servidor") == 0) { if (!v[0] || nome_ok(v, true)) copia_texto(conf.servidor, v, sizeof conf.servidor); }
        else if (compara_texto(p, "usuario") == 0) { if (!v[0] || nome_ok(v, false)) copia_texto(conf.usuario, v, sizeof conf.usuario); }
        else if (compara_texto(p, "puerto") == 0) { if (porta_ok(v, &n)) conf.porta = n; }
        else if (compara_texto(p, "puerto_remoto") == 0) { if (porta_ok(v, &n)) conf.porta_remota = n; }
        else if (compara_texto(p, "escucha_remota") == 0) { if (nome_ok(v, true)) copia_texto(conf.escuta, v, sizeof conf.escuta); }
        else if (compara_texto(p, "clave") == 0) { if (v[0] == '/') copia_texto(conf.chave, v, sizeof conf.chave); }
        else if (compara_texto(p, "known_hosts") == 0) { if (v[0] == '/') copia_texto(conf.kh, v, sizeof conf.kh); }
        else if (compara_texto(p, "vivo") == 0) { int x = texto_para_int(v); if (x >= 5 && x <= 600) conf.vivo = (unsigned)x; }
        else if (compara_texto(p, "espera_max") == 0) { int x = texto_para_int(v); if (x >= 5 && x <= 3600) conf.espera_max = (unsigned)x; }
    }
    fechar(fd);
}

/* El puerto del sshd de esta máquina: lo único a lo que lleva el túnel. */
static unsigned porta_sshd(void)
{
    unsigned p = 22;
    int fd = abrir(ARQ_SSHD, ABRIR_LER);
    if (fd < 0) return p;
    static leitor_linhas_t l;
    static char linha[256];
    leitor_iniciar(&l, fd, false);
    while (leitor_linha(&l, linha, sizeof linha, NULL) >= 0)
        if (comeca_com(linha, "puerto=")) { unsigned n; if (porta_ok(linha + 7, &n)) p = n; }
    fechar(fd);
    return p;
}

static bool existe(const char *arq)
{
    info_arquivo_t i;
    return info_arquivo(arq, &i) == 0 && i.tamanho > 0;
}

/* Qué falta para poder conectar ("" = nada). */
static const char *falta(void)
{
    if (!conf.servidor[0]) return "falta el servidor (tunel --ajustar servidor=NOMBRE)";
    if (!conf.usuario[0]) return "falta el usuario (tunel --ajustar usuario=NOMBRE)";
    if (!existe(conf.chave)) return "falta la clave privada (tunel --instalar-clave ARCHIVO)";
    return "";
}

/* ------------------------------------------------------------ registro y estado */

static void anotar(const char *fmt, ...)
{
    char t[400], hora[32];
    va_list ap;
    va_start(ap, fmt);
    formatar_lista(t, sizeof t, fmt, ap);
    va_end(ap);
    for (char *p = t; *p; p++) if ((unsigned char)*p < 0x20) *p = '?';
    fuso_data_t d;
    agora_local(&d);
    formatar_data(hora, sizeof hora, "%Y-%m-%d %H:%M:%S", &d);
    imprimir("%s tunel: %s\n", hora, t);
    registrar("tunel: %s", t);
}

static void estado(const char *e, const char *fmt, ...)
{
    static char t[600], d[300];
    d[0] = 0;
    if (fmt) {
        va_list ap;
        va_start(ap, fmt);
        formatar_lista(d, sizeof d, fmt, ap);
        va_end(ap);
    }
    servicos_criar_pastas(DIR_ESTADO);
    int n = formatar_texto(t, sizeof t, "estado=%s\nservidor=%s:%u\ndesde=%u\ndetalle=%s\n", e, conf.servidor, conf.porta,
                           (unsigned)tempo_ms(), d);
    int fd = abrir(ARQ_ESTADO ".tmp", ABRIR_ESCREVER | ABRIR_CRIAR | ABRIR_TRUNCAR);
    if (fd < 0) return;
    escrever_tudo(fd, t, (unsigned)n);
    fechar(fd);
    apagar(ARQ_ESTADO);
    renomear(ARQ_ESTADO ".tmp", ARQ_ESTADO);
}

/* ¿Ha pedido el gestor de servicios que pare? (cierra la entrada, D216) */
static bool com_tubo;
static bool pedem_parar(void)
{
    if (!com_tubo) return false;
    int d = disponivel(ENTRADA);
    if (d == ERRO_PIPE_QUEBRADO) return true;
    if (d > 0) { char b[64]; if (ler(ENTRADA, b, sizeof b) <= 0) return true; }
    return false;
}

/* ------------------------------------------------------------ el servicio */

static int servico(void)
{
    com_tubo = tipo_descritor(ENTRADA) == TIPO_PIPE;
    conf_ler();
    if (!conf.activado) {
        anotar("desactivado (activado=no en %s): no se conecta a nada", ARQ_CONF);
        estado("desactivado", NULL);
        return 0;
    }
    const char *f = falta();
    if (f[0]) {
        anotar("activado, pero %s: no se conecta", f);
        estado("error", "%s", f);
        return 0;
    }
    unsigned sp = porta_sshd();
    char porta_t[8], vivo_t[40], redir[200], destino[200], kh_t[120];
    formatar_texto(porta_t, sizeof porta_t, "%u", conf.porta);
    formatar_texto(vivo_t, sizeof vivo_t, "ServerAliveInterval=%u", conf.vivo);
    formatar_texto(redir, sizeof redir, "%s:%u:127.0.0.1:%u", conf.escuta, conf.porta_remota, sp);
    formatar_texto(destino, sizeof destino, "%s@%s", conf.usuario, conf.servidor);
    bool kh_fixo = existe(conf.kh);
    formatar_texto(kh_t, sizeof kh_t, "UserKnownHostsFile=%s", conf.kh);
    char *av[32];
    int n = 0;
    av[n++] = "ssh"; av[n++] = "-N"; av[n++] = "-v"; av[n++] = "-p"; av[n++] = porta_t; av[n++] = "-i"; av[n++] = conf.chave;
    av[n++] = "-o"; av[n++] = "BatchMode=yes";
    av[n++] = "-o"; av[n++] = "ExitOnForwardFailure=yes";
    av[n++] = "-o"; av[n++] = vivo_t;
    av[n++] = "-o"; av[n++] = "ServerAliveCountMax=3";
    if (kh_fixo) { av[n++] = "-o"; av[n++] = kh_t; av[n++] = "-o"; av[n++] = "StrictHostKeyChecking=yes"; }
    else { av[n++] = "-o"; av[n++] = "StrictHostKeyChecking=accept-new"; }
    av[n++] = "--estado"; av[n++] = ARQ_ESTADO;
    av[n++] = "-R"; av[n++] = redir;
    av[n++] = destino;
    av[n] = NULL;
    anotar("activado: %s puerto %u, -R %s (al sshd de esta máquina)%s", destino, conf.porta, redir,
           kh_fixo ? "" : "; sin known_hosts fijo: se acepta la clave del servidor la primera vez");
    if (sp == 22 && !existe("/etc/ssh/authorized_keys") && !existe("/home/.ssh/authorized_keys"))
        anotar("aviso: el sshd no tiene authorized_keys: por el túnel nadie podrá entrar");
    unsigned espera = ESPERA_BASE;
    for (unsigned intento = 1;; intento++) {
        estado("conectando", "intento %u", intento);
        unsigned t0 = tempo_ms();
        int pid = executar("/bin/ssh", av);
        if (pid < 0) {
            anotar("no se puede lanzar /bin/ssh: %s", nome_erro(pid));
            estado("error", "no se puede lanzar /bin/ssh");
            return 1;
        }
        int codigo = -1;
        bool parar = false;
        for (;;) {
            int c = 0;
            int r = recolher(&c);
            if (r == pid) { codigo = c; break; }
            if (pedem_parar()) { parar = true; break; }
            dormir(200);
        }
        if (parar) {
            matar(pid);
            esperar(pid, &codigo);
            anotar("parada pedida por el gestor de servicios");
            estado("parado", NULL);
            return 0;
        }
        unsigned vida = tempo_ms() - t0;
        if (vida > VIDA_BOA) espera = ESPERA_BASE;
        anotar("la conexión terminó (código %d) tras %u s; se vuelve a llamar en %u s", codigo, vida / 1000, espera);
        estado("esperando", "terminó con el código %d; se vuelve a llamar en %u s (detalles en /logs/servicios/tunel.log)",
               codigo, espera);
        unsigned fim = tempo_ms() + espera * 1000u;
        while ((int)(fim - tempo_ms()) > 0) {
            if (pedem_parar()) { anotar("parada pedida por el gestor de servicios"); estado("parado", NULL); return 0; }
            dormir(200);
        }
        espera = espera * 2 > conf.espera_max ? conf.espera_max : espera * 2;
    }
}

/* ------------------------------------------------------------ órdenes */

/* El valor de «clave=» en un texto de líneas «clave=valor». */
static bool valor_de(const char *t, const char *k, char *dst, unsigned max)
{
    size_t kl = tam_texto(k);
    for (const char *p = t; *p;) {
        const char *fim = acha_char((char *)p, '\n');
        unsigned l = fim ? (unsigned)(fim - p) : (unsigned)tam_texto(p);
        if (l > kl && compara_texto_n(p, k, kl) == 0 && p[kl] == '=') {
            unsigned n = l - (unsigned)kl - 1;
            if (n >= max) n = max - 1;
            memcpy(dst, p + kl + 1, n);
            dst[n] = 0;
            return true;
        }
        if (!fim) break;
        p = fim + 1;
    }
    return false;
}

static int cmd_estado(void)
{
    conf_ler();
    servico_info_t sv[48];
    int n = servicos_ler_estado(sv, 48);
    bool marcha = false, auto_ = false;
    for (int i = 0; i < n; i++)
        if (compara_texto(sv[i].nome, "tunel") == 0) {
            marcha = compara_texto(sv[i].estado, SERV_E_MARCHA) == 0;
            auto_ = sv[i].arrancar;
        }
    imprimir("activado: %s; servicio: %s; arranque automático: %s\n", conf.activado ? "sí" : "no", marcha ? "en marcha" : "parado",
             auto_ ? "sí" : "no");
    imprimir("servidor: %s puerto %u, usuario: %s, puerto remoto: %s:%u -> sshd de esta máquina (%u)\n",
             conf.servidor[0] ? conf.servidor : "(vacío)", conf.porta, conf.usuario[0] ? conf.usuario : "(vacío)", conf.escuta,
             conf.porta_remota, porta_sshd());
    imprimir("clave: %s (%s); known_hosts: %s (%s)\n", conf.chave, existe(conf.chave) ? "puesta" : "NO HAY", conf.kh,
             existe(conf.kh) ? "fijo" : "no: la primera clave se acepta");
    static char t[1024];
    int fd = abrir(ARQ_ESTADO, ABRIR_LER);
    int k = fd >= 0 ? ler(fd, t, sizeof t - 1) : 0;
    if (fd >= 0) fechar(fd);
    t[k > 0 ? k : 0] = 0;
    char est[24], d[300];
    if (!marcha || !valor_de(t, "estado", est, sizeof est))
        copia_texto(est, !conf.activado ? "desactivado" : "desconectado", sizeof est);
    imprimir("estado: %s\n", est);
    static const char *const extra[] = { "detalle", "redirecciones", "canales" };
    for (unsigned i = 0; marcha && i < 3; i++)
        if (valor_de(t, extra[i], d, sizeof d) && d[0]) imprimir("  %s: %s\n", extra[i], d);
    return 0;
}

/* Cambia (o añade) «clave=valor» en el texto de la configuración. */
static int conf_poner(const char *viejo, const char *k, const char *v, char *nuevo, int max)
{
    int n = 0;
    bool puesto = false;
    size_t kl = tam_texto(k);
    for (const char *p = viejo; *p;) {
        const char *fim = acha_char((char *)p, '\n');
        int l = fim ? (int)(fim - p) : (int)tam_texto(p);
        const char *q = p;
        while (q < p + l && eh_espaco(*q)) q++;
        bool es = (size_t)(p + l - q) > kl && compara_texto_n(q, k, kl) == 0 && (q[kl] == '=' || eh_espaco(q[kl]));
        if (es) {
            if (!puesto) n += formatar_texto(nuevo + n, (unsigned)(max - n), "%s=%s\n", k, v);
            puesto = true;
        } else if (l > 0 && n + l + 2 < max) { memcpy(nuevo + n, p, (size_t)l); n += l; nuevo[n++] = '\n'; }
        p += l + (fim ? 1 : 0);
    }
    if (!puesto) n += formatar_texto(nuevo + n, (unsigned)(max - n), "%s=%s\n", k, v);
    nuevo[n] = 0;
    return n;
}

static int conf_mudar(int nk, const char **ks, const char **vs)
{
    static char viejo[4096], nuevo[4600];
    int fd = abrir(ARQ_CONF, ABRIR_LER);
    int n = fd >= 0 ? ler(fd, viejo, sizeof viejo - 1) : 0;
    if (fd >= 0) fechar(fd);
    viejo[n > 0 ? n : 0] = 0;
    if (!viejo[0]) copia_texto(viejo, "# /etc/ssh/tunel.conf - llamar a casa (D603): ver «tunel --ayuda».\n", sizeof viejo);
    for (int i = 0; i < nk; i++) {
        int m = conf_poner(viejo, ks[i], vs[i], nuevo, sizeof nuevo);
        if (m >= (int)sizeof viejo) return ERRO_SEM_MEMORIA;
        memcpy(viejo, nuevo, (size_t)m + 1);
    }
    return conf_gravar(REL_CONF, viejo, (int)tam_texto(viejo));
}

static int pedir_servico(const char *ordem)
{
    char r[160];
    int e = servicos_pedir(ordem, "tunel", r, sizeof r);
    if (e != 0) imprimir_em(ERROS, "tunel: servicio %s tunel: %s\n", ordem, e == 1 ? r : nome_erro(e));
    return e;
}

static int cmd_ajustar(int argc, char **argv, int desde)
{
    if (falta_admin("tunel")) return 1;
    if (desde >= argc) { imprimir_em(ERROS, "tunel: --ajustar clave=valor...\n"); return 2; }
    const char *ks[16], *vs[16];
    static char buf[16][160];
    int nk = 0;
    for (int i = desde; i < argc && nk < 16; i++) {
        copia_texto(buf[nk], argv[i], sizeof buf[nk]);
        char *v = acha_char(buf[nk], '=');
        if (!v) { imprimir_em(ERROS, "tunel: «%s»: falta =valor\n", argv[i]); return 2; }
        *v++ = 0;
        const char *k = buf[nk];
        unsigned p;
        bool ok = ((compara_texto(k, "servidor") == 0 || compara_texto(k, "escucha_remota") == 0) && (!v[0] || nome_ok(v, true))) ||
                  (compara_texto(k, "usuario") == 0 && (!v[0] || nome_ok(v, false))) ||
                  ((compara_texto(k, "puerto") == 0 || compara_texto(k, "puerto_remoto") == 0) && porta_ok(v, &p)) ||
                  (compara_texto(k, "vivo") == 0 && texto_para_int(v) >= 5 && texto_para_int(v) <= 600) ||
                  (compara_texto(k, "espera_max") == 0 && texto_para_int(v) >= 5 && texto_para_int(v) <= 3600);
        if (!ok) { imprimir_em(ERROS, "tunel: opción o valor no admitido: %s\n", argv[i]); return 2; }
        ks[nk] = k;
        vs[nk] = v;
        nk++;
    }
    int r = conf_mudar(nk, ks, vs);
    if (r < 0) { imprimir_em(ERROS, "tunel: no se pudo guardar: %s\n", nome_erro(r)); return 1; }
    for (int i = 0; i < nk; i++) imprimir("tunel: %s=%s guardado\n", ks[i], vs[i]);
    if (!conf_persistente()) imprimir("tunel: aviso: sin SAGUI-CONF (modo en vivo) se pierde al apagar\n");
    return 0;
}

static int cmd_activar(bool sim)
{
    if (falta_admin("tunel")) return 1;
    conf_ler();
    if (sim) {
        const char *f = falta();
        if (f[0]) { imprimir_em(ERROS, "tunel: no se puede activar: %s\n", f); return 1; }
    }
    const char *k = "activado", *v = sim ? "si" : "no";
    int r = conf_mudar(1, &k, &v);
    if (r < 0) { imprimir_em(ERROS, "tunel: no se pudo guardar: %s\n", nome_erro(r)); return 1; }
    if (sim) {
        pedir_servico("activar");
        int e = pedir_servico("reiniciar");
        if (e != 0) e = pedir_servico("iniciar");
        imprimir("tunel: activado: llamará a %s@%s:%u y volverá a llamar si se corta\n", conf.usuario, conf.servidor, conf.porta);
        return e == 0 ? 0 : 1;
    }
    pedir_servico("desactivar");
    pedir_servico("parar");
    imprimir("tunel: desactivado y parado\n");
    return 0;
}

static int cmd_instalar_chave(const char *arq)
{
    if (falta_admin("tunel")) return 1;
    static char t[4096];
    int fd = abrir(arq, ABRIR_LER);
    if (fd < 0) { imprimir_em(ERROS, "tunel: %s: %s\n", arq, nome_erro(fd)); return 1; }
    int n = ler(fd, t, sizeof t - 1);
    fechar(fd);
    t[n > 0 ? n : 0] = 0;
    if (n <= 0 || !comeca_com(t, "-----BEGIN OPENSSH PRIVATE" " KEY-----")) {
        memset(t, 0, sizeof t);
        imprimir_em(ERROS, "tunel: %s no es una clave privada de OpenSSH (ssh-keygen -t ed25519 -N '')\n", arq);
        return 1;
    }
    int r = conf_gravar(REL_CHAVE, t, n);
    memset(t, 0, sizeof t);
    if (r < 0) { imprimir_em(ERROS, "tunel: no se pudo guardar la clave: %s\n", nome_erro(r)); return 1; }
    imprimir("tunel: clave instalada en %s (solo la lee root)\n", CHAVE_PADRAO);
    return 0;
}

int principal(int argc, char **argv)
{
    if (argc < 2) return servico();
    const char *a = argv[1];
    if (compara_texto(a, "--ayuda") == 0 || compara_texto(a, "--help") == 0 || compara_texto(a, "-h") == 0) {
        escrever_texto(SAIDA, AYUDA);
        return 0;
    }
    if (compara_texto(a, "--estado") == 0) return cmd_estado();
    if (compara_texto(a, "--activar") == 0) return cmd_activar(true);
    if (compara_texto(a, "--desactivar") == 0) return cmd_activar(false);
    if (compara_texto(a, "--ajustar") == 0) return cmd_ajustar(argc, argv, 2);
    if (compara_texto(a, "--instalar-clave") == 0 && argc == 3) return cmd_instalar_chave(argv[2]);
    if (compara_texto(a, "--servicio") == 0) return servico();
    escrever_texto(ERROS, AYUDA);
    return 2;
}
