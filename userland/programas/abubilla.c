// SPDX-License-Identifier: GPL-3.0-only
/* abubilla - mensajería de SaguiOS (D542). Fase 1: Matrix.
 *
 *   abubilla                          abre la ventana (si no hay sesión, pide servidor, usuario y contraseña)
 *   abubilla --iniciar-sesion SERVIDOR USUARIO [--cacert F] [--inseguro]
 *                                     inicia la sesión sin ventana; la contraseña se lee de la entrada estándar
 *   abubilla --cerrar-sesion          cierra la sesión (en el servidor) y borra el token del llavero
 *   abubilla --consola [--espera MS]  la misma cuenta sin ventana: escribe lo que llega y acepta las órdenes (/ayuda)
 *   abubilla --arrancar               lo lanza el escritorio al entrar: abre la ventana solo si la persona lo dejó activado
 *
 * El token de acceso se guarda cifrado en el llavero de la cuenta (D485, chaveiro.h), nunca en claro. La ventana tiene
 * la lista de salas a la izquierda (con los mensajes sin leer), la conversación y la caja de escribir. Un hilo
 * sincroniza (long polling de /sync) y otro hace las acciones (enviar, subir, unirse...), así la interfaz nunca espera
 * a la red. Las órdenes que empiezan por «/» valen igual en la ventana y en la consola (/ayuda).
 *
 * Los protocolos entran por la tabla protocolo_t (abubilla_proto.h): Matrix es abubilla_matrix.h; XMPP y el cifrado de
 * extremo a extremo (vodozemac) son fases siguientes y no cambian esta interfaz. */
#include "gui.h"
#include "imagem.h"
#include "chaveiro.h"
#include "sonidos.h"
#include "abubilla_matrix.h"

#define LATERAL     270
#define TOPO        44
#define BASE        150
#define MARGEM      10
#define SALAS_MAX   64
#define MSGS_MAX    300
#define DIR_CONF    "/home/.config/abubilla"
#define ARQ_CUENTA  DIR_CONF "/cuenta"
#define ARQ_AJUSTES DIR_CONF "/ajustes"
#define DIR_TMP     "/tmp/abubilla"

/* ------------------------------------------------------------- modelo */

typedef struct {
    char   id[AB_ID];
    char   nombre[AB_NOMBRE];
    bool   directa, cifrada, invitacion;
    int    no_leidos;
    abmsg_t *m;
    int    n, cap;
    char   escribe[160];
    char   leido_ev[AB_ID];       /* el último evento que otra persona marcó como leído */
    unsigned orden;               /* actividad: la mayor, arriba */
    bool   entro;                 /* ya hubo historial cargado */
    char   contacto[AB_ID];       /* directas: el otro */
    bool   favorita;
} sala_t;

typedef struct { char id[AB_ID]; int estado; char msg[96]; } pres_t;
static pres_t pres[256];
static int npres;
static int mi_estado = PR_DISPONIBLE;   /* PR_DESCONECTADO = invisible */
static char mi_msg[96];
static int tema_color;                  /* 0 = el acento del sistema */
static volatile int zumbido_pend;       /* llegó un zumbido: la ventana se sacude */

static const protocolo_t *proto = &mx_protocolo;
static mx_t cta;
static bool hay_cuenta;
static sala_t salas[SALAS_MAX];
static int nsalas;
static mutex_t trava = MUTEX_INICIAL;
static volatile uint32_t version;          /* cambia con cada novedad: la ventana se repinta */
static char actual[AB_ID];                 /* la sala abierta */
static volatile int estado_red = AB_CONECTANDO;
static char estado_txt[160];
static volatile bool sincronizado;
static volatile bool parar;
static bool modo_consola;
static unsigned ult_entrada;               /* tempo_ms() de la última tecla o clic (¿mira la persona la ventana?) */
static unsigned orden_cont;
static int bandeja_ultima = -2;
static char nota_sala[AB_ID];

static void registrar_msg(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

static bool texto_contiene(const char *h, const char *a) { for (; *h; h++) { const char *x = h, *y = a; while (*x && *y && *x == *y) { x++; y++; } if (!*y) return true; } return false; }

static void cambio(void) { atomico_inc32(&version); }

static sala_t *sala_buscar(const char *id)
{
    for (int i = 0; i < nsalas; i++) if (!compara_texto(salas[i].id, id)) return &salas[i];
    return NULL;
}

static sala_t *sala_crear(const char *id)
{
    sala_t *s = sala_buscar(id);
    if (s) return s;
    if (nsalas >= SALAS_MAX) return NULL;
    s = &salas[nsalas++];
    memset(s, 0, sizeof *s);
    copia_texto(s->id, id, sizeof s->id);
    s->orden = ++orden_cont;
    return s;
}

static void msg_liberar(abmsg_t *a) { libera(a->texto); a->texto = NULL; }

static int total_no_leidos(void)
{
    int t = 0;
    for (int i = 0; i < nsalas; i++) if (!salas[i].invitacion) t += salas[i].no_leidos;
    return t;
}

/* Pone el icono de la bandeja del sistema con el total de no leídos (D542). */
static void bandeja_actualizar(void)
{
    mutex_tomar(&trava);
    int t = total_no_leidos();
    for (int i = 0; i < nsalas; i++) if (salas[i].invitacion) t++;
    mutex_largar(&trava);
    if (t != bandeja_ultima) { bandeja_ultima = t; bandeja_app((unsigned)t); registrar("abubilla: bandeja %d no leidos\n", t); }
}

static void registrar_msg(const char *fmt, ...)
{
    char t[400];
    va_list ap;
    va_start(ap, fmt);
    formatar_lista(t, sizeof t, fmt, ap);
    va_end(ap);
    registrar("abubilla: %s\n", t);
    if (modo_consola) imprimir("%s\n", t);
}

/* Una nota para la persona, en la conversación abierta (o en la pantalla de la consola). Solo local. */
static void nota(const char *fmt, ...)
{
    char t[300];
    va_list ap;
    va_start(ap, fmt);
    formatar_lista(t, sizeof t, fmt, ap);
    va_end(ap);
    registrar("abubilla: nota: %s\n", t);
    if (modo_consola) { imprimir("* %s\n", t); return; }
    mutex_tomar(&trava);
    sala_t *s = sala_buscar(actual);
    if (s) {
        if (s->n >= MSGS_MAX) { msg_liberar(&s->m[0]); memmove(&s->m[0], &s->m[1], (size_t)(s->n - 1) * sizeof s->m[0]); s->n--; }
        if (s->n >= s->cap) {
            int nc = s->cap ? s->cap * 2 : 32;
            abmsg_t *x = realoca(s->m, (size_t)nc * sizeof *x);
            if (x) { s->m = x; s->cap = nc; }
        }
        if (s->n < s->cap) {
            abmsg_t *a = &s->m[s->n++];
            memset(a, 0, sizeof *a);
            a->tipo = MT_SISTEMA;
            size_t l = tam_texto(t);
            a->texto = aloca(l + 1);
            if (a->texto) memcpy(a->texto, t, l + 1);
        }
    }
    mutex_largar(&trava);
    cambio();
}

/* ------------------------------------------------------------- llamadas del protocolo */

enum { J_ENVIAR, J_FICHERO, J_UNIR, J_CREAR, J_SALIR, J_ESCRIBIR, J_LEIDO, J_DESCARGAR, J_LOGIN, J_PRESENCIA, J_FAVORITA, J_ZUMBIDO };
static bool trabajo_poner(int tipo, const char *sala, const char *texto, const char *extra, int n);

static pres_t *pres_de(const char *id, bool crear)
{
    for (int i = 0; i < npres; i++) if (!compara_texto(pres[i].id, id)) return &pres[i];
    if (!crear || npres >= 256) return NULL;
    memset(&pres[npres], 0, sizeof pres[0]);
    copia_texto(pres[npres].id, id, sizeof pres[0].id);
    return &pres[npres++];
}

static void avisar_texto(const char *t)
{
    registrar("abubilla: aviso: %s\n", t);
    if (!modo_consola) aviso_tela(t, NULL);
    sonido_evento("mensaje");
}

static void cb_presencia(void *ctx, const char *usuario, int estado, const char *msg)
{
    (void)ctx;
    mutex_tomar(&trava);
    pres_t *p = pres_de(usuario, true);
    int antes = p ? p->estado : 0;
    char nombre[AB_NOMBRE] = "";
    if (p) {
        p->estado = estado;
        copia_texto(p->msg, msg, sizeof p->msg);
        for (int i = 0; i < nsalas; i++) if (!compara_texto(salas[i].contacto, usuario)) copia_texto(nombre, salas[i].nombre, sizeof nombre);
    }
    mutex_largar(&trava);
    registrar("abubilla: presencia %s %d '%s'\n", usuario, estado, msg);
    if (modo_consola) imprimir("%s esta %s%s%s\n", usuario, estado == PR_DISPONIBLE ? "disponible" : estado == PR_AUSENTE ? "ausente" : "desconectado", msg[0] ? ": " : "", msg);
    if (p && sincronizado && !antes && estado == PR_DISPONIBLE) {   /* un contacto se conecta: el aviso que sube de la esquina */
        char t[160];
        formatar_texto(t, sizeof t, _("%s se ha conectado"), nombre[0] ? nombre : usuario);
        avisar_texto(t);
    }
    cambio();
}

static void cb_favorita(void *ctx, const char *sala, int si)
{
    (void)ctx;
    mutex_tomar(&trava);
    sala_t *s = sala_crear(sala);
    if (s) s->favorita = si != 0;
    mutex_largar(&trava);
    cambio();
}

static void cb_sala(void *ctx, const char *id, const char *nombre, int directa, int cifrada, int invitacion, int no_leidos, const char *contacto)
{
    (void)ctx;
    mutex_tomar(&trava);
    sala_t *s = sala_crear(id);
    if (s) {
        bool nueva = !s->nombre[0];
        copia_texto(s->nombre, nombre, sizeof s->nombre);
        if (contacto[0]) copia_texto(s->contacto, contacto, sizeof s->contacto);
        s->directa = directa;
        s->cifrada = cifrada;
        bool era_inv = s->invitacion;
        s->invitacion = invitacion;
        if (no_leidos >= 0) s->no_leidos = !compara_texto(actual, id) ? 0 : no_leidos;
        if (nueva || (era_inv && !invitacion)) s->orden = ++orden_cont;
        if (invitacion && (nueva || !era_inv) && sincronizado)
            registrar("abubilla: invitacion a %s\n", nombre);
    }
    mutex_largar(&trava);
    cambio();
    bandeja_actualizar();
}

static void avisar(const sala_t *s, const abmsg_t *a)
{
    char t[240], txt[140];
    const char *c = a->tipo == MT_CIFRADO ? "(mensaje cifrado)" : a->tipo == MT_IMAGEN ? "[Imagen]" : a->tipo == MT_FICHERO ? "[Fichero]" : a->texto ? a->texto : "";
    copia_texto(txt, c, sizeof txt);
    if (s->directa) formatar_texto(t, sizeof t, "%s: %s", a->nombre, txt);
    else formatar_texto(t, sizeof t, "%s en %s: %s", a->nombre, s->nombre, txt);
    avisar_texto(t);   /* D484/D542: la acción «mensaje», con el canto de la abubilla de serie */
}

static void cb_mensaje(void *ctx, const char *sala, const abmsg_t *a, int nuevo)
{
    (void)ctx;
    bool avisa = false, leer = false;
    char evid[AB_ID] = "";
    mutex_tomar(&trava);
    sala_t *s = sala_crear(sala);
    if (s) {
        bool dup = false;
        if (a->id[0]) for (int i = 0; i < s->n && !dup; i++) if (!compara_texto(s->m[i].id, a->id)) dup = true;
        if (!dup) {
            if (s->n >= MSGS_MAX) { msg_liberar(&s->m[0]); memmove(&s->m[0], &s->m[1], (size_t)(s->n - 1) * sizeof s->m[0]); s->n--; }
            if (s->n >= s->cap) {
                int nc = s->cap ? s->cap * 2 : 32;
                abmsg_t *x = realoca(s->m, (size_t)nc * sizeof *x);
                if (x) { s->m = x; s->cap = nc; }
            }
            if (s->n < s->cap) {
                abmsg_t *d = &s->m[s->n++];
                *d = *a;
                d->texto = NULL;
                if (a->texto) { size_t l = tam_texto(a->texto); d->texto = aloca(l + 1); if (d->texto) memcpy(d->texto, a->texto, l + 1); }
                s->orden = ++orden_cont;
                if (nuevo && !a->propio && sincronizado) {
                    bool mirando = !compara_texto(actual, sala) && tempo_ms() - ult_entrada < 8000;
                    avisa = !mirando;
                    leer = mirando && !modo_consola;
                    if (!mirando && !a->propio) { /* el recuento lo da el servidor en la siguiente sincronización */ }
                    copia_texto(evid, a->id, sizeof evid);
                }
                if (nuevo && !a->propio && a->tipo == MT_ZUMBIDO) { zumbido_pend = 1; registrar("abubilla: zumbido de %s\n", a->nombre); }
                if (modo_consola) {
                    const char *c = a->tipo == MT_CIFRADO ? "(mensaje cifrado: Abubilla aun no puede leerlo)" : a->texto ? a->texto : "";
                    if (a->tipo == MT_IMAGEN || a->tipo == MT_FICHERO) {
                        if (a->tipo == MT_CIFRADO) c = "(adjunto cifrado)";
                        imprimir("[%s] %s: <%s %s %u bytes>%s\n", s->nombre, a->nombre, a->tipo == MT_IMAGEN ? "imagen" : "fichero", a->fichero, a->tam, nuevo ? "" : " (historial)");
                    } else imprimir("[%s] %s: %s%s\n", s->nombre, a->nombre, c, nuevo ? "" : " (historial)");
                }
                registrar("abubilla: msg %s %s %d%s\n", s->nombre, a->nombre, a->tipo, nuevo ? " nuevo" : "");
            }
        }
        if (avisa) avisar(s, a);
    }
    mutex_largar(&trava);
    cambio();
    if (leer && evid[0]) proto->leido(&cta, sala, evid);
}

static void cb_edicion(void *ctx, const char *sala, const char *ev, const char *texto)
{
    (void)ctx;
    mutex_tomar(&trava);
    sala_t *s = sala_buscar(sala);
    for (int i = 0; s && i < s->n; i++)
        if (!compara_texto(s->m[i].id, ev)) {
            size_t l = tam_texto(texto);
            char *t = aloca(l + 1);
            if (t) { memcpy(t, texto, l + 1); libera(s->m[i].texto); s->m[i].texto = t; s->m[i].editado = true; }
            registrar("abubilla: edicion %s\n", s->nombre);
            if (modo_consola) imprimir("[%s] %s (editado): %s\n", s->nombre, s->m[i].nombre, texto);
            break;
        }
    mutex_largar(&trava);
    cambio();
}

static void cb_escribiendo(void *ctx, const char *sala, const char *quienes)
{
    (void)ctx;
    mutex_tomar(&trava);
    sala_t *s = sala_crear(sala);
    if (s) {
        char ant[160];
        copia_texto(ant, s->escribe, sizeof ant);
        copia_texto(s->escribe, quienes, sizeof s->escribe);
        if (compara_texto(ant, quienes)) {
            registrar("abubilla: escribiendo [%s] '%s'\n", s->nombre, quienes);
            if (modo_consola && quienes[0]) imprimir("[%s] %s esta escribiendo...\n", s->nombre, quienes);
        }
    }
    mutex_largar(&trava);
    cambio();
}

static void cb_recibo(void *ctx, const char *sala, const char *ev, const char *quien)
{
    (void)ctx;
    mutex_tomar(&trava);
    sala_t *s = sala_buscar(sala);
    if (s) {
        copia_texto(s->leido_ev, ev, sizeof s->leido_ev);
        registrar("abubilla: recibo %s leido por %s\n", s->nombre, quien);
        if (modo_consola) imprimir("[%s] leido por %s\n", s->nombre, quien);
    }
    mutex_largar(&trava);
    cambio();
}

static void cb_salio(void *ctx, const char *sala)
{
    (void)ctx;
    mutex_tomar(&trava);
    for (int i = 0; i < nsalas; i++)
        if (!compara_texto(salas[i].id, sala)) {
            for (int k = 0; k < salas[i].n; k++) msg_liberar(&salas[i].m[k]);
            libera(salas[i].m);
            salas[i] = salas[--nsalas];
            if (!compara_texto(actual, sala)) actual[0] = 0;
            break;
        }
    mutex_largar(&trava);
    cambio();
    bandeja_actualizar();
}

static void cb_estado(void *ctx, int estado, const char *texto)
{
    (void)ctx;
    if (estado_red != estado) {
        registrar("abubilla: estado %s\n", estado == AB_EN_LINEA ? "en linea" : estado == AB_SIN_RED ? "sin red" : estado == AB_CADUCADA ? "sesion caducada" : _("conectando"));
        if (modo_consola) imprimir("estado: %s\n", estado == AB_EN_LINEA ? "en linea" : estado == AB_SIN_RED ? "sin conexion" : estado == AB_CADUCADA ? "sesion caducada" : _("conectando"));
    }
    estado_red = estado;
    copia_texto(estado_txt, texto, sizeof estado_txt);
    cambio();
}

static void cb_sincronizado(void *ctx)
{
    (void)ctx;
    sincronizado = true;
    mutex_tomar(&trava);
    int n = nsalas;
    mutex_largar(&trava);
    registrar("abubilla: sincronizado, %d salas\n", n);
    trabajo_poner(J_PRESENCIA, "", mi_msg, NULL, mi_estado);   /* tu estado y tu mensaje personal, al conectar */
    cambio();
    bandeja_actualizar();
}

static const abcb_t callbacks = { cb_sala, cb_presencia, cb_favorita, cb_mensaje, cb_edicion, cb_escribiendo, cb_recibo, cb_salio, cb_estado, cb_sincronizado };

/* ------------------------------------------------------------- cuenta, llavero y ajustes */

static bool arrancar_con_sesion;

static void conf_asegurar(void) { criar_pasta("/home/.config"); criar_pasta(DIR_CONF); }

static int leer_texto(const char *arq, char *t, int max)
{
    int fd = abrir(arq, ABRIR_LER);
    if (fd < 0) return -1;
    int n = ler(fd, t, (unsigned)(max - 1));
    fechar(fd);
    if (n < 0) return -1;
    t[n] = 0;
    return n;
}

static const char *linea_valor(const char *t, const char *clave, char *d, int max);
static void ajustes_leer(void)
{
    char t[400], v[100];
    arrancar_con_sesion = false;
    if (leer_texto(ARQ_AJUSTES, t, sizeof t) < 0) return;
    arrancar_con_sesion = linea_valor(t, "arrancar", v, sizeof v) && v[0] == '1';
    if (linea_valor(t, "estado", v, sizeof v)) { int e = texto_para_int(v); if (e >= 0 && e <= 3) mi_estado = e; }
    if (linea_valor(t, "mensaje", v, sizeof v)) copia_texto(mi_msg, v, sizeof mi_msg);
    if (linea_valor(t, "tema", v, sizeof v)) { int e = texto_para_int(v); if (e >= 0 && e <= 4) tema_color = e; }
}

static void ajustes_guardar(void)
{
    conf_asegurar();
    char t[260];
    int n = formatar_texto(t, sizeof t, "arrancar=%d\nestado=%d\ntema=%d\nmensaje=%s\n", arrancar_con_sesion ? 1 : 0, mi_estado, tema_color, mi_msg);
    int fd = abrir(ARQ_AJUSTES, ABRIR_ESCREVER | ABRIR_CRIAR | ABRIR_TRUNCAR);
    if (fd >= 0) { escrever_tudo(fd, t, (unsigned)n); fechar(fd); }
}

static void servicio_llavero(char *d, int max) { formatar_texto(d, (size_t)max, "abubilla:%s", cta.user_id); }

/* Guarda la cuenta (sin el token) y el token en el llavero cifrado. */
static int cuenta_guardar(char *err, int max)
{
    conf_asegurar();
    chaveiro_t c;
    int r = chaveiro_abrir(&c);
    if (r != CHAV_ABERTO) { copia_texto(err, "el llavero está cerrado: ábrelo con «dav llavero abrir»", (size_t)max); chaveiro_fechar(&c); return -1; }
    char srv[CHAVEIRO_SERVICO_MAX];
    servicio_llavero(srv, sizeof srv);
    if (chaveiro_por(&c, srv, cta.token) < 0) { copia_texto(err, "no pude guardar el token en el llavero", (size_t)max); chaveiro_fechar(&c); return -1; }
    chaveiro_fechar(&c);
    char t[700];
    int n = formatar_texto(t, sizeof t, "base=%s\nuser=%s\ndevice=%s\ncacert=%s\ninseguro=%d\n", cta.base_txt, cta.user_id, cta.device, cta.cacert, cta.inseguro ? 1 : 0);
    int fd = abrir(ARQ_CUENTA, ABRIR_ESCREVER | ABRIR_CRIAR | ABRIR_TRUNCAR);
    if (fd < 0) { copia_texto(err, "no pude guardar la cuenta", (size_t)max); return -1; }
    mudar_permisos(ARQ_CUENTA, 0600);
    escrever_tudo(fd, t, (unsigned)n);
    fechar(fd);
    return 0;
}

static const char *linea_valor(const char *t, const char *clave, char *d, int max)
{
    size_t k = tam_texto(clave);
    for (const char *p = t; *p;) {
        if (!compara_texto_n(p, clave, k) && p[k] == '=') {
            const char *v = p + k + 1;
            int n = 0;
            while (v[n] && v[n] != '\n' && v[n] != '\r' && n < max - 1) { d[n] = v[n]; n++; }
            d[n] = 0;
            return d;
        }
        const char *e = acha_char(p, '\n');
        if (!e) break;
        p = e + 1;
    }
    d[0] = 0;
    return NULL;
}

/* Carga la cuenta del disco y su token del llavero. 0 = lista; 1 = no hay cuenta; < 0 = llavero cerrado o dañado. */
static int cuenta_cargar(char *err, int max)
{
    char t[800], v[300];
    if (leer_texto(ARQ_CUENTA, t, sizeof t) < 0) return 1;
    memset(&cta, 0, sizeof cta);
    cta.espera_ms = 25000;
    linea_valor(t, "base", cta.base_txt, sizeof cta.base_txt);
    linea_valor(t, "user", cta.user_id, sizeof cta.user_id);
    linea_valor(t, "device", cta.device, sizeof cta.device);
    linea_valor(t, "cacert", cta.cacert, sizeof cta.cacert);
    linea_valor(t, "inseguro", v, sizeof v);
    cta.inseguro = v[0] == '1';
    if (!cta.base_txt[0] || !cta.user_id[0]) return 1;
    chaveiro_t c;
    int r = chaveiro_abrir(&c);
    if (r != CHAV_ABERTO) { copia_texto(err, "el llavero está cerrado: ábrelo con «dav llavero abrir»", (size_t)max); chaveiro_fechar(&c); return -1; }
    char srv[CHAVEIRO_SERVICO_MAX];
    servicio_llavero(srv, sizeof srv);
    const char *tk = chaveiro_ler(&c, srv);
    if (!tk) { copia_texto(err, "no hay token en el llavero: inicia la sesión otra vez", (size_t)max); chaveiro_fechar(&c); return -1; }
    copia_texto(cta.token, tk, sizeof cta.token);
    chaveiro_fechar(&c);
    if (!mx_preparar(&cta, err, max)) return -1;
    return 0;
}

static void cuenta_borrar(void)
{
    chaveiro_t c;
    if (chaveiro_abrir(&c) == CHAV_ABERTO) {
        char srv[CHAVEIRO_SERVICO_MAX];
        servicio_llavero(srv, sizeof srv);
        chaveiro_tirar(&c, srv);
    }
    chaveiro_fechar(&c);
    apagar(ARQ_CUENTA);
}

/* ------------------------------------------------------------- hilos: sincronización y acciones */

static void *hilo_sync(void *arg)
{
    (void)arg;
    unsigned espera = 1000;
    cb_estado(NULL, AB_CONECTANDO, _("conectando"));
    while (!parar) {
        int r = proto->sincronizar(&cta, &callbacks, NULL);
        if (r == 0) { cb_estado(NULL, AB_EN_LINEA, _("en línea")); espera = 1000; continue; }
        if (r == -2) { cb_estado(NULL, AB_CADUCADA, _("la sesión ha caducado")); return NULL; }
        cb_estado(NULL, AB_SIN_RED, _("sin conexión: reintentando"));
        dormir(espera);
        if (espera < 15000) espera *= 2;
    }
    return NULL;
}

typedef struct { int tipo; char sala[AB_ID]; char *texto; char *extra; int n; } trabajo_t;
#define COLA_MAX 32
static trabajo_t cola[COLA_MAX];
static int cola_ini, cola_fin;
static mutex_t cola_trava = MUTEX_INICIAL;
static semaforo_t cola_sem;

static bool trabajo_poner(int tipo, const char *sala, const char *texto, const char *extra, int n)
{
    mutex_tomar(&cola_trava);
    if ((cola_fin + 1) % COLA_MAX == cola_ini) { mutex_largar(&cola_trava); return false; }
    trabajo_t *t = &cola[cola_fin];
    memset(t, 0, sizeof *t);
    t->tipo = tipo;
    copia_texto(t->sala, sala ? sala : "", sizeof t->sala);
    if (texto) { size_t l = tam_texto(texto); t->texto = aloca(l + 1); if (t->texto) memcpy(t->texto, texto, l + 1); }
    if (extra) { size_t l = tam_texto(extra); t->extra = aloca(l + 1); if (t->extra) memcpy(t->extra, extra, l + 1); }
    t->n = n;
    cola_fin = (cola_fin + 1) % COLA_MAX;
    mutex_largar(&cola_trava);
    semaforo_sinalizar(&cola_sem);
    return true;
}

static void nombre_seguro(const char *f, char *d, int max)
{
    int k = 0;
    for (const char *p = f; *p && k < max - 1; p++) d[k++] = (*p == '/' || *p == '\\' || (unsigned char)*p < 32) ? '_' : *p;
    d[k] = 0;
    if (!d[0] || !compara_texto(d, ".") || !compara_texto(d, "..")) copia_texto(d, "fichero", (size_t)max);
}

static imagem_t vista_img;
static bool vista_ok;
static char vista_pie[160];

static void descarga_hecha(const char *ruta, int accion, const abmsg_t *a)
{
    info_arquivo_t inf;
    unsigned tam = info_arquivo(ruta, &inf) == 0 ? inf.tamanho : 0;
    registrar("abubilla: descarga %s %u bytes\n", ruta, tam);
    if (accion == 0) {   /* ver: la miniatura (o la imagen) en la ventana */
        imagem_t im;
        int r = imagem_ler(ruta, &im);
        if (r != 0) { nota(_("No puedo mostrar %s: %s"), a->fichero, imagem_erro(r)); return; }
        mutex_tomar(&trava);
        if (vista_ok) imagem_liberar(&vista_img);
        vista_img = im;
        vista_ok = true;
        formatar_texto(vista_pie, sizeof vista_pie, "%s - %dx%d (Esc: cerrar, /abrir 1: ampliar)", a->fichero, im.larg, im.alt);
        mutex_largar(&trava);
        registrar("abubilla: imagen %dx%d %s\n", im.larg, im.alt, a->fichero);
        if (modo_consola) imprimir("imagen %dx%d: %s\n", im.larg, im.alt, a->fichero);
        cambio();
    } else if (accion == 2) {   /* abrir con la aplicación adecuada */
        char *argv[3] = { NULL, (char *)ruta, NULL };
        bool img = comeca_com(a->mime, "image/") || a->tipo == MT_IMAGEN;
        argv[0] = img ? "visor" : "arquivos";
        if (!img) { static char dir[96]; copia_texto(dir, ruta, sizeof dir); char *b = acha_ultimo_char(dir, '/'); if (b) *b = 0; argv[1] = dir; }
        int pid = executar(img ? "/bin/visor" : "/bin/arquivos", argv);
        registrar("abubilla: abrir %s (pid %d)\n", ruta, pid);
        nota(_("Abierto %s"), a->fichero);
    } else nota(_("Guardado en %s (%u bytes)"), ruta, tam);
}

static void *hilo_acciones(void *arg)
{
    (void)arg;
    for (;;) {
        semaforo_tomar(&cola_sem);
        mutex_tomar(&cola_trava);
        trabajo_t t = cola[cola_ini];
        cola_ini = (cola_ini + 1) % COLA_MAX;
        mutex_largar(&cola_trava);
        char err[200] = "";
        int r = 0;
        switch (t.tipo) {
        case J_ENVIAR:
            r = proto->enviar_texto(&cta, t.sala, t.texto, t.extra, err, sizeof err);
            if (r < 0) nota(_("No se pudo enviar: %s"), err); else registrar("abubilla: enviado\n");
            break;
        case J_FICHERO:
            r = proto->enviar_fichero(&cta, t.sala, t.texto, err, sizeof err);
            if (r < 0) nota(_("No se pudo subir: %s"), err); else registrar("abubilla: fichero subido %s\n", t.texto);
            break;
        case J_UNIR:
            r = proto->unirse(&cta, t.texto, err, sizeof err);
            if (r < 0) nota(_("No se pudo entrar en %s: %s"), t.texto, err); else nota(_("Te has unido a %s"), t.texto);
            break;
        case J_CREAR:
            r = proto->crear_sala(&cta, t.texto, err, sizeof err);
            if (r < 0) nota(_("No se pudo crear la sala: %s"), err); else nota(_("Sala %s creada"), t.texto);
            break;
        case J_SALIR:
            r = proto->salir_sala(&cta, t.sala, err, sizeof err);
            if (r < 0) nota(_("No se pudo salir de la sala: %s"), err); else registrar("abubilla: salio de la sala\n");
            break;
        case J_ESCRIBIR: proto->escribiendo(&cta, t.sala, t.n); break;
        case J_PRESENCIA: r = proto->presencia(&cta, t.n == PR_OCUPADO ? PR_AUSENTE : t.n, t.texto ? t.texto : ""); registrar("abubilla: presencia propia %d\n", t.n); break;
        case J_FAVORITA: r = proto->favorita(&cta, t.sala, t.n); break;
        case J_ZUMBIDO: r = proto->zumbido(&cta, t.sala); if (r < 0) nota(_("No se pudo enviar el zumbido")); else registrar("abubilla: zumbido enviado\n"); break;
        case J_LEIDO: if (t.texto) proto->leido(&cta, t.sala, t.texto); break;
        case J_DESCARGAR: {
            /* texto = url, extra = destino, n = accion*4 + miniatura; el mensaje va en la sala (id del evento en sala) */
            abmsg_t a;
            memset(&a, 0, sizeof a);
            mutex_tomar(&trava);
            for (int i = 0; i < nsalas; i++) for (int k = 0; k < salas[i].n; k++)
                if (!compara_texto(salas[i].m[k].id, t.sala)) { a = salas[i].m[k]; a.texto = NULL; }
            mutex_largar(&trava);
            r = proto->descargar(&cta, t.texto, t.n & 1, t.extra, err, sizeof err);
            if (r < 0) nota(_("No se pudo descargar: %s"), err);
            else descarga_hecha(t.extra, t.n >> 2, &a);
            break;
        }
        case J_LOGIN: {
            /* texto = servidor, extra = "usuario\nclave" */
            char *nl = acha_char(t.extra, '\n');
            char usuario[AB_NOMBRE];
            if (!nl) { r = -1; break; }
            *nl = 0;
            copia_texto(usuario, t.extra, sizeof usuario);
            r = proto->iniciar_sesion(&cta, t.texto, usuario, nl + 1, err, sizeof err);
            cripto_apagar(nl + 1, tam_texto(nl + 1));
            if (r == 0 && cuenta_guardar(err, sizeof err) < 0) r = -1;
            if (r == 0) { registrar("abubilla: sesion iniciada\n"); hay_cuenta = true; thread_create(hilo_sync, NULL, 0); }
            else { registrar("abubilla: login fallido: %s\n", err); copia_texto(estado_txt, err, sizeof estado_txt); estado_red = AB_CADUCADA; }
            cambio();
            break;
        }
        }
        if (t.tipo == J_LOGIN && t.extra) cripto_apagar(t.extra, tam_texto(t.extra) + 1);
        libera(t.texto);
        libera(t.extra);
        if (r < 0) registrar("abubilla: accion %d fallo: %s\n", t.tipo, err);
    }
    return NULL;
}

/* ------------------------------------------------------------- órdenes (ventana y consola) */

static sala_t *sala_por_orden(int n)   /* 1.. en el orden de la lista */
{
    int k = 0;
    sala_t *v[SALAS_MAX];
    for (int i = 0; i < nsalas; i++) v[k++] = &salas[i];
    for (int i = 1; i < k; i++) { sala_t *x = v[i]; int j2 = i - 1; while (j2 >= 0 && v[j2]->orden < x->orden) { v[j2 + 1] = v[j2]; j2--; } v[j2 + 1] = x; }
    return n >= 1 && n <= k ? v[n - 1] : NULL;
}

static void sala_abrir(sala_t *s)
{
    mutex_tomar(&trava);
    copia_texto(actual, s->id, sizeof actual);
    s->no_leidos = 0;
    char ultimo[AB_ID] = "";
    for (int i = s->n - 1; i >= 0; i--) if (s->m[i].id[0] && !s->m[i].propio) { copia_texto(ultimo, s->m[i].id, sizeof ultimo); break; }
    char id[AB_ID];
    copia_texto(id, s->id, sizeof id);
    mutex_largar(&trava);
    if (ultimo[0]) trabajo_poner(J_LEIDO, id, ultimo, NULL, 0);
    cambio();
    bandeja_actualizar();
    registrar("abubilla: sala abierta %s\n", s->nombre);
}

static abmsg_t *msg_desde_el_final(sala_t *s, int n)   /* 1 = el último mensaje real */
{
    int c = 0;
    for (int i = s->n - 1; i >= 0; i--) {
        if (s->m[i].tipo == MT_SISTEMA) continue;
        if (++c == n) return &s->m[i];
    }
    return NULL;
}

static char respondiendo[AB_ID];
static char respondiendo_nombre[AB_NOMBRE];

static void ayuda_ordenes(void)
{
    nota(_("Órdenes: /salas, /sala N, /unirse #alias:servidor, /crear nombre, /salir, /subir ruta,"));
    nota(_("/ver N, /abrir N, /guardar N [ruta], /r N [texto] (responder), /yo texto, /cerrar-sesion."));
    nota(_("N cuenta los mensajes desde el final (1 = el último)."));
}

static bool ejecutar_orden(char *l);
static void ajustes_guardar(void);

static bool ejecutar_orden(char *l)
{
    while (*l == ' ') l++;
    size_t n = tam_texto(l);
    while (n && (l[n - 1] == ' ' || l[n - 1] == '\n' || l[n - 1] == '\r')) l[--n] = 0;
    if (!n) return true;
    if (l[0] != '/' || comeca_com(l, "/yo ")) {
        mutex_tomar(&trava);
        sala_t *s = sala_buscar(actual);
        bool ok = s != NULL, cif = s && s->cifrada, inv = s && s->invitacion;
        char id[AB_ID];
        if (s) copia_texto(id, s->id, sizeof id);
        mutex_largar(&trava);
        if (!ok) { nota(_("Abre una sala primero (/salas y /sala N).")); return true; }
        if (inv) { nota(_("Tienes una invitación a esta sala: únete con /unirse.")); return true; }
        if (cif) { nota(_("Esta sala está cifrada de extremo a extremo: el cifrado aún no está disponible en Abubilla, no puedo enviar mensajes aquí.")); return true; }
        if (!trabajo_poner(J_ENVIAR, id, l, respondiendo, 0)) nota(_("Demasiadas acciones pendientes: espera un momento."));
        respondiendo[0] = 0;
        trabajo_poner(J_ESCRIBIR, id, NULL, NULL, 0);
        return true;
    }
    char *arg = acha_char(l, ' ');
    if (arg) { *arg++ = 0; while (*arg == ' ') arg++; } else arg = l + n;
    if (!compara_texto(l, "/ayuda") || !compara_texto(l, "/?")) { ayuda_ordenes(); return true; }
    if (!compara_texto(l, "/fin")) return false;
    if (!compara_texto(l, "/estado")) {   /* /estado disponible|ausente|ocupado|invisible [mensaje personal] */
        char *msg = acha_char(arg, ' ');
        if (msg) { *msg++ = 0; while (*msg == ' ') msg++; }
        int e = !compara_texto(arg, "disponible") ? PR_DISPONIBLE : !compara_texto(arg, "ausente") ? PR_AUSENTE : !compara_texto(arg, "ocupado") ? PR_OCUPADO : !compara_texto(arg, "invisible") ? PR_DESCONECTADO : -1;
        if (e < 0) { nota("Uso: /estado disponible|ausente|ocupado|invisible [mensaje]"); return true; }
        mi_estado = e;
        if (msg) copia_texto(mi_msg, msg, sizeof mi_msg);
        trabajo_poner(J_PRESENCIA, "", mi_msg, NULL, e);
        ajustes_guardar();
        cambio();
        return true;
    }
    if (!compara_texto(l, "/zumbido")) {
        mutex_tomar(&trava);
        sala_t *s = sala_buscar(actual);
        char id[AB_ID] = "";
        if (s && !s->cifrada && !s->invitacion) copia_texto(id, s->id, sizeof id);
        mutex_largar(&trava);
        if (id[0]) trabajo_poner(J_ZUMBIDO, id, NULL, NULL, 0); else nota("Abre una sala (no cifrada) primero.");
        return true;
    }
    if (!compara_texto(l, "/favorita")) {
        mutex_tomar(&trava);
        sala_t *s = sala_buscar(actual);
        char id[AB_ID] = "";
        int nuevo = 0;
        if (s) { copia_texto(id, s->id, sizeof id); nuevo = !s->favorita; s->favorita = nuevo != 0; }
        mutex_largar(&trava);
        if (id[0]) { trabajo_poner(J_FAVORITA, id, NULL, NULL, nuevo); cambio(); } else nota("Abre una sala primero.");
        return true;
    }
    if (!compara_texto(l, "/salas")) {
        mutex_tomar(&trava);
        for (int k = 1; k <= nsalas; k++) {
            sala_t *s = sala_por_orden(k);
            char t[160];
            formatar_texto(t, sizeof t, "%d: %s%s%s%s (%d sin leer)", k, s->nombre, s->directa ? " [directa]" : "", s->cifrada ? " [CIFRADA]" : "", s->invitacion ? " [invitacion]" : "", s->no_leidos);
            if (modo_consola) imprimir("%s\n", t); else { char tt[170]; copia_texto(tt, t, sizeof tt); mutex_largar(&trava); nota(_("%s"), tt); mutex_tomar(&trava); }
        }
        mutex_largar(&trava);
        return true;
    }
    if (!compara_texto(l, "/sala")) {
        mutex_tomar(&trava);
        sala_t *s = sala_por_orden(texto_para_int(arg));
        if (!s) for (int i = 0; i < nsalas && !s; i++) if (arg[0] && texto_contiene(salas[i].nombre, arg)) s = &salas[i];
        mutex_largar(&trava);
        if (!s) { nota(_("No encuentro esa sala.")); return true; }
        sala_abrir(s);
        if (s->cifrada) nota(_("Sala cifrada: el cifrado aún no está disponible en Abubilla."));
        if (modo_consola) imprimir("sala: %s%s\n", s->nombre, s->cifrada ? " (cifrada: el cifrado aun no esta disponible en Abubilla)" : "");
        return true;
    }
    if (!compara_texto(l, "/unirse") || !compara_texto(l, "/unir")) {
        if (!arg[0]) {   /* sin argumento: acepta la invitación de la sala abierta */
            mutex_tomar(&trava);
            sala_t *s = sala_buscar(actual);
            char id[AB_ID] = "";
            if (s && s->invitacion) copia_texto(id, s->id, sizeof id);
            mutex_largar(&trava);
            if (id[0]) trabajo_poner(J_UNIR, id, id, NULL, 0); else nota(_("Uso: /unirse #alias:servidor (o un id de sala)"));
        } else trabajo_poner(J_UNIR, "", arg, NULL, 0);
        return true;
    }
    if (!compara_texto(l, "/crear")) { if (arg[0]) trabajo_poner(J_CREAR, "", arg, NULL, 0); else nota(_("Uso: /crear nombre")); return true; }
    if (!compara_texto(l, "/salir")) {
        mutex_tomar(&trava);
        sala_t *s = sala_buscar(actual);
        char id[AB_ID] = "";
        if (s) copia_texto(id, s->id, sizeof id);
        mutex_largar(&trava);
        if (id[0]) trabajo_poner(J_SALIR, id, NULL, NULL, 0); else nota(_("No hay sala abierta."));
        return true;
    }
    if (!compara_texto(l, "/subir")) {
        mutex_tomar(&trava);
        sala_t *s = sala_buscar(actual);
        bool cif = s && s->cifrada;
        char id[AB_ID] = "";
        if (s) copia_texto(id, s->id, sizeof id);
        mutex_largar(&trava);
        if (!id[0]) nota(_("Abre una sala primero."));
        else if (cif) nota(_("Sala cifrada: el cifrado aún no está disponible en Abubilla."));
        else if (!arg[0]) nota(_("Uso: /subir ruta"));
        else trabajo_poner(J_FICHERO, id, arg, NULL, 0);
        return true;
    }
    if (!compara_texto(l, "/ver") || !compara_texto(l, "/abrir") || !compara_texto(l, "/guardar")) {
        int accion = !compara_texto(l, "/ver") ? 0 : !compara_texto(l, "/abrir") ? 2 : 1;
        char *ruta = acha_char(arg, ' ');
        if (ruta) { *ruta++ = 0; while (*ruta == ' ') ruta++; }
        mutex_tomar(&trava);
        sala_t *s = sala_buscar(actual);
        abmsg_t *a = s ? msg_desde_el_final(s, arg[0] ? texto_para_int(arg) : 1) : NULL;
        char url[AB_URL] = "", evid[AB_ID] = "", fich[96] = "";
        bool med = a && (a->tipo == MT_IMAGEN || a->tipo == MT_FICHERO) && a->url[0];
        if (med) { copia_texto(url, a->url, sizeof url); copia_texto(evid, a->id, sizeof evid); copia_texto(fich, a->fichero, sizeof fich); }
        mutex_largar(&trava);
        if (!med) { nota(_("Ese mensaje no tiene imagen ni fichero que descargar.")); return true; }
        char seg[96], dest[160];
        nombre_seguro(fich, seg, sizeof seg);
        criar_pasta(DIR_TMP);
        if (accion == 1 && ruta && ruta[0]) copia_texto(dest, ruta, sizeof dest);
        else if (accion == 1) { criar_pasta("/home/Descargas"); formatar_texto(dest, sizeof dest, "/home/Descargas/%s", seg); }
        else formatar_texto(dest, sizeof dest, DIR_TMP "/%s%s", accion == 0 ? "mini-" : "", seg);
        bool mini = accion == 0;
        trabajo_poner(J_DESCARGAR, evid, url, dest, accion * 4 + (mini ? 1 : 0));
        return true;
    }
    if (!compara_texto(l, "/r")) {
        char *txt = acha_char(arg, ' ');
        if (txt) { *txt++ = 0; while (*txt == ' ') txt++; }
        mutex_tomar(&trava);
        sala_t *s = sala_buscar(actual);
        abmsg_t *a = s ? msg_desde_el_final(s, arg[0] ? texto_para_int(arg) : 1) : NULL;
        if (a && a->id[0]) { copia_texto(respondiendo, a->id, sizeof respondiendo); copia_texto(respondiendo_nombre, a->nombre, sizeof respondiendo_nombre); }
        else a = NULL;
        mutex_largar(&trava);
        if (!a) { nota(_("No encuentro ese mensaje.")); return true; }
        if (txt && txt[0]) { char *copia = txt; ejecutar_orden(copia); }
        else nota(_("Respondiendo a %s: escribe tu respuesta."), respondiendo_nombre);
        cambio();
        return true;
    }
    if (!compara_texto(l, "/cerrar-sesion")) {
        proto->cerrar_sesion(&cta);
        cuenta_borrar();
        bandeja_app(BANDEJA_APP_QUITAR);
        registrar("abubilla: sesion cerrada\n");
        if (modo_consola) imprimir("sesion cerrada\n");
        parar = true;
        sair(0);
    }
    nota(_("Orden desconocida: %s (/ayuda)"), l);
    return true;
}

/* ------------------------------------------------------------- consola */

static int consola(void)
{
    modo_consola = true;
    thread_create(hilo_acciones, NULL, 0);
    thread_create(hilo_sync, NULL, 0);
    for (int i = 0; i < 600 && !sincronizado && estado_red != AB_CADUCADA; i++) dormir(100);
    imprimir("abubilla: lista (%s). Escribe /ayuda\n", cta.user_id);
    char l[1200];
    for (;;) {
        int r = ler_linha(0, l, sizeof l);
        if (r < 0) break;
        if (!ejecutar_orden(l)) break;
    }
    bandeja_app(BANDEJA_APP_QUITAR);
    return 0;
}

/* ------------------------------------------------------------- ventana */

static jan_t *j;
static rico_t *visor;
static area_t entrada;
static botao_t bt_unir, bt_crear, bt_salir, bt_adjuntar, bt_enviar, bt_sesion, bt_login;
static botao_t bt_emo, bt_neg, bt_cur, bt_zum, bt_fav;
static caixa_t cx_srv, cx_usr, cx_clave, cx_busca, cx_msg;
static casilla_t cs_arrancar;
static int foco_login;
static bool modo_login;
static uint32_t ver_visto;
static unsigned t_escribiendo;
static bool ultimo_escribiendo;
static char sala_dibujada[AB_ID];
static int n_dibujados;
static int mapa_sec[MSGS_MAX + 4];
static int nsec;
static int menu_msg;
static bool emo_abierto;
static int foco_ui;                  /* 0 = la caja de escribir, 1 = el mensaje personal, 2 = el buscador */

/* La lista de contactos y salas: grupos (Favoritos, Conectados, Desconectados, Grupos) con cabeceras. */
typedef struct { int sala; char cab[40]; } fila_t;   /* sala < 0 = cabecera */
static fila_t filas[SALAS_MAX + 8];
static int nfilas;
static int lista_off;                /* desplazamiento en filas */
static int sel_fila = -1;
#define FILA_A   36
#define CAB_A    20
#define ZONA_CAB 100
#define LISTA_Y  (ZONA_CAB + 66)

static void dibujar(void);
static void dibujar_base(void);

static void texto_rec(int x, int y, const char *t, int ancho, uint32_t cor)
{
    int max = ancho / LETRA_L;
    int n = (int)tam_texto(t);
    if (n > max) n = max < 0 ? 0 : max;
    if (n > 0) g_texto_n(j, x, y, t, n, cor);
}

static uint32_t color_de(const char *id)
{
    static const uint32_t pal[8] = { 0x3B7DD8, 0x2E9E5B, 0xC0562B, 0x8E5BC4, 0xB8892A, 0x2A9DA6, 0xC2487A, 0x6C8E2E };
    unsigned h = 5381;
    for (const char *p = id; *p; p++) h = h * 33 + (unsigned char)*p;
    return pal[h % 8];
}

static void poner_botao(botao_t *b, int x, int y, int l, int a, const char *t) { b->x = x; b->y = y; b->l = l; b->a = a; b->texto = t; }

static void boton(botao_t *b, bool activo)
{
    g_relevo(j, b->x, b->y, b->l, b->a, b->apertado);
    int tw = g_largura_texto(b->texto);
    g_texto(j, b->x + (b->l - tw) / 2, b->y + (b->a - LETRA_A) / 2, b->texto, activo ? COR_TEXTO : COR_TEXTO_FRACO);
}

static void dibujar_login(void)
{
    int cx = cx_srv.x, cy = cx_srv.y - 30;
    const char *tit = _("Iniciar sesión en Matrix");
    g_texto(j, (j->larg - g_largura_texto(tit)) / 2, cy - 44, tit, COR_TEXTO);
    g_texto(j, cx, cy + 6, _("Servidor (matrix.org, https://... o @usuario:servidor)"), COR_TEXTO_FRACO);
    caixa_desenhar(j, &cx_srv);
    g_texto(j, cx, cy + 60, _("Usuario"), COR_TEXTO_FRACO);
    caixa_desenhar(j, &cx_usr);
    g_texto(j, cx, cy + 114, _("Contraseña"), COR_TEXTO_FRACO);
    caixa_desenhar(j, &cx_clave);
    boton(&bt_login, estado_red != AB_CONECTANDO || true);
    if (estado_txt[0] && estado_red == AB_CADUCADA) texto_rec(cx, cy + 220, estado_txt, j->larg - 2 * cx, 0xB3261E);
    else if (estado_red == AB_CONECTANDO && estado_txt[0]) texto_rec(cx, cy + 220, estado_txt, j->larg - 2 * cx, COR_TEXTO_FRACO);
    texto_rec(cx, cy + 250, _("La contraseña no se guarda: solo el token, cifrado en tu llavero."), j->larg - 2 * cx, COR_TEXTO_FRACO);
}

static void adjuntar(void)
{
    char ruta[160];
    if (!actual[0]) return;
    if (!dialogo_abrir(_("Adjuntar"), "*", "/home", ruta, sizeof ruta)) return;
    char cmd[200];
    formatar_texto(cmd, sizeof cmd, "/subir %s", ruta);
    ejecutar_orden(cmd);
}

static void iniciar_login(void)
{
    if (!cx_srv.texto[0] || !cx_usr.texto[0] || !cx_clave.texto[0]) { copia_texto(estado_txt, _("Rellena servidor, usuario y contraseña"), sizeof estado_txt); estado_red = AB_CADUCADA; dibujar(); return; }
    char ex[AB_NOMBRE + 140];
    formatar_texto(ex, sizeof ex, "%s\n%s", cx_usr.texto, cx_clave.texto);
    caixa_definir(&cx_clave, "");
    copia_texto(estado_txt, _("Conectando..."), sizeof estado_txt);
    estado_red = AB_CONECTANDO;
    trabajo_poner(J_LOGIN, "", cx_srv.texto, ex, 0);
    cripto_apagar(ex, sizeof ex);
}

static bool dentro(int x, int y, const botao_t *b) { return x >= b->x && x < b->x + b->l && y >= b->y && y < b->y + b->a; }

static bool dentro_area(int x, int y, const area_t *a) { return x >= a->x && x < a->x + a->l && y >= a->y && y < a->y + a->a; }

static void pedir_orden(const char *tit, const char *preg, const char *orden)
{
    char r[120];
    r[0] = 0;
    if (!pedir_texto(tit, preg, r, sizeof r) || !r[0]) return;
    char cmd[200];
    formatar_texto(cmd, sizeof cmd, "%s %s", orden, r);
    ejecutar_orden(cmd);
}


static const uint32_t temas[5] = { 0, 0x2D6FB7, 0x2E8B57, 0xC2487A, 0xD9822B };
static uint32_t color_tema(void) { return tema_color ? temas[tema_color] : COR_DESTAQUE; }
static uint32_t color_estado(int e) { return e == PR_DISPONIBLE ? 0x2E9E5B : e == PR_AUSENTE ? 0xE0A020 : e == PR_OCUPADO ? 0xC0392B : 0x9A9A9A; }
static const char *texto_estado(int e) { return e == PR_DISPONIBLE ? _("Disponible") : e == PR_AUSENTE ? _("Ausente") : e == PR_OCUPADO ? _("Ocupado") : _("Invisible"); }

/* El «avatar»: un cuadrado redondeado con la inicial y el punto del estado (las imágenes de perfil llegan en otra fase). */
static void avatar(int x, int y, int l, const char *nombre, const char *id, int estado, bool con_estado)
{
    g_retangulo_red(j, x, y, l, l, l / 6, color_de(id));
    char c[2] = { nombre[0] >= 'a' && nombre[0] <= 'z' ? (char)(nombre[0] - 32) : (nombre[0] ? nombre[0] : '?'), 0 };
    g_texto(j, x + (l - LETRA_L) / 2, y + (l - LETRA_A) / 2, c, 0xFFFFFF);
    if (con_estado) {
        int d = l >= 48 ? 14 : 10;
        g_retangulo_red(j, x + l - d + 2, y + l - d + 2, d, d, d / 2, COR_FUNDO);
        g_retangulo_red(j, x + l - d + 4, y + l - d + 4, d - 4, d - 4, (d - 4) / 2, color_estado(estado));
    }
}

/* Una carita de emoticono (propia, dibujada con primitivas): kind 0 :) 1 :( 2 :D 3 ;) 4 :P 5 :O 6 B) 7 :| */
static void carita(int x, int y, int l, int kind)
{
    g_retangulo_red(j, x, y, l, l, l / 2, 0xF5C518);
    g_aro_red(j, x, y, l, l, l / 2, 1, 0x9A7B00);
    int ey = y + l / 3, e1 = x + l / 3 - 1, e2 = x + l * 2 / 3 - 2, ex = l / 8 + 1;
    uint32_t n = 0x3A2A00;
    if (kind == 3) { g_retangulo(j, e1, ey + 1, ex + 1, 1, n); } else if (kind == 6) { g_retangulo(j, e1 - 1, ey, ex + 3, ex + 1, n); g_retangulo(j, e2 - 1, ey, ex + 3, ex + 1, n); g_retangulo(j, e1 + ex + 2, ey, 3, 1, n); }
    else g_retangulo(j, e1, ey, ex, ex + 1, n);
    if (kind != 6) g_retangulo(j, e2, ey, ex, ex + 1, n);
    int my = y + l * 2 / 3, mx = x + l / 4, mw = l / 2;
    switch (kind) {
    case 1: g_retangulo(j, mx + 2, my, mw - 4, 2, n); g_retangulo(j, mx, my + 2, 2, 2, n); g_retangulo(j, mx + mw - 2, my + 2, 2, 2, n); break;
    case 2: g_retangulo(j, mx, my, mw, l / 4, n); g_retangulo(j, mx + 2, my + 2, mw - 4, 2, 0xFFFFFF); break;
    case 4: g_retangulo(j, mx, my, mw, 1, n); g_retangulo(j, mx + mw - 4, my + 1, 4, 3, 0xE0505A); break;
    case 5: g_retangulo_red(j, x + l / 2 - 2, my - 1, 5, 6, 2, n); break;
    case 7: g_retangulo(j, mx, my + 1, mw, 1, n); break;
    default: g_retangulo(j, mx, my, 2, 2, n); g_retangulo(j, mx + 2, my + 2, mw - 4, 2, n); g_retangulo(j, mx + mw - 2, my, 2, 2, n); break;
    }
}
static const char *const emo_codigo[8] = { ":)", ":(", ":D", ";)", ":P", ":O", "B)", ":|" };

static const char *estado_corto(void)
{
    return estado_red == AB_EN_LINEA ? _("en línea") : estado_red == AB_SIN_RED ? _("sin conexión (reintentando)") : estado_red == AB_CADUCADA ? _("sesión caducada") : _("conectando...");
}

static void titulo_actualizar(void)
{
    static int visto = -2;
    int t = bandeja_ultima;
    if (t == visto) return;
    visto = t;
    char ti[64];
    if (t > 0) formatar_texto(ti, sizeof ti, "Abubilla (%d)", t); else copia_texto(ti, "Abubilla", sizeof ti);
    titulo_janela(j->id, ti);
}

static int x0(void) { return LATERAL + MARGEM; }
static int ancho_p(void) { return j->larg - x0() - MARGEM; }
static int alto_visor(void) { return j->alt - TOPO - BASE - 4; }

static void maquetar(void)
{
    int larg = j->larg, alt = j->alt, yb = alt - BASE;
    poner_botao(&bt_unir, 8, alt - 76, 104, 26, _("Unirse..."));
    poner_botao(&bt_crear, 118, alt - 76, LATERAL - 126, 26, _("Crear sala"));
    poner_botao(&bt_salir, 8, alt - 40, 104, 28, _("Salir sala"));
    poner_botao(&bt_sesion, 118, alt - 40, LATERAL - 126, 28, _("Cerrar sesión"));
    cx_msg.x = 82; cx_msg.y = 62; cx_msg.l = LATERAL - 92;
    cx_busca.x = 8; cx_busca.y = ZONA_CAB + 8; cx_busca.l = LATERAL - 16;
    rico_mover(visor, x0(), TOPO, ancho_p(), alto_visor());
    poner_botao(&bt_emo, x0(), yb + 2, 118, 26, _("Emoticonos"));
    poner_botao(&bt_neg, x0() + 124, yb + 2, 28, 26, "N");
    poner_botao(&bt_cur, x0() + 156, yb + 2, 28, 26, "C");
    poner_botao(&bt_zum, x0() + 190, yb + 2, 96, 26, _("Zumbido"));
    poner_botao(&bt_fav, x0() + 292, yb + 2, 100, 26, _("Favorita"));
    entrada.x = x0();
    entrada.y = yb + 50;
    area_mudar_tamanho(&entrada, ancho_p() - 120, BASE - 58);
    poner_botao(&bt_adjuntar, larg - MARGEM - 110, yb + 50, 110, 28, _("Adjuntar"));
    poner_botao(&bt_enviar, larg - MARGEM - 110, yb + 84, 110, 28, _("Enviar"));
    cs_arrancar.x = larg - MARGEM - 250;
    cs_arrancar.y = yb + 8;
    int cw = larg > 520 ? 340 : larg - 100, cx = (larg - cw) / 2, cy = alt / 2 - 80;
    cx_srv.x = cx; cx_srv.y = cy + 30; cx_srv.l = cw;
    cx_usr.x = cx; cx_usr.y = cy + 84; cx_usr.l = cw;
    cx_clave.x = cx; cx_clave.y = cy + 138; cx_clave.l = cw;
    poner_botao(&bt_login, cx, cy + 180, 150, 30, _("Iniciar sesión"));
}


static bool contiene_sin_caja(const char *h, const char *a)
{
    if (!a[0]) return true;
    for (; *h; h++) {
        const char *x = h, *y = a;
        while (*x && *y && (*x | 32) == (*y | 32)) { x++; y++; }
        if (!*y) return true;
    }
    return false;
}

static int estado_de_sala(const sala_t *s)
{
    pres_t *p = s->contacto[0] ? pres_de(s->contacto, false) : NULL;
    return p ? p->estado : PR_DESCONECTADO;
}

/* Rehace las filas (con el modelo bloqueado): Invitaciones, Favoritos, Conectados, Desconectados y Grupos, cada uno por actividad. */
static void rehacer_lista(void)
{
    sala_t *v[SALAS_MAX];
    int k = 0;
    for (int i = 0; i < nsalas; i++) v[k++] = &salas[i];
    for (int i = 1; i < k; i++) { sala_t *x = v[i]; int j2 = i - 1; while (j2 >= 0 && v[j2]->orden < x->orden) { v[j2 + 1] = v[j2]; j2--; } v[j2 + 1] = x; }
    nfilas = 0;
    for (int g = 0; g < 5; g++) {
        int primero = nfilas, n = 0;
        nfilas++;   /* sitio de la cabecera */
        for (int i = 0; i < k; i++) {
            sala_t *s = v[i];
            int grupo = s->invitacion ? 0 : s->favorita ? 1 : s->directa ? (estado_de_sala(s) != PR_DESCONECTADO ? 2 : 3) : 4;
            if (grupo != g || !contiene_sin_caja(s->nombre, cx_busca.texto) || nfilas >= (int)(sizeof filas / sizeof filas[0])) continue;
            filas[nfilas].sala = (int)(s - salas);
            filas[nfilas++].cab[0] = 0;
            n++;
        }
        if (!n) { nfilas = primero; continue; }
        static const char *const nombres[5] = { N_("Invitaciones"), N_("Favoritos"), N_("Conectados"), N_("Desconectados"), N_("Grupos") };
        filas[primero].sala = -1;
        formatar_texto(filas[primero].cab, sizeof filas[primero].cab, "%s (%d)", _(nombres[g]), n);
    }
}

static int fila_y(int i)
{
    int y = LISTA_Y;
    for (int k = lista_off; k < i && k < nfilas; k++) y += filas[k].sala < 0 ? CAB_A : FILA_A;
    return y;
}

static int fila_en(int y)
{
    int yy = LISTA_Y;
    for (int k = lista_off; k < nfilas; k++) {
        int h = filas[k].sala < 0 ? CAB_A : FILA_A;
        if (y >= yy && y < yy + h) return k;
        yy += h;
    }
    return -1;
}

/* Rehace la conversación en el visor (con el modelo bloqueado): al estilo clásico, «X dice:». */
static void rehacer_visor(void)
{
    bool seguia = rico_no_fim(visor) || compara_texto(sala_dibujada, actual);
    rico_limpar(visor);
    nsec = 0;
    sala_t *s = sala_buscar(actual);
    if (!s) { copia_texto(sala_dibujada, actual, sizeof sala_dibujada); n_dibujados = 0; return; }
    if (s->cifrada) {
        rico_secao(visor, _("Sala cifrada"), 0xC0562B, false);
        const char *a = _("El cifrado de extremo a extremo aún no está disponible en Abubilla: no puedo leer ni enviar mensajes aquí.");
        rico_juntar(visor, a, (int)tam_texto(a));
    }
    if (s->invitacion) {
        rico_secao(visor, _("Invitación"), 0x3B7DD8, false);
        const char *a = _("Te han invitado a esta sala. Escribe /unirse para entrar.");
        rico_juntar(visor, a, (int)tam_texto(a));
    }
    int leido_idx = -1;
    for (int i = 0; i < s->n && s->leido_ev[0]; i++) if (!compara_texto(s->m[i].id, s->leido_ev)) leido_idx = i;
    for (int i = 0; i < s->n; i++) {
        abmsg_t *a = &s->m[i];
        char rot[AB_NOMBRE + 40], cuerpo[2200];
        uint32_t cor = a->tipo == MT_SISTEMA ? COR_TEXTO_FRACO : a->propio ? COR_SELECAO : color_de(a->rem);
        if (a->tipo == MT_SISTEMA) copia_texto(rot, "Abubilla", sizeof rot);
        else formatar_texto(rot, sizeof rot, a->propio ? _("Tú dices%s:") : "%s", a->propio ? (a->editado ? _(" (editado)") : "") : "");
        if (a->tipo != MT_SISTEMA && !a->propio) formatar_texto(rot, sizeof rot, _("%s dice%s:%s"), a->nombre, a->editado ? _(" (editado)") : "", "");
        if (a->propio && i <= leido_idx) junta_texto(rot, _(" [leído]"), sizeof rot);
        cuerpo[0] = 0;
        if (a->resp[0]) {
            for (int k = 0; k < s->n; k++) if (!compara_texto(s->m[k].id, a->resp)) {
                char c[70];
                copia_texto(c, s->m[k].texto ? s->m[k].texto : "", sizeof c);
                for (char *p = c; *p; p++) if (*p == '\n') *p = ' ';
                formatar_texto(cuerpo, sizeof cuerpo, "> %s: %s\n\n", s->m[k].nombre, c);
            }
        }
        if (a->tipo == MT_CIFRADO) junta_texto(cuerpo, _("(mensaje cifrado: Abubilla aún no puede leerlo)"), sizeof cuerpo);
        else if (a->tipo == MT_ZUMBIDO) junta_texto(cuerpo, a->propio ? _("Has enviado un zumbido.") : _("¡Zumbido!"), sizeof cuerpo);
        else if (a->tipo == MT_IMAGEN || a->tipo == MT_FICHERO) {
            char t[200];
            formatar_texto(t, sizeof t, "%s **%s** (%u KB) - %s", a->tipo == MT_IMAGEN ? "[Imagen]" : "[Fichero]", a->fichero, (a->tam + 1023) / 1024, a->tipo == MT_IMAGEN ? _("pulsa para verla") : _("pulsa para abrirlo"));
            junta_texto(cuerpo, t, sizeof cuerpo);
        } else if (a->texto) junta_texto(cuerpo, a->texto, sizeof cuerpo);
        mapa_sec[nsec++] = i;
        rico_secao(visor, rot, cor, a->tipo == MT_TEXTO || a->tipo == MT_IMAGEN || a->tipo == MT_FICHERO);
        rico_juntar(visor, cuerpo, (int)tam_texto(cuerpo));
    }
    n_dibujados = s->n;
    copia_texto(sala_dibujada, actual, sizeof sala_dibujada);
    if (seguia) rico_ir_fim(visor);
}

static void dibujar_contactos(void)
{
    int alt = j->alt;
    uint32_t tc = color_tema();
    /* La cabecera: tu imagen, tu nombre, tu estado (menú) y tu mensaje personal. */
    g_retangulo(j, 0, 0, LATERAL, ZONA_CAB, tc);
    char yo[AB_NOMBRE];
    mx_corto(cta.user_id, yo, sizeof yo);
    avatar(10, 12, 60, yo, cta.user_id, mi_estado, true);
    texto_rec(82, 12, yo, LATERAL - 92, 0xFFFFFF);
    g_retangulo_red(j, 82, 32, LATERAL - 92, 22, 4, mod_mezclar(tc, 0xFFFFFF, 70));
    g_retangulo_red(j, 88, 38, 10, 10, 5, color_estado(mi_estado));
    texto_rec(104, 34, texto_estado(mi_estado), LATERAL - 130, 0xFFFFFF);
    g_flecha(j, LATERAL - 24, 41, 1, 0xFFFFFF);
    cx_msg.foco = foco_ui == 1;
    caixa_desenhar(j, &cx_msg);
    if (!cx_msg.texto[0] && foco_ui != 1) texto_rec(cx_msg.x + 6, cx_msg.y + 4, _("¿En qué piensas?"), cx_msg.l - 8, COR_TEXTO_FRACO);
    cx_busca.foco = foco_ui == 2;
    caixa_desenhar(j, &cx_busca);
    if (!cx_busca.texto[0] && foco_ui != 2) texto_rec(cx_busca.x + 6, cx_busca.y + 4, _("Buscar contactos y salas..."), cx_busca.l - 8, COR_TEXTO_FRACO);
    /* Un hueco entre el buscador y la lista. */
    rehacer_lista();
    int ymax = alt - 82;
    int y = LISTA_Y;
    if (lista_off >= nfilas) lista_off = nfilas ? nfilas - 1 : 0;
    for (int i = lista_off; i < nfilas && y < ymax; i++) {
        if (filas[i].sala < 0) {
            g_texto(j, 10, y + 2, filas[i].cab, tc);
            g_retangulo(j, 8, y + CAB_A - 3, LATERAL - 16, 1, COR_BORDA);
            y += CAB_A;
            continue;
        }
        sala_t *s = &salas[filas[i].sala];
        bool actual_ = !compara_texto(s->id, actual);
        if (actual_) g_retangulo_red(j, 4, y, LATERAL - 8, FILA_A - 2, 4, mod_mezclar(COR_FUNDO, tc, 70));
        else if (i == sel_fila) g_retangulo_red(j, 4, y, LATERAL - 8, FILA_A - 2, 4, mod_mezclar(COR_FUNDO, tc, 30));
        const char *idav = s->contacto[0] ? s->contacto : s->id;
        avatar(10, y + 3, 28, s->nombre, idav, s->directa ? estado_de_sala(s) : 0, s->directa);
        char t[90];
        formatar_texto(t, sizeof t, "%s%s%s", s->cifrada ? "# " : "", s->nombre, s->no_leidos > 0 ? "" : "");
        texto_rec(44, y + 3, t, LATERAL - 44 - (s->no_leidos > 0 ? 40 : 8), COR_TEXTO);
        pres_t *p = s->contacto[0] ? pres_de(s->contacto, false) : NULL;
        const char *sub = p && p->msg[0] ? p->msg : s->escribe[0] ? _("escribiendo...") : s->directa ? "" : (s->cifrada ? _("cifrada") : "");
        if (sub[0]) texto_rec(44, y + 19, sub, LATERAL - 52, COR_TEXTO_FRACO);
        if (s->no_leidos > 0) {
            char n[12];
            formatar_texto(n, sizeof n, "%d", s->no_leidos);
            int w = g_largura_texto(n) + 10;
            g_retangulo_red(j, LATERAL - w - 10, y + 8, w, 18, 9, 0xC0392B);
            g_texto(j, LATERAL - w - 5, y + 9, n, 0xFFFFFF);
        }
        y += FILA_A;
    }
    if (!nsalas) texto_rec(10, LISTA_Y + 6, sincronizado ? _("(sin salas)") : _("(cargando...)"), LATERAL - 20, COR_TEXTO_FRACO);
    g_retangulo(j, 0, alt - 82, LATERAL, 82, COR_FUNDO);
    boton(&bt_unir, true);
    boton(&bt_crear, true);
    boton(&bt_salir, nsalas > 0);
    boton(&bt_sesion, true);
    g_retangulo(j, LATERAL, 0, 1, alt, COR_BORDA);
}

static void dibujar_base(void)
{
    int larg = j->larg, alt = j->alt;
    g_retangulo(j, 0, 0, larg, alt, COR_FUNDO);
    if (modo_login) { dibujar_login(); return; }
    mutex_tomar(&trava);
    dibujar_contactos();
    sala_t *s = sala_buscar(actual);
    /* Cabecera de la conversación: la imagen del otro, su nombre y su mensaje personal. */
    g_retangulo(j, LATERAL + 1, 0, larg - LATERAL - 1, TOPO, mod_mezclar(COR_FUNDO, color_tema(), 25));
    if (s) {
        pres_t *p = s->contacto[0] ? pres_de(s->contacto, false) : NULL;
        avatar(x0(), 6, 32, s->nombre, s->contacto[0] ? s->contacto : s->id, s->directa ? (p ? p->estado : PR_DESCONECTADO) : 0, s->directa);
        char cab[120];
        formatar_texto(cab, sizeof cab, "%s%s%s", s->nombre, s->cifrada ? "  [cifrada]" : "", s->favorita ? "  *" : "");
        texto_rec(x0() + 40, 5, cab, ancho_p() - 200, COR_TEXTO);
        if (p && p->msg[0]) texto_rec(x0() + 40, 22, p->msg, ancho_p() - 200, COR_TEXTO_FRACO);
        else if (s->directa) texto_rec(x0() + 40, 22, texto_estado(p ? p->estado : PR_DESCONECTADO), ancho_p() - 200, COR_TEXTO_FRACO);
    } else texto_rec(x0(), 14, _("Elige una sala o un contacto (doble clic)"), ancho_p() - 200, COR_TEXTO_FRACO);
    uint32_t ce = estado_red == AB_EN_LINEA ? COR_DESTAQUE : estado_red == AB_CONECTANDO ? COR_SELECAO : 0xB3261E;
    g_retangulo(j, larg - MARGEM - 8 - g_largura_texto(estado_corto()) - 6, 18, 8, 8, ce);
    g_texto(j, larg - MARGEM - g_largura_texto(estado_corto()), 14, estado_corto(), ce);
    if (compara_texto(sala_dibujada, actual) || (s && n_dibujados != s->n) || ver_visto != version) rehacer_visor();
    rico_desenhar(j, visor);
    if (vista_ok) {   /* la imagen (miniatura) encima de la conversación */
        int px = x0() + 20, py = TOPO + 16, pl = ancho_p() - 40, pa = alto_visor() - 32;
        g_retangulo(j, px - 6, py - 6, pl + 12, pa + 12, COR_FUNDO);
        g_moldura(j, px - 6, py - 6, pl + 12, pa + 12, COR_BORDA);
        int iw = vista_img.larg, ih = vista_img.alt;
        int dw = iw, dh = ih, maxw = pl, maxh = pa - 22;
        if (dw < maxw && dh < maxh) {   /* las miniaturas pequeñas se amplían (hasta 4x) para verlas */
            int f = maxw / dw < maxh / dh ? maxw / dw : maxh / dh;
            if (f > 4) f = 4;
            if (f > 1) { dw *= f; dh *= f; }
        }
        if (dw > maxw) { dh = dh * maxw / dw; dw = maxw; }
        if (dh > maxh) { dw = dw * maxh / dh; dh = maxh; }
        imagem_desenhar(j->px, j->larg, px, py + 22, pl, pa - 22, &vista_img, px + (pl - dw) / 2, py + 22, dw, dh, true);
        texto_rec(px, py, vista_pie, pl, COR_TEXTO);
    }
    int yb = alt - BASE;
    /* La barra de formato y de acciones: emoticonos, negrita, cursiva, zumbido y favorita. */
    boton(&bt_emo, s != NULL);
    boton(&bt_neg, s != NULL);
    boton(&bt_cur, s != NULL);
    boton(&bt_zum, s && s->directa);
    bt_fav.texto = s && s->favorita ? _("Quitar fav.") : _("Favorita");
    boton(&bt_fav, s != NULL);
    casilla_desenhar(j, &cs_arrancar);
    texto_rec(cs_arrancar.x + 22, cs_arrancar.y, _("Abrir al iniciar la sesión"), larg - cs_arrancar.x - 22 - 2, COR_TEXTO_FRACO);
    char linea[260] = "";
    if (s && s->escribe[0]) formatar_texto(linea, sizeof linea, _("%s está escribiendo..."), s->escribe);
    else if (respondiendo[0]) formatar_texto(linea, sizeof linea, _("Respondiendo a %s (Esc cancela)"), respondiendo_nombre);
    else if (s && s->cifrada) copia_texto(linea, _("Sala cifrada: el cifrado aún no está disponible en Abubilla"), sizeof linea);
    texto_rec(x0(), yb + 32, linea, ancho_p(), COR_TEXTO_FRACO);
    if (ab_subida_pct >= 0) {   /* la barra de progreso de una subida */
        g_retangulo(j, x0() + 300, yb + 34, 140, 8, COR_BORDA);
        g_retangulo(j, x0() + 300, yb + 34, 140 * ab_subida_pct / 100, 8, color_tema());
    }
    entrada.foco = !vista_ok && foco_ui == 0;
    area_desenhar(j, &entrada);
    boton(&bt_adjuntar, s != NULL);
    boton(&bt_enviar, s != NULL);
    if (emo_abierto) {   /* el selector de emoticonos */
        int ex = x0(), ey = yb - 84;
        g_retangulo_red(j, ex, ey, 4 * 40 + 8, 84, 6, COR_FUNDO);
        g_aro_red(j, ex, ey, 4 * 40 + 8, 84, 6, 1, COR_BORDA);
        for (int k = 0; k < 8; k++) carita(ex + 8 + (k % 4) * 40, ey + 8 + (k / 4) * 36, 28, k);
    }
    mutex_largar(&trava);
    ver_visto = version;
}

static void dibujar(void)
{
    dibujar_base();
    jan_mostrar(j);
}

/* El zumbido: la ventana se sacude (el contenido se desplaza a un lado y a otro). */
static void sacudir(void)
{
    for (int k = 0; k < 12; k++) {
        int dx = (k & 1) ? 9 : -9;
        dibujar_base();
        g_copiar_area(j, dx < 0 ? -dx : 0, 0, j->larg - 9, j->alt, dx > 0 ? dx : 0, 0);
        jan_mostrar(j);
        dormir(35);
    }
    dibujar();
}

static void enviar_caja(void)
{
    char *t = entrada.buf;
    if (!t || !t[0]) return;
    char copia[1200];
    copia_texto(copia, t, sizeof copia);
    area_definir(&entrada, "", 0);
    t_escribiendo = 0;
    if (ultimo_escribiendo) { ultimo_escribiendo = false; trabajo_poner(J_ESCRIBIR, actual, NULL, NULL, 0); }
    ejecutar_orden(copia);
    cambio();
}

/* Inserta texto en la caja de escribir (en el cursor); con «envolver», rodea la selección con las marcas. */
static void insertar_en_caja(const char *pre, const char *post)
{
    const char *b = entrada.buf ? entrada.buf : "";
    int n = (int)tam_texto(b), c = entrada.cursor < 0 || entrada.cursor > n ? n : entrada.cursor;
    int a0 = c, a1 = c;
    if (entrada.ancora >= 0 && entrada.ancora != c) { a0 = entrada.ancora < c ? entrada.ancora : c; a1 = entrada.ancora < c ? c : entrada.ancora; }
    char nuevo[1300];
    int k = 0;
    for (int i = 0; i < a0 && k < 1200; i++) nuevo[k++] = b[i];
    for (const char *p = pre; *p && k < 1280; p++) nuevo[k++] = *p;
    for (int i = a0; i < a1 && k < 1280; i++) nuevo[k++] = b[i];
    int cur = k;
    for (const char *p = post; *p && k < 1290; p++) nuevo[k++] = *p;
    for (int i = a1; i < n && k < 1290; i++) nuevo[k++] = b[i];
    nuevo[k] = 0;
    area_definir(&entrada, nuevo, k);
    entrada.cursor = cur;
    entrada.ancora = -1;
}

static void abrir_fila(int fila)
{
    if (fila < 0 || fila >= nfilas || filas[fila].sala < 0) return;
    mutex_tomar(&trava);
    sala_t *s = &salas[filas[fila].sala];
    mutex_largar(&trava);
    sala_abrir(s);
    foco_ui = 0;
}

static void tecla(const evento_t *e)
{
    if (modo_login) {
        if (e->tecla == '\t') { foco_login = (foco_login + 1) % 3; cx_srv.foco = foco_login == 0; cx_usr.foco = foco_login == 1; cx_clave.foco = foco_login == 2; dibujar(); return; }
        caixa_t *c = foco_login == 0 ? &cx_srv : foco_login == 1 ? &cx_usr : &cx_clave;
        if (caixa_tratar(j, c, e)) {
            if (foco_login < 2) { foco_login++; cx_srv.foco = foco_login == 0; cx_usr.foco = foco_login == 1; cx_clave.foco = foco_login == 2; }
            else iniciar_login();
        }
        dibujar();
        return;
    }
    if (e->tecla == TECLA_ESC) {
        if (emo_abierto) emo_abierto = false;
        else if (vista_ok) { mutex_tomar(&trava); imagem_liberar(&vista_img); vista_ok = false; mutex_largar(&trava); }
        else if (respondiendo[0]) respondiendo[0] = 0;
        dibujar();
        return;
    }
    if (foco_ui == 1) {   /* el mensaje personal: Intro lo publica (en Matrix, el status_msg de la presencia) */
        if (caixa_tratar(j, &cx_msg, e)) {
            copia_texto(mi_msg, cx_msg.texto, sizeof mi_msg);
            trabajo_poner(J_PRESENCIA, "", mi_msg, NULL, mi_estado);
            ajustes_guardar();
            foco_ui = 0;
        }
        dibujar();
        return;
    }
    if (foco_ui == 2) { caixa_tratar(j, &cx_busca, e); lista_off = 0; dibujar(); return; }
    if (e->tecla == TECLA_PGUP || e->tecla == TECLA_PGDN) { rico_tratar(j, visor, e); return; }
    if ((e->modificadores & 2) && (e->tecla == TECLA_BAIXO || e->tecla == TECLA_CIMA)) {   /* Ctrl+abajo/arriba: la sala siguiente o la anterior (de las filas) */
        mutex_tomar(&trava);
        rehacer_lista();
        int i = -1, nuevo = -1;
        for (int k = 0; k < nfilas; k++) if (filas[k].sala >= 0 && !compara_texto(salas[filas[k].sala].id, actual)) continue; else if (filas[k].sala >= 0) { i = k; break; }
        int paso = e->tecla == TECLA_BAIXO ? 1 : -1;
        for (int k = i + paso; k >= 0 && k < nfilas; k += paso) if (filas[k].sala >= 0) { nuevo = k; break; }
        if (i < 0) for (int k = 0; k < nfilas; k++) if (filas[k].sala >= 0) { nuevo = k; break; }
        mutex_largar(&trava);
        abrir_fila(nuevo);
        dibujar();
        return;
    }
    if (e->tecla == '\n' && !(e->modificadores & 1)) { enviar_caja(); dibujar(); return; }
    bool cambio_txt = area_tratar(j, &entrada, e);
    if (cambio_txt && entrada.buf[0] && actual[0] && entrada.buf[0] != '/' && tempo_ms() - t_escribiendo > 4000) {
        t_escribiendo = tempo_ms();
        ultimo_escribiendo = true;
        trabajo_poner(J_ESCRIBIR, actual, NULL, NULL, 1);
    }
    dibujar();
}

static void clique(const evento_t *e)
{
    if (modo_login) {
        if (dentro(e->x, e->y, &bt_login)) { iniciar_login(); return; }
        caixa_t *cs[3] = { &cx_srv, &cx_usr, &cx_clave };
        for (int i = 0; i < 3; i++)
            if (e->x >= cs[i]->x && e->x < cs[i]->x + cs[i]->l && e->y >= cs[i]->y && e->y < cs[i]->y + 24) { foco_login = i; cx_srv.foco = i == 0; cx_usr.foco = i == 1; cx_clave.foco = i == 2; caixa_tratar(j, cs[i], e); }
        dibujar();
        return;
    }
    if (vista_ok) { mutex_tomar(&trava); imagem_liberar(&vista_img); vista_ok = false; mutex_largar(&trava); dibujar(); return; }
    if (emo_abierto) {   /* el selector de emoticonos: elige uno o se cierra */
        int ex = x0(), ey = j->alt - BASE - 84;
        emo_abierto = false;
        if (e->x >= ex + 8 && e->x < ex + 8 + 160 && e->y >= ey + 8 && e->y < ey + 8 + 72) {
            int k = (e->x - ex - 8) / 40 + 4 * ((e->y - ey - 8) / 36);
            if (k >= 0 && k < 8) { char t[8]; formatar_texto(t, sizeof t, " %s ", emo_codigo[k]); insertar_en_caja(t, ""); registrar("abubilla: emoticono %s\n", emo_codigo[k]); }
        }
        dibujar();
        return;
    }
    /* La cabecera: el menú de estado (clic en el estado), el del tema (botón derecho) y el foco de las cajas. */
    if (e->y < ZONA_CAB && e->x < LATERAL) {
        if ((e->botoes & 2)) { menu_contextual(j->id, e->x, e->y, _("Tema del sistema\nAzul\nVerde\nRosa\nNaranja"), 4); return; }
        if (e->x >= 82 && e->y >= 32 && e->y < 54) { menu_contextual(j->id, 82, 54, _("Disponible\nAusente\nOcupado\nInvisible"), 3); return; }
        if (e->x >= cx_msg.x && e->y >= cx_msg.y && e->y < cx_msg.y + 24) { foco_ui = 1; caixa_tratar(j, &cx_msg, e); dibujar(); return; }
        return;
    }
    if (e->x < LATERAL && e->y >= cx_busca.y && e->y < cx_busca.y + 24) { foco_ui = 2; caixa_tratar(j, &cx_busca, e); dibujar(); return; }
    if (e->x < LATERAL && e->y >= LISTA_Y && e->y < j->alt - 82) {   /* la lista: clic marca, doble clic abre, derecho = menú de la fila */
        mutex_tomar(&trava);
        rehacer_lista();
        mutex_largar(&trava);
        int f = fila_en(e->y);
        if (f >= 0 && filas[f].sala >= 0) {
            sel_fila = f;
            if (e->botoes & 2) { menu_msg = f; menu_contextual(j->id, e->x, e->y, _("Abrir\nFavorita (alternar)\nSalir de la sala"), 5); }
            else if (e->cliques >= 2) abrir_fila(f);
        }
        dibujar();
        return;
    }
    if (e->botoes & 2) {
        int sec = rico_secao_em(visor, e->x, e->y);
        if (sec >= 0 && sec < nsec) { menu_msg = mapa_sec[sec]; menu_contextual(j->id, e->x, e->y, _("Responder\nCopiar\nVer o abrir\nGuardar"), 1); }
        return;
    }
    if (dentro(e->x, e->y, &bt_unir)) { pedir_orden(_("Unirse a una sala"), _("Alias, id o enlace de la sala (#sala:servidor):"), "/unirse"); return; }
    if (dentro(e->x, e->y, &bt_crear)) { pedir_orden(_("Crear sala"), _("Nombre de la sala:"), "/crear"); return; }
    if (dentro(e->x, e->y, &bt_salir)) { if (actual[0] && confirmar(_("Salir de la sala"), _("¿Salir de esta sala?"))) ejecutar_orden((char[]){ "/salir" }); return; }
    if (dentro(e->x, e->y, &bt_sesion)) { if (confirmar(_("Cerrar sesión"), _("¿Cerrar la sesión de Matrix? Se borra el token del llavero."))) ejecutar_orden((char[]){ "/cerrar-sesion" }); return; }
    if (dentro(e->x, e->y, &bt_adjuntar)) { adjuntar(); return; }
    if (dentro(e->x, e->y, &bt_enviar)) { enviar_caja(); dibujar(); return; }
    if (dentro(e->x, e->y, &bt_emo) && actual[0]) { emo_abierto = true; dibujar(); return; }
    if (dentro(e->x, e->y, &bt_neg) && actual[0]) { insertar_en_caja("**", "**"); foco_ui = 0; dibujar(); return; }
    if (dentro(e->x, e->y, &bt_cur) && actual[0]) { insertar_en_caja("*", "*"); foco_ui = 0; dibujar(); return; }
    if (dentro(e->x, e->y, &bt_zum) && actual[0]) { ejecutar_orden((char[]){ "/zumbido" }); return; }
    if (dentro(e->x, e->y, &bt_fav) && actual[0]) { ejecutar_orden((char[]){ "/favorita" }); dibujar(); return; }
    if (e->x >= cs_arrancar.x && e->x < cs_arrancar.x + 200 && e->y >= cs_arrancar.y && e->y < cs_arrancar.y + 18) {
        if (casilla_tratar(&cs_arrancar, e)) { arrancar_con_sesion = cs_arrancar.marcada; ajustes_guardar(); registrar("abubilla: abrir al iniciar %d\n", arrancar_con_sesion); }
        dibujar();
        return;
    }
    int r = rico_tratar(j, visor, e);
    if (r == RICO_NADA && (e->botoes & 1)) {
        int sec = rico_secao_em(visor, e->x, e->y);
        if (sec >= 0 && sec < nsec) {   /* pulsar una imagen la enseña; un fichero se abre */
            mutex_tomar(&trava);
            sala_t *s = sala_buscar(actual);
            abmsg_t *a = s ? &s->m[mapa_sec[sec]] : NULL;
            int tipo = a ? a->tipo : -1, desde_el_final = 0;
            if (a) for (int i = s->n - 1; i >= 0; i--) { if (s->m[i].tipo != MT_SISTEMA) desde_el_final++; if (&s->m[i] == a) break; }
            mutex_largar(&trava);
            if (tipo == MT_IMAGEN || tipo == MT_FICHERO) {
                char cmd[40];
                formatar_texto(cmd, sizeof cmd, "%s %d", tipo == MT_IMAGEN ? "/ver" : "/abrir", desde_el_final);
                ejecutar_orden(cmd);
            }
        }
    }
    if (dentro_area(e->x, e->y, &entrada)) { foco_ui = 0; area_tratar(j, &entrada, e); dibujar(); }
}

static void tratar_menu(const evento_t *e)
{
    int cod = (int)e->tecla;
    if ((int)e->x < 0) return;
    if (cod == 3) {   /* el estado propio */
        static const int est[4] = { PR_DISPONIBLE, PR_AUSENTE, PR_OCUPADO, PR_DESCONECTADO };
        if (e->x >= 0 && e->x < 4) {
            mi_estado = est[e->x];
            trabajo_poner(J_PRESENCIA, "", mi_msg, NULL, mi_estado);
            ajustes_guardar();
            registrar("abubilla: estado propio %s\n", texto_estado(mi_estado));
        }
        dibujar();
        return;
    }
    if (cod == 4) { if (e->x >= 0 && e->x <= 4) { tema_color = e->x; ajustes_guardar(); } dibujar(); return; }
    if (cod == 5) {
        int f = menu_msg;
        if (f < 0 || f >= nfilas || filas[f].sala < 0) return;
        if (e->x == 0) abrir_fila(f);
        else if (e->x == 1) { abrir_fila(f); ejecutar_orden((char[]){ "/favorita" }); }
        else if (e->x == 2) { abrir_fila(f); if (confirmar(_("Salir de la sala"), _("¿Salir de esta sala?"))) ejecutar_orden((char[]){ "/salir" }); }
        dibujar();
        return;
    }
    if (menu_msg < 0) return;
    mutex_tomar(&trava);
    sala_t *s = sala_buscar(actual);
    int desde_el_final = 0;
    abmsg_t *a = s && menu_msg < s->n ? &s->m[menu_msg] : NULL;
    if (a) for (int i = s->n - 1; i >= 0; i--) { if (s->m[i].tipo != MT_SISTEMA) desde_el_final++; if (&s->m[i] == a) break; }
    char copia[600] = "";
    if (a && a->texto) copia_texto(copia, a->texto, sizeof copia);
    mutex_largar(&trava);
    if (!a) return;
    char cmd[40];
    switch (e->x) {
    case 0: formatar_texto(cmd, sizeof cmd, "/r %d", desde_el_final); ejecutar_orden(cmd); break;
    case 1: copiar_texto(copia, (unsigned)tam_texto(copia)); break;
    case 2: formatar_texto(cmd, sizeof cmd, a->tipo == MT_IMAGEN ? "/ver %d" : "/abrir %d", desde_el_final); ejecutar_orden(cmd); break;
    case 3: formatar_texto(cmd, sizeof cmd, "/guardar %d", desde_el_final); ejecutar_orden(cmd); break;
    }
    dibujar();
}

static int ventana(void)
{
    j = jan_abrir("Abubilla", 940, 620);
    if (!j) return 1;
    jan_estilo(j, JAN_REDIMENSIONAVEL, 700, 500);
    visor = rico_criar(x0(), TOPO, ancho_p(), alto_visor());
    if (!visor || !area_iniciar(&entrada, x0(), j->alt - BASE + 50, ancho_p() - 120, BASE - 58)) return 1;
    cx_clave.oculta = true;
    cx_srv.foco = true;
    cs_arrancar.marcada = arrancar_con_sesion;
    copia_texto(cx_msg.texto, mi_msg, sizeof cx_msg.texto);
    modo_login = !hay_cuenta;
    if (modo_login) {
        cx_srv.texto[0] = 0;
        foco_login = 0;
    }
    maquetar();
    ult_entrada = tempo_ms();
    dibujar();
    registrar("abubilla: ventana %dx%d lista\n", j->larg, j->alt);
    evento_t e;
    for (;;) {
        if (modo_login && hay_cuenta) { modo_login = false; maquetar(); dibujar(); }
        if (!modo_login && !hay_cuenta) { modo_login = true; dibujar(); }
        if (zumbido_pend) { zumbido_pend = 0; sacudir(); }
        if (proximo_evento(j->id, &e, false) != 1) {
            if (esperar_evento(j->id, &e, 120) != 1) {
                bandeja_actualizar();
                titulo_actualizar();
                if (ver_visto != version) dibujar();
                continue;
            }
        }
        if (e.tipo == EV_TECLA || e.tipo == EV_CLIQUE) ult_entrada = tempo_ms();
        if (e.tipo == EV_FECHAR) break;
        if (jan_redimensionar(j, &e)) { maquetar(); copia_texto(sala_dibujada, "", 1); dibujar(); continue; }
        if (e.tipo == EV_TEMA) { dibujar(); continue; }
        if (e.tipo == EV_MENU) { tratar_menu(&e); continue; }
        if (e.tipo == EV_TECLA) { tecla(&e); continue; }
        if (e.tipo == EV_RODA) {
            if (!modo_login) {
                if (e.x < LATERAL) { lista_off += (int)e.cliques > 0 ? 1 : -1; if (lista_off < 0) lista_off = 0; dibujar(); }
                else rico_tratar(j, visor, &e);
            }
            continue;
        }
        if (e.tipo == EV_CLIQUE) { clique(&e); continue; }
        if ((e.tipo == EV_MOVER || e.tipo == EV_SOLTOU) && !modo_login) area_tratar(j, &entrada, &e);
    }
    bandeja_app(BANDEJA_APP_QUITAR);
    return 0;
}

/* ------------------------------------------------------------- principal */

static const char *const AYUDA =
    "uso: abubilla [--consola [--espera MS]] [--arrancar]\n"
    "     abubilla --iniciar-sesion SERVIDOR USUARIO [--cacert F] [--inseguro]   (la contraseña, por la entrada estándar)\n"
    "     abubilla --cerrar-sesion | --estado\n"
    "Mensajería de SaguiOS (Matrix). El token se guarda cifrado en tu llavero (~/.config/llavero).\n";

int principal(int argc, char **argv)
{
    bool es_consola = false, arrancar = false, ini = false, cerrar = false, estado = false;
    unsigned espera = 25000;
    const char *srv = NULL, *usr = NULL, *cacert = NULL;
    bool inseguro = false;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!compara_texto(a, "--ayuda") || !compara_texto(a, "--ajuda") || !compara_texto(a, "-h")) { imprimir("%s", AYUDA); return 0; }
        else if (!compara_texto(a, "--consola")) es_consola = true;
        else if (!compara_texto(a, "--arrancar")) arrancar = true;
        else if (!compara_texto(a, "--cerrar-sesion")) cerrar = true;
        else if (!compara_texto(a, "--estado")) estado = true;
        else if (!compara_texto(a, "--inseguro")) inseguro = true;
        else if (!compara_texto(a, "--espera") && i + 1 < argc) espera = (unsigned)texto_para_int(argv[++i]);
        else if (!compara_texto(a, "--cacert") && i + 1 < argc) cacert = argv[++i];
        else if (!compara_texto(a, "--iniciar-sesion") && i + 2 < argc) { ini = true; srv = argv[++i]; usr = argv[++i]; }
        else { imprimir("%s", AYUDA); return 1; }
    }
    ajustes_leer();
    if (arrancar && !arrancar_con_sesion) return 0;   /* el escritorio lo llama siempre; solo abre si la persona lo pidió */
    if (ini) {
        char clave[200], err[200];
        memset(&cta, 0, sizeof cta);
        cta.espera_ms = espera;
        if (cacert) copia_texto(cta.cacert, cacert, sizeof cta.cacert);
        cta.inseguro = inseguro;
        int n = ler_linha(0, clave, sizeof clave);
        if (n < 0) clave[0] = 0;
        if (proto->iniciar_sesion(&cta, srv, usr, clave, err, sizeof err) < 0) { cripto_apagar(clave, sizeof clave); imprimir("abubilla: no se pudo iniciar la sesión: %s\n", err); return 1; }
        cripto_apagar(clave, sizeof clave);
        if (cuenta_guardar(err, sizeof err) < 0) { imprimir("abubilla: %s\n", err); return 1; }
        imprimir("Sesión iniciada como %s en %s (token guardado en el llavero)\n", cta.user_id, cta.base_txt);
        registrar("abubilla: sesion iniciada\n");
        return 0;
    }
    char err[200] = "";
    int r = cuenta_cargar(err, sizeof err);
    cta.espera_ms = espera;
    if (r < 0) { imprimir("abubilla: %s\n", err); if (es_consola || estado || cerrar) return 1; }
    hay_cuenta = r == 0;
    if (estado) { imprimir(hay_cuenta ? "Sesión: %s en %s\n" : "Sin sesión%s%s\n", hay_cuenta ? cta.user_id : "", hay_cuenta ? cta.base_txt : ""); return hay_cuenta ? 0 : 1; }
    if (cerrar) {
        if (!hay_cuenta) { imprimir("No hay sesión.\n"); return 1; }
        proto->cerrar_sesion(&cta);
        cuenta_borrar();
        imprimir("Sesión cerrada y token borrado del llavero.\n");
        return 0;
    }
    semaforo_criar(&cola_sem, 0);
    if (es_consola) {
        if (!hay_cuenta) { imprimir("abubilla: no hay sesión (abubilla --iniciar-sesion SERVIDOR USUARIO)\n"); return 1; }
        return consola();
    }
    thread_create(hilo_acciones, NULL, 0);
    if (hay_cuenta) thread_create(hilo_sync, NULL, 0);
    return ventana();
}
