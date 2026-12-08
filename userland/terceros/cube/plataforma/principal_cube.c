// SPDX-License-Identifier: zlib
/* principal_cube.c - el lanzador de Cube en el SaguiOS (D543).
 *
 * Los programas del SaguiOS empiezan en principal(argc, argv). Cube espera ejecutarse desde la
 * carpeta que tiene data/ y packages/ (y escribe ahí su config.cfg, las partidas y las capturas),
 * así que este lanzador:
 *   - busca esa carpeta en la partición de juegos: cada subcarpeta de /jogos (y de jogos/ de los
 *     discos montados) con data/newchars.png y packages/. Prefiere la que trae el mapa de
 *     arranque (packages/base/metl3.cgz, el juego completo de 2005) sobre el paquete libre;
 *   - cambia a ella y llama al main() del juego;
 *   - si no hay datos, abre una ventana que explica cómo conseguirlos (con «Buscar otra vez»); si solo
 *     está el paquete libre, ofrece, solo la primera vez, jugar con él o bajar los datos originales. En las dos hay un botón
 *     «Descargar los datos originales del juego» (descarga_cube.c: de la web original, con la suma
 *     SHA-256 comprobada, a /jogos/Cube; para uso propio de la persona);
 * Opciones propias (se quitan antes de pasar el resto al motor, que admite -w, -h, -t, -d...):
 *   --datos CARPETA     usar esa carpeta (sin buscar)
 *   --pantalla-completa la ventana nace a pantalla completa (por defecto, en ventana de 640x480)
 *   --descargar         abre directamente la ventana de descarga de los datos originales (también la entrada
 *                       «Cube: descargar los datos originales» del menú Inicio > Juegos)
 *   --descarga-url U, --descarga-suma H, --descarga-tam N, --descarga-cacert F, --descarga-auto:
 *                       otro origen para la descarga; SOLO PARA PRUEBAS
 * Sin el mapa metl3 (el paquete libre), arranca en libre1.
 */
#include "sagui.h"
#include "gui.h"
#include "descarga_cube.h"

#include <string.h>
#include <stdio.h>
#include <strings.h>
#include <stdlib.h>

#define PATH_C 200

int main(int argc, char **argv);

static char achada[PATH_C];
static int  melhor_nota;

static int existe(const char *a, const char *b)
{
    char c[PATH_C];
    info_arquivo_t inf;
    caminho_juntar(c, sizeof c, a, b);
    return info_arquivo(c, &inf) >= 0;
}

/* 0 = no sirve; 1 = datos libres (sin el mapa de arranque); 2 = el juego completo de 2005. */
static int nota(const char *pasta)
{
    if (!existe(pasta, "data/newchars.png") || !existe(pasta, "packages")) return 0;
    return existe(pasta, "packages/base/metl3.cgz") ? 2 : 1;
}

static void considerar(const char *pasta)
{
    int n = nota(pasta);
    if (n > melhor_nota) {
        melhor_nota = n;
        strncpy(achada, pasta, sizeof achada - 1);
        achada[sizeof achada - 1] = 0;
    }
}

static void procurar_em(const char *base)
{
    char c[PATH_C];
    entrada_pasta_t e;
    for (int i = 0; listar(base, i, &e) > 0 && i < 256; i++) {
        if (e.tipo != TIPO_PASTA || e.nome[0] == '.') continue;
        caminho_juntar(c, sizeof c, base, e.nome);
        considerar(c);
    }
}

static int buscar_dados(void)
{
    melhor_nota = 0;
    achada[0] = 0;
    procurar_em("/jogos");
    info_disco_t d;
    for (int i = 0; listar_discos(i, &d) == 1; i++) {
        char c[PATH_C];
        if (!d.ponto[0] || strcmp(d.ponto, "/jogos") == 0) continue;
        caminho_juntar(c, sizeof c, d.ponto, "jogos");
        procurar_em(c);
    }
    return melhor_nota > 0;
}

/* Una ventana de texto con hasta 3 botones (anchos según su texto); devuelve el índice pulsado, o -1 (Esc/cerrar).
 * Enter = el primero. Las líneas vacías se dejan en blanco; las demás se traducen. */
static int janela_texto(const char *titulo, const char *const *linhas, int n, const char *const *botoes, int nb, const char *aviso)
{
    int alto = 60 + n * 18 + 50, larg = 760;
    jan_t *j = jan_abrir(_(titulo), larg, alto);
    if (!j) return -1;
    int by = alto - 46;
    botao_t b[3];
    int total = 0;
    for (int i = 0; i < nb; i++) {
        b[i].texto = _(botoes[i]);
        b[i].l = (int)strlen(b[i].texto) * 8 + 28;
        b[i].a = 28; b[i].y = by; b[i].apertado = false;
        total += b[i].l + (i ? 12 : 0);
    }
    int x = (larg - total) / 2;
    for (int i = 0; i < nb; i++) { b[i].x = x; x += b[i].l + 12; }
    int r = -1;
    for (;;) {
        g_retangulo(j, 0, 0, j->larg, j->alt, COR_FUNDO);
        for (int i = 0; i < n; i++) if (linhas[i][0]) rotulo(j, 16, 14 + i * 18, _(linhas[i]), i < 1 ? COR_DESTAQUE : COR_TEXTO);
        if (aviso) rotulo(j, 16, by - 22, _(aviso), COR_TEXTO_FRACO);
        for (int i = 0; i < nb; i++) botao_desenhar(j, &b[i]);
        jan_mostrar(j);
        evento_t e;
        if (proximo_evento(j->id, &e, true) != 1) continue;
        if (e.tipo == EV_FECHAR) break;
        if (e.tipo == EV_TECLA && e.tecla == TECLA_ESC) break;
        if (e.tipo == EV_TECLA && e.tecla == 10) { r = 0; break; }
        for (int i = 0; i < nb && r < 0; i++) if (botao_tratar(j, &b[i], &e)) r = i;
        if (r >= 0) break;
    }
    jan_fechar(j);
    return r;
}

static descarga_cfg_t cfg_descarga;

/* Abre la ventana de descarga de los datos originales; 1 = quedaron instalados y se quiere jugar. */
static int descargar_datos(void)
{
    return descarga_cube(&cfg_descarga) && buscar_dados();
}

static int janela_sem_dados(void)
{
    static const char *const linhas[] = {
        N_("No se encuentran los datos de Cube (data/ y packages/)."),
        "",
        N_("El código de Cube es libre (licencia zlib), pero sus mapas, texturas, modelos y"),
        N_("sonidos son de muchos autores, con condiciones propias (algunos solo no comercial,"),
        N_("otros sin permiso para redistribuir), y no vienen con el SaguiOS. Puede:"),
        "",
        N_("  - bajarlos de la web original, para su uso propio, con el botón de abajo;"),
        N_("  - copiar a mano la carpeta del juego (con data/ y packages/) a /jogos/Cube;"),
        N_("  - al compilar el sistema: tools/cube_datos.sh los prepara en input_share/games/Cube."),
        "",
        N_("Cuando los datos estén a mano, pulse «Buscar otra vez»."),
    };
    static const char *const botoes[] = { N_("Buscar otra vez"), N_("Descargar los datos originales del juego"), N_("Cerrar") };
    const char *aviso = NULL;
    registrar("[CUBE] faltan los datos: ventana de ayuda");
    for (;;) {
        int r = janela_texto(N_("Cube: faltan los datos"), linhas, (int)(sizeof linhas / sizeof linhas[0]), botoes, 3, aviso);
        if (r == 1) { if (descargar_datos()) return 1; continue; }
        if (r != 0) return 0;
        if (buscar_dados()) return 1;
        aviso = N_("Todavía no están: compruebe la carpeta y el montaje.");
    }
}

/* La oferta de bajar los datos originales sale solo la primera vez (ampliación de D543): se anota con un archivo
 * vacío en la carpeta del paquete libre (la partición de juegos es de lectura y escritura) y, si no se puede
 * escribir ahí, en /tmp (así no vuelve a molestar en la misma sesión). */
#define MARCA_OFERTA ".oferta_vista"
#define MARCA_OFERTA_TMP "/tmp/cube_oferta_vista"

static int oferta_ya_vista(void)
{
    char c[PATH_C];
    info_arquivo_t inf;
    caminho_juntar(c, sizeof c, achada, MARCA_OFERTA);
    return info_arquivo(c, &inf) >= 0 || info_arquivo(MARCA_OFERTA_TMP, &inf) >= 0;
}

static void anotar_oferta_vista(void)
{
    char c[PATH_C];
    caminho_juntar(c, sizeof c, achada, MARCA_OFERTA);
    int fd = abrir(c, ABRIR_ESCREVER | ABRIR_CRIAR | ABRIR_TRUNCAR);
    if (fd < 0) fd = abrir(MARCA_OFERTA_TMP, ABRIR_ESCREVER | ABRIR_CRIAR | ABRIR_TRUNCAR);
    if (fd >= 0) fechar(fd);
    else registrar("[CUBE] no se pudo anotar que la oferta ya salió");
}

/* Solo está el paquete libre (un mapa de prueba): se ofrece bajar el juego completo. 1 = jugar con lo que haya. */
static int janela_so_livre(void)
{
    anotar_oferta_vista();   /* antes de abrir la ventana: salga como salga, solo se ofrece una vez */
    registrar("[CUBE] solo el paquete libre: ventana de oferta");
    static const char *const linhas[] = {
        N_("Cube: solo está el paquete libre"),
        "",
        N_("Con el sistema viene un paquete libre: un mapa de prueba, sin modelos ni música."),
        N_("Para jugar con los mapas, modelos, sonidos y música del juego original puede"),
        N_("bajar sus datos de la web original (para su uso propio; son de sus autores,"),
        N_("con condiciones propias, y no se distribuyen con SaguiOS)."),
    };
    static const char *const botoes[] = { N_("Jugar con el paquete libre"), N_("Descargar los datos originales del juego"), N_("Cerrar") };
    for (;;) {
        int r = janela_texto(N_("Cube"), linhas, (int)(sizeof linhas / sizeof linhas[0]), botoes, 3, NULL);
        if (r == 0) return 1;
        if (r == 1) { if (descargar_datos()) return 1; continue; }
        return 0;
    }
}

int principal(int argc, char **argv)
{
    static char *args[64];
    const char *datos = NULL;
    int n = 0, cheia = 0, descargar = 0;
    args[n++] = (char *)"cube";
    for (int i = 1; i < argc && n < 56; i++) {
        if (strcmp(argv[i], "--datos") == 0 && i + 1 < argc) { datos = argv[++i]; continue; }
        if (strcmp(argv[i], "--pantalla-completa") == 0) { cheia = 1; continue; }
        if (strcmp(argv[i], "--descargar") == 0) { descargar = 1; continue; }
        /* Solo para pruebas: otro origen (con su suma, tamaño y autoridad) para la descarga */
        if (strcmp(argv[i], "--descarga-url") == 0 && i + 1 < argc) { cfg_descarga.url = argv[++i]; continue; }
        if (strcmp(argv[i], "--descarga-suma") == 0 && i + 1 < argc) { cfg_descarga.sha256 = argv[++i]; continue; }
        if (strcmp(argv[i], "--descarga-tam") == 0 && i + 1 < argc) { cfg_descarga.tam = (unsigned)atoi(argv[++i]); continue; }
        if (strcmp(argv[i], "--descarga-cacert") == 0 && i + 1 < argc) { cfg_descarga.cacert = argv[++i]; continue; }
        if (strcmp(argv[i], "--descarga-auto") == 0) { cfg_descarga.auto_iniciar = 1; continue; }
        args[n++] = argv[i];
    }
    if (datos) {
        strncpy(achada, datos, sizeof achada - 1);
        achada[sizeof achada - 1] = 0;
    } else if (descargar) {
        if (!descargar_datos()) return 0;   /* «Cerrar»: no se lanza el juego */
    } else if (!buscar_dados()) {
        if (!janela_sem_dados()) return 1;
    } else if (melhor_nota < 2 && !oferta_ya_vista() && !janela_so_livre()) {
        return 0;
    }
    registrar("[CUBE] datos en %s", achada);
    mudar_pasta(achada);
    if (!cheia && n < 54) { memmove(&args[2], &args[1], (size_t)(n - 1) * sizeof args[0]); args[1] = (char *)"-t"; n++; }   /* en ventana */
    if (!existe(achada, "packages/base/metl3.cgz") && n < 55) args[n++] = (char *)"-Llibre1";   /* el paquete libre trae su propio mapa */
    args[n] = NULL;
    return main(n, args);
}
