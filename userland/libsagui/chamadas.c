// SPDX-License-Identifier: GPL-3.0-only
/* chamadas.c - una función por llamada de sistema (convención en abi.h). */
#include "sagui.h"

static inline int chamar(unsigned n, unsigned a, unsigned b, unsigned c)
{
    int r;
    __asm__ volatile("int $0x80" : "=a"(r) : "a"(n), "b"(a), "c"(b), "d"(c) : "memory");
    return r;
}

/* El programa nuevo hereda el entorno actual (environ), como en Unix (D037). */
int  executar(const char *c, char *const argv[]) { return chamar(SIS_EXECUTAR, (unsigned)c, (unsigned)argv, (unsigned)environ); }
int  executar_env(const char *c, char *const argv[], char *const envp[]) { return chamar(SIS_EXECUTAR, (unsigned)c, (unsigned)argv, (unsigned)envp); }
int  esperar(int pid, int *codigo)    { return chamar(SIS_ESPERAR, (unsigned)pid, (unsigned)codigo, 0); }
int  recolher(int *codigo)            { return chamar(SIS_ESPERAR, (unsigned)-1, (unsigned)codigo, 1); }
void sair(int codigo)                 { chamar(SIS_SAIR, (unsigned)codigo, 0, 0); for (;;) ; }
int  meu_pid(void)                    { return chamar(SIS_PID, 0, 0, 0); }
int  matar(int pid)                   { return chamar(SIS_MATAR, (unsigned)pid, 0, 0); }
int  abrir(const char *c, int modo)   { return chamar(SIS_ABRIR, (unsigned)c, (unsigned)modo, 0); }
int  ler(int fd, void *b, unsigned n) { return chamar(SIS_LER, (unsigned)fd, (unsigned)b, n); }
int  escrever(int fd, const void *b, unsigned n) { return chamar(SIS_ESCREVER, (unsigned)fd, (unsigned)b, n); }
int  fechar(int fd)                   { return chamar(SIS_FECHAR, (unsigned)fd, 0, 0); }
int  posicionar(int fd, int d, int o) { return chamar(SIS_POSICIONAR, (unsigned)fd, (unsigned)d, (unsigned)o); }
/* D659: posición absoluta de 0 a 4 GB-64K (el kernel toma el desplazamiento con signo: más de 2 GB va en
 * dos pasos) y el tamaño de un fichero abierto. Una posición de 2 GB o más vuelve como int negativo: vale
 * si coincide con la pedida (los errores son negativos pequeños). */
#define POS_LONGA_MAX 0xFFFEFFFFu
int posicionar_longo(int fd, unsigned pos)
{
    if (pos > POS_LONGA_MAX) return ERRO_INVALIDO;
    if (pos <= 0x7FFFFFFFu) { int r = posicionar(fd, (int)pos, POS_INICIO); return r < 0 ? r : 0; }
    int r = posicionar(fd, 0x7FFFFFFF, POS_INICIO);
    if (r < 0) return r;
    r = posicionar(fd, (int)(pos - 0x7FFFFFFFu), POS_ATUAL);
    return (unsigned)r == pos ? 0 : (r < 0 && (unsigned)r > POS_LONGA_MAX ? r : ERRO_INVALIDO);
}
long long tamanho_fd(int fd)
{
    int r = posicionar(fd, 0, POS_ATUAL);
    if (r < 0 && (unsigned)r > POS_LONGA_MAX) return -1;
    unsigned atual = (unsigned)r;
    int f = posicionar(fd, 0, POS_FIM);
    posicionar_longo(fd, atual);
    if (f < 0 && (unsigned)f > POS_LONGA_MAX) return -1;
    return (long long)(unsigned)f;
}
int  info_arquivo(const char *c, info_arquivo_t *i) { return chamar(SIS_INFO_ARQUIVO, (unsigned)c, (unsigned)i, 0); }
int  criar_pasta(const char *c)       { return chamar(SIS_CRIAR_PASTA, (unsigned)c, 0, 0); }
int  remover_pasta(const char *c)     { return chamar(SIS_REMOVER_PASTA, (unsigned)c, 0, 0); }
int  apagar(const char *c)            { return chamar(SIS_APAGAR, (unsigned)c, 0, 0); }
int  listar(const char *c, int i, entrada_pasta_t *e) { return chamar(SIS_LISTAR, (unsigned)c, (unsigned)i, (unsigned)e); }
int  mudar_pasta(const char *c)       { return chamar(SIS_MUDAR_PASTA, (unsigned)c, 0, 0); }
int  pasta_atual(char *b, unsigned n) { return chamar(SIS_PASTA_ATUAL, (unsigned)b, n, 0); }
int  truncar(int fd, unsigned tamanho) { return chamar(SIS_TRUNCAR, (unsigned)fd, tamanho, 0); }
int  sincronizar(int fd) { return chamar(SIS_SINCRONIZAR, (unsigned)fd, 0, 0); }
int  renomear(const char *o, const char *d) { return chamar(SIS_RENOMEAR, (unsigned)o, (unsigned)d, 0); }
int  criar_pipe(int fds[2])           { return chamar(SIS_PIPE, (unsigned)fds, 0, 0); }
int  abrir_tv(int fds[2])             { return chamar(SIS_ABRIR_TV, (unsigned)fds, 0, 0); }
int  tv_tamanho(int op, int fd, int lin, int col)
{
    int r;
    __asm__ volatile("int $0x80" : "=a"(r) : "a"(SIS_TV_TAMANHO), "b"(op), "c"(fd), "d"(lin), "S"(col) : "memory");
    return r;
}
int  primeiro_plano(int grupo)        { return chamar(SIS_PRIMEIRO_PLANO, (unsigned)grupo, 0, 0); }
int  definir_grupo(int pid, int grupo) { return chamar(SIS_GRUPO, (unsigned)pid, (unsigned)grupo, 0); }
int  interrupcoes(void)               { return chamar(SIS_INTERRUPCOES, 0, 0, 0); }
int  tipo_descritor(int fd)           { return chamar(SIS_TIPO_DESCRITOR, (unsigned)fd, 0, 0); }
int  duplicar(int a, int n)           { return chamar(SIS_DUPLICAR, (unsigned)a, (unsigned)n, 0); }
int  disponivel(int fd)               { return chamar(SIS_DISPONIVEL, (unsigned)fd, 0, 0); }
int  esperar_rede(unsigned visto, unsigned ms) { return chamar(SIS_ESPERAR_REDE, visto, ms, 0); }
int  dormir(unsigned ms)              { return chamar(SIS_DORMIR, ms, 0, 0); }
int  bytes_aleatorios(void *b, unsigned n) { return chamar(SIS_ALEATORIO, (unsigned)b, n, 0); }
int  info_aleatorio(info_aleatorio_t *i) { return chamar(SIS_INFO_ALEATORIO, (unsigned)i, 0, 0); }
int  copiar_texto(const char *t, unsigned n) { return chamar(SIS_COPIAR_TEXTO, (unsigned)t, n, 0); }
/* Copia hasta max - 1 bytes y termina en cero; devuelve el tamaño guardado en el
 * kernel (si es >= max, el texto llegó cortado). buf NULL / max 0: solo el tamaño. */
int  colar_texto(char *buf, unsigned max)
{
    int r = chamar(SIS_COLAR_TEXTO, (unsigned)buf, max ? max - 1 : 0, 0);
    if (r >= 0 && buf && max) buf[(unsigned)r < max - 1 ? (unsigned)r : max - 1] = 0;
    return r;
}
unsigned tempo_ms(void)               { return (unsigned)chamar(SIS_TEMPO, 0, 0, 0); }
int  ler_data(data_t *d)              { return chamar(SIS_DATA, (unsigned)d, 0, 0); }
int  info_sistema(int t, void *b, unsigned n) { return chamar(SIS_INFO_SISTEMA, (unsigned)t, (unsigned)b, n); }
void *aumentar_memoria(unsigned n)    { int r = chamar(SIS_AUMENTAR_MEM, n, 0, 0); return (r < 0 && r > -100) ? NULL : (void *)r; }
/* D209: páginas del área de datos (MEM_* en abi.h); la usa el malloc. */
int  memoria_paginas(int op, void *e, unsigned n) { return chamar(SIS_MEMORIA, (unsigned)op, (unsigned)e, n); }
/* D218: el bloqueo de publicidad por DNS (BLOQ_* en abi.h). */
int  bloqueo_dns(int op, const void *a, unsigned b) { return chamar(SIS_BLOQUEO, (unsigned)op, (unsigned)a, b); }
/* D216: con servicios en marcha, el kernel reinicia desde su tarea "apagar"
 * después de pararlos: la llamada vuelve y aquí solo se espera. */
/* D255: si el kernel lo niega (un servicio, una sesión SSH sin ser root), vuelve con el error. */
int  reiniciar(void)                  { return reiniciar_metodo(0); }
/* D450: el primer método de reinicio que prueba el kernel (REINICIO_* en sagui.h; 0 = el orden normal). */
int  reiniciar_metodo(int m)          { int r = chamar(SIS_REINICIAR, (unsigned)m, 0, 0); if (r == ERRO_ACESSO) return r; for (;;) dormir(1000); }
/* D216: el gestor de servicios (SERV_* en abi.h). */
int  servicos_kernel(int op, int arg) { return chamar(SIS_SERVICOS, (unsigned)op, (unsigned)arg, 0); }
int  servicos_kernel3(int op, int a, int b) { return chamar(SIS_SERVICOS, (unsigned)op, (unsigned)a, (unsigned)b); }
/* D255: usuarios (USU_* en abi.h). */
int  usuario_op(int op, int a, int b) { return chamar(SIS_USUARIO, (unsigned)op, (unsigned)a, (unsigned)b); }
/* El kernel apaga en una tarea propia: aquí solo se espera (D113). Sin ACPI la
 * máquina queda parada con el aviso «Ya puedes apagar el ordenador». */
int  desligar(void)                   { int r = chamar(SIS_DESLIGAR, 0, 0, 0); if (r == ERRO_ACESSO) return r; for (;;) dormir(1000); }
int  acpi_controle(int op)            { return chamar(SIS_ACPI, (unsigned)op, 0, 0); }
int  modos_video(modo_video_t *v, int n) { return chamar(SIS_MODOS_VIDEO, (unsigned)v, (unsigned)n, 0); }
int  trocar_modo_video(int l, int a, int op) { return chamar(SIS_MUDAR_MODO, (unsigned)l | (unsigned)a << 16, (unsigned)op, 0); }
/* D290: varias pantallas (TELAS_OP_* en abi.h). */
int  telas_sis(int op, unsigned a, unsigned b) { return chamar(SIS_TELAS, (unsigned)op, a, b); }
int  modo_terminal(int m)             { return chamar(SIS_MODO_TERMINAL, (unsigned)m, 0, 0); }
int  limpar_tela(void)                { return chamar(SIS_LIMPAR_TELA, 0, 0, 0); }
int  registrar_texto(const char *t)   { return chamar(SIS_REGISTRAR, (unsigned)t, 0, 0); }
int  listar_discos(int i, info_disco_t *d) { return chamar(SIS_LISTAR_DISCOS, (unsigned)i, (unsigned)d, 0); }
int  montar(const char *nome)         { return chamar(SIS_MONTAR, (unsigned)nome, 0, 0); }
int  montar_em(const char *nome, const char *ponto, int opcoes)
                                      { return chamar(SIS_MONTAR, (unsigned)nome, (unsigned)ponto, (unsigned)opcoes); }
int  desmontar(const char *nome)      { return chamar(SIS_DESMONTAR, (unsigned)nome, 0, 0); }
/* D233: desmonta el CD/DVD y abre la bandeja (fechar = 1: la cierra). */
int  expulsar_disco(const char *nome, int fechar)
                                      { return chamar(SIS_DISCO_BLOCOS, DBLOCO_EXPULSAR, (unsigned)nome, (unsigned)fechar); }
int  tocar(const nota_t *notas, int n, int modo) { return chamar(SIS_BIP, (unsigned)notas, (unsigned)n, (unsigned)modo); }
int  bip(int freq, int ms)
{
    nota_t n = { (uint16_t)freq, (uint16_t)ms };
    return tocar(&n, 1, BIP_SUBSTITUIR);
}
int  teclas_seguradas(unsigned char mapa[32]) { return chamar(SIS_TECLAS_SEGURADAS, (unsigned)mapa, 0, 0); }
int  teclado_layout(int layout)        { return chamar(SIS_TECLADO, (unsigned)layout, 0, 0); }
int  acento_cor(int rgb)               { return chamar(SIS_ACENTO, (unsigned)rgb, 0, 0); }
int  bandeja_app(unsigned no_leidos) { return chamar(SIS_BANDEJA_APP, 0, no_leidos, 0); }   /* D542 */
int  bandeja_lince(unsigned abiertos, unsigned semaforo) { return chamar(SIS_BANDEJA_APP, BANDEJA_APP_LINCE, abiertos, semaforo); }   /* D575 */
int  cursor_op(unsigned op, unsigned tema, unsigned tamano) { return chamar(SIS_CURSOR, op, tema, tamano); }   /* D482 */
int  esquema_op(unsigned op, void *ptr, unsigned n) { return chamar(SIS_ESQUEMA, op, (unsigned)ptr, n); }   /* D428 */
void silenciar(void)                  { chamar(SIS_BIP, 0, 0, 0); }

/* ---- audio (D088): la cuarta llamada usa ESI ---- */
static inline int chamar4(unsigned n, unsigned a, unsigned b, unsigned c, unsigned d)
{
    int r;
    __asm__ volatile("int $0x80" : "=a"(r) : "a"(n), "b"(a), "c"(b), "d"(c), "S"(d) : "memory");
    return r;
}

/* D645: valor de una tecla (plano 0 normal, 1 Shift, 2 AltGr, 3 Shift+AltGr); repetición y atajo. */
int  teclado_valor(int layout, int rastreo, int plano) { return chamar4(SIS_TECLADO, (unsigned)TECLADO_OP_VALOR, (unsigned)layout, (unsigned)rastreo, (unsigned)plano); }
int  teclado_repeticion(int atraso, int veloc)
{
    if (atraso < 0 || veloc < 0) return chamar(SIS_TECLADO, (unsigned)TECLADO_OP_REP_LER, 0, 0);
    return chamar(SIS_TECLADO, (unsigned)TECLADO_OP_REP_FIJAR, (unsigned)atraso, (unsigned)veloc);
}
int  teclado_atajo(int a, int b)       { return chamar(SIS_TECLADO, (unsigned)TECLADO_OP_ATALHO, (unsigned)a, (unsigned)b); }
int  teclado_atajo_leer(void)          { return chamar(SIS_TECLADO, (unsigned)TECLADO_OP_ATALHO_LER, 0, 0); }
int  teclado_cambios(void)             { return chamar(SIS_TECLADO, (unsigned)TECLADO_OP_TROCAS, 0, 0); }
int  memoria_proteger(void *e, unsigned n, int prot)   /* D349 */
                                      { return chamar4(SIS_MEMORIA, MEM_PROTEGER, (unsigned)e, n, (unsigned)prot); }
int  fundo_enviar(int op, const uint32_t *px, int y, int n)
                                      { return chamar4(SIS_FUNDO, (unsigned)op, (unsigned)px, (unsigned)y, (unsigned)n); }
int  audio_abrir(int taxa, int canais, int bits)
{
    return chamar(SIS_AUDIO_ABRIR, (unsigned)taxa, (unsigned)(canais | bits << 8), 0);
}
/* Escribe todo, durmiendo cuando el flujo se llena; devuelve n o el error. */
int  audio_escrever(int fd, const void *buf, unsigned n)
{
    const unsigned char *p = buf;
    unsigned feito = 0;
    while (feito < n) {
        int r = chamar4(SIS_AUDIO_ESCREVER, (unsigned)fd, (unsigned)(p + feito), n - feito, 0);
        if (r < 0) return r;
        if (r == 0) break;                /* menos de un cuadro: descartado */
        feito += (unsigned)r;
    }
    return (int)n;
}
int  audio_escrever_sem_bloquear(int fd, const void *buf, unsigned n)
{
    return chamar4(SIS_AUDIO_ESCREVER, (unsigned)fd, (unsigned)buf, n, 1);
}
int  audio_controle(int fd, int op, int valor) { return chamar(SIS_AUDIO_CONTROLE, (unsigned)fd, (unsigned)op, (unsigned)valor); }
int  audio_volume(int fd, int v)      { return audio_controle(fd, AUDIO_VOLUME, v); }
int  audio_volume_mestre(int v)       { return audio_controle(-1, AUDIO_VOLUME, v); }
int  audio_silencio(int v)            { return audio_controle(-1, AUDIO_SILENCIO, v); }
int  audio_salida(int i)              { return audio_controle(-1, AUDIO_SALIDA, i); }
int  audio_pendente(int fd)           { return audio_controle(fd, AUDIO_PENDENTE, 0); }
int  audio_livre(int fd)              { return audio_controle(fd, AUDIO_LIVRE, 0); }
int  audio_fechar(int fd, int esperar) { return chamar(SIS_AUDIO_FECHAR, (unsigned)fd, (unsigned)esperar, 0); }
int  audio_hda(int op, unsigned a, unsigned b) { return chamar(SIS_AUDIO_HDA, (unsigned)op, a, b); }   /* D107 */
int  criar_janela(const char *t, int l, int a, uint32_t **px)
                                      { return chamar(SIS_CRIAR_JANELA, (unsigned)t, (unsigned)(l | (a << 16)), (unsigned)px); }
int  fechar_janela(int id)            { return chamar(SIS_FECHAR_JANELA, (unsigned)id, 0, 0); }
int  atualizar_janela(int id, const retangulo_t *r) { return chamar(SIS_ATUALIZAR_JANELA, (unsigned)id, (unsigned)r, 0); }
int esq_recargar(void);   /* gui_moderno.c */
/* D428: EV_TEMA recarga el esquema de apariencia antes de entregarse al programa; si el programa registró cómo repintarse
 * (tema_ao_mudar), se repinta aquí mismo, y el evento le llega igualmente por si quiere hacer algo más. */
static void (*tema_repintar)(void);
/* D590: tipos de arrastre entre ventanas que el programa acepta como destino (bit 1 << ARR_TIPO_*); con ellos, la libsagui
 * contesta sola al ARRF_ENTRAR (así el aviso junto al cursor cambia sin esperar al bucle del programa). */
static unsigned arr_aceptados;
void arrastre_destino(unsigned tipos) { arr_aceptados = tipos; }
void tema_ao_mudar(void (*repintar)(void)) { tema_repintar = repintar; }
static int tras_evento(int r, evento_t *e)
{
    if (r > 0 && e->tipo == EV_TEMA) {
        esq_recargar();
        if (tema_repintar) tema_repintar();
    }
    if (r > 0 && e->tipo == EV_ARRASTRE && e->tecla == ARRF_ENTRAR && (arr_aceptados >> e->cliques & 1) && e->cliques < 32)
        chamar4(SIS_ARRASTRE, ARR_OP_ACEPTAR, (unsigned)e->janela, 1, 0);
    return r;
}
int  proximo_evento(int id, evento_t *e, bool esperar) { return tras_evento(chamar(SIS_PROXIMO_EVENTO, (unsigned)id, (unsigned)e, esperar), e); }
/* Espera un evento durante hasta ms milisegundos (D083); ms < 0 = sin plazo. */
int  esperar_evento(int id, evento_t *e, int ms)
{
    if (ms < 0) return proximo_evento(id, e, true);
    if (ms == 0) return proximo_evento(id, e, false);
    unsigned prazo = (tempo_ms() + (unsigned)ms) & ~EVENTO_PRAZO;
    return tras_evento(chamar(SIS_PROXIMO_EVENTO, (unsigned)id, (unsigned)e, EVENTO_PRAZO | prazo), e);
}
int  titulo_janela(int id, const char *t) { return chamar(SIS_TITULO_JANELA, (unsigned)id, (unsigned)t, 0); }
int  estilo_janela(int id, unsigned estilo, int min_l, int min_a)
                                      { return chamar(SIS_ESTILO_JANELA, (unsigned)id, estilo, (unsigned)(min_l | (min_a << 16))); }
/* D230: oculta (o vuelve a mostrar) el puntero del sistema sobre la ventana, sin tocar lo demás del estilo. */
int  cursor_janela(int id, bool visivel)
                                      { return estilo_janela(id, JAN_SO_CURSOR | (visivel ? 0u : (unsigned)JAN_SEM_CURSOR), 0, 0); }
int  redimensionar_janela(int id, int l, int a, uint32_t **px)
                                      { return chamar(SIS_REDIMENSIONAR_JANELA, (unsigned)id, (unsigned)(l | (a << 16)), (unsigned)px); }
int  mover_janela(int id, int x, int y) { return chamar(SIS_MOVER_JANELA, (unsigned)id, (unsigned)x, (unsigned)y); }
int  frequencia_controlar(int op, int arg) { return chamar(SIS_FREQUENCIA, (unsigned)op, (unsigned)arg, 0); }   /* D106 */
int  pedir_fechar_janela(int id)     { return chamar(SIS_PEDIR_FECHAR, (unsigned)id, 0, 0); }
/* Menú contextual (D051): cinco argumentos, en EBX, ECX, EDX, ESI y EDI. */
int  menu_contextual(int id, int x, int y, const char *itens, int codigo)
{
    int r;
    __asm__ volatile("int $0x80" : "=a"(r) : "a"(SIS_MENU_CONTEXTUAL), "b"(id), "c"(x), "d"(y), "S"(itens), "D"(codigo)
                     : "memory");
    return r;
}


int  capturar_tela(int id, int rect[4], uint32_t *destino, unsigned max_px)
{
    int r;
    __asm__ volatile("int $0x80" : "=a"(r) : "a"(SIS_CAPTURAR_TELA), "b"(id), "c"(rect), "d"(destino), "S"(max_px) : "memory");
    return r;
}
int  inyectar_entrada(int op, int a, int b) { return chamar(SIS_INYECTAR, (unsigned)op, (unsigned)a, (unsigned)b); }
int  aviso_tela(const char *texto, const char *arquivo) { return chamar(SIS_AVISAR, (unsigned)texto, (unsigned)arquivo, 0); }
int  copiar_imagem(int l, int a, const uint32_t *px) { return chamar(SIS_COPIAR_IMAGEM, (unsigned)(l | (a << 16)), (unsigned)px, 0); }
int  colar_imagem(uint32_t *destino, unsigned max_px) { return chamar(SIS_COLAR_IMAGEM, (unsigned)destino, max_px, 0); }

/* ---- D282: permisos de archivos y dueño en el montaje ---- */
int  permisos_arquivo(const char *c, info_permisos_t *p) { return chamar4(SIS_PERMISOS_ARQ, PARQ_CONSULTAR, (unsigned)c, (unsigned)p, 0); }
int  mudar_permisos(const char *c, unsigned modo)          { return chamar4(SIS_PERMISOS_ARQ, PARQ_MODO, (unsigned)c, modo, 0); }
int  mudar_dono(const char *c, int uid, int gid)       { return chamar4(SIS_PERMISOS_ARQ, PARQ_DONO, (unsigned)c, (unsigned)uid, (unsigned)gid); }
int  mascara_criacao(int nova)                         { return chamar4(SIS_PERMISOS_ARQ, PARQ_UMASK, (unsigned)nova, 0, 0); }
int  fixar_datas(const char *c, unsigned mod, unsigned ace) { return chamar4(SIS_PERMISOS_ARQ, PARQ_DATAS, (unsigned)c, mod, ace); }   /* D341 */
int  fixar_datas_fd(int fd, unsigned mod, unsigned ace)     { return chamar4(SIS_PERMISOS_ARQ, PARQ_DATAS_FD, (unsigned)fd, mod, ace); }

int  montar_dono(const char *nome, const char *ponto, int opcoes, int uid, int gid)
{
    return chamar4(SIS_MONTAR, (unsigned)nome, (unsigned)ponto, (unsigned)opcoes | MONTAR_DONO,
                   (unsigned)(uid & 0xFFFF) | (unsigned)(gid & 0xFFFF) << 16);
}

/* "rwxr-xr-x" (9 letras y el 0; con el pegajoso, "t" o "T" en la última). */
void texto_modo(unsigned modo, char saida[10])
{
    static const char l[] = "rwxrwxrwx";
    for (int i = 0; i < 9; i++) saida[i] = (modo & (0400u >> i)) ? l[i] : '-';
    if (modo & MODO_PEGAJOSO) saida[8] = saida[8] == 'x' ? 't' : 'T';
    saida[9] = 0;
}

/* D401: procesos POSIX (fork, exec, waitpid, señales, poll y fcntl). La libc común los envuelve
 * con los nombres de siempre; aquí solo la llamada. */
int  bifurcar(void)                   { return chamar(SIS_BIFURCAR, 0, 0, 0); }
int  substituir(const char *c, char *const argv[], char *const envp[])
                                      { return chamar(SIS_SUBSTITUIR, (unsigned)c, (unsigned)argv, (unsigned)envp); }
int  esperar_pid(int pid, int *estado, int opcoes)
                                      { return chamar(SIS_ESPERAR_PID, (unsigned)pid, (unsigned)estado, (unsigned)opcoes); }
int  sinal_op(int op, unsigned a, unsigned b, unsigned c) { return chamar4(SIS_SINAL, (unsigned)op, a, b, c); }
int  sondar(sondagem_t *v, unsigned n, int ms) { return chamar(SIS_SONDAR, (unsigned)v, n, (unsigned)ms); }
int  descritor_op(int fd, int op, unsigned arg) { return chamar(SIS_DESCRITOR, (unsigned)fd, (unsigned)op, arg); }
/* D648: la ruta de una carpeta abierta (ABRIR_PASTA), las parejas de sockets y las cuentas de recursos. */
int  descritor_caminho(int fd, char *b, unsigned n) { return chamar4(SIS_DESCRITOR, (unsigned)fd, DESC_CAMINHO, (unsigned)b, n); }
int  par_op(int op, unsigned a, unsigned b) { return chamar(SIS_PAR, (unsigned)op, a, b); }
int  uso_recursos(int quem, uso_recursos_t *u) { return chamar(SIS_USO, (unsigned)quem, (unsigned)u, sizeof *u); }

/* D485: el puente de las unidades de red (cuatro argumentos además de la operación: EDI) y el llavero. */
int ponte_op(int op, unsigned a, unsigned b, unsigned c, unsigned d)
{
    int r;
    __asm__ volatile("int $0x80" : "=a"(r) : "a"(SIS_PONTE), "b"(op), "c"(a), "d"(b), "S"(c), "D"(d) : "memory");
    return r;
}
int chaveiro_op(int op, unsigned a, const void *b) { return chamar(SIS_CHAVEIRO, (unsigned)op, a, (unsigned)b); }

/* D590: arrastrar y soltar entre ventanas (SIS_ARRASTRE). */
int arrastre_op(int op, int janela, unsigned a, unsigned b) { return chamar4(SIS_ARRASTRE, (unsigned)op, (unsigned)janela, a, b); }

/* Empieza un arrastre desde la ventana (en EV_MOVER con el botón izquierdo pulsado). dados: rutas absolutas separadas por
 * salto de línea (ARR_TIPO_URIS) o texto (ARR_TIPO_TEXTO); n bytes, como mucho ARR_MAX_DATOS. 0 = en marcha. */
int arrastre_iniciar(int janela, int tipo, const void *dados, int n)
{
    if (n <= 0 || n > ARR_MAX_DATOS) return ERRO_INVALIDO;
    return arrastre_op(ARR_OP_INICIAR, janela, (unsigned)dados, (unsigned)n | (unsigned)tipo << 24);
}

/* Tras ARRF_SOLTAR: copia los datos a buf (con un cero al final) y devuelve su longitud (cortada a max - 1) o un error. */
int arrastre_datos(int janela, char *buf, int max)
{
    if (max < 2) return ERRO_INVALIDO;
    int r = arrastre_op(ARR_OP_DATOS, janela, (unsigned)buf, (unsigned)max - 1);
    if (r < 0) return r;
    if (r > max - 1) r = max - 1;
    buf[r] = 0;
    return r;
}

/* Recorre una lista de rutas: devuelve la siguiente en ruta (cortada a max - 1) y avanza *pos; 0 al terminar. */
int arrastre_ruta(const char *lista, int *pos, char *ruta, int max)
{
    while (lista[*pos] == '\n') (*pos)++;
    if (!lista[*pos]) return 0;
    int n = 0;
    while (lista[*pos] && lista[*pos] != '\n') { if (n < max - 1) ruta[n++] = lista[*pos]; (*pos)++; }
    ruta[n] = 0;
    return 1;
}
