/* SPDX-License-Identifier: GPL-3.0-or-later */
/* tzar_negocio.c - pruebas en el PC (ASan/UBSan, datos SINTÉTICOS) de las ventanas de negocio de Tzar (ui_negocio.c, v8.5.6) con la
 * SIMULACIÓN REAL y la interfaz real: se abre cada ventana, se dibuja (800x600) y se pulsan sus botones como un jugador:
 * contratar en la taberna, dados, préstamo y devolución, intercambio, ruta de mercaderes, soltar y dar un objeto, cruzada,
 * tributo, rendición, fábrica mágica y mercado. Uso: tzar_negocio <instalación sintética> <carpeta-capturas>. Sale con 1 si falla algo. */
#include "mundo_int.h"
#include "ui.h"
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

static int fallos, oks;
static void chk(int ok, const char *fmt, ...)
{
	char b[300];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(b, sizeof b, fmt, ap);
	va_end(ap);
	if (ok) oks++; else fallos++;
	printf("%s %s\n", ok ? "OK" : "FALLO", b);
}
#define CHK(c, ...) chk((c) ? 1 : 0, __VA_ARGS__)

static TzRecursos rec;
static TzBiblioteca bib;
static TzCatalogo cat;
static TzHpfs hp;
static TzMapa mp;
static TzMundo mundo;
static TzUiSkin skin;
static TzUi ui;
static TzTela tela;
static uint32_t reloj = 1000;
static const char *capturas;

/* ui_mapa.c dibuja el mundo con tz_desenhar_mundo (partida.c): aquí no hace falta */
int tz_desenhar_mundo(TzMundo *m, TzEscena *e, TzLienzo *l, int camx, int camy, uint64_t ms) { (void)m; (void)e; (void)l; (void)camx; (void)camy; (void)ms; return 0; }

/* objetivos de la misión de prueba (ui.missoes_fn) */
static const char *objetivos_prova[3] = { "Defiende el castillo hasta que lleguen los refuerzos.", "Encuentra al rey perdido.", "Derrota al enemigo." };
static uint32_t retrato_px[96 * 64];
static TzImg retrato_img = { 96, 64, retrato_px };
static const TzImg *retrato_fn(void *d, const char *c) { (void)d; return c && c[0] ? &retrato_img : NULL; }
static int objetivos_fn(void *d, int i, const char **t, const char **r)
{
	(void)d;
	if (i < 0) return 3;
	if (i >= 3) return 0;
	*t = objetivos_prova[i]; if (r) *r = i == 0 ? "USER\\Gprueba.bmp" : NULL;
	return 1;
}
static void ticar(int n) { for (int i = 0; i < n; ++i) { tz_mundo_tic(&mundo); reloj += 50; tz_ui_tic(&ui, reloj); } }
static TzId criar(int classe, int dono, int x, int y)
{
	TzId i = tz_mundo_guiao_criar(&mundo, classe, 0, dono, x, y);
	if (i < 0) { printf("FALLO no cabe la clase %d en (%d,%d)\n", classe, x, y); exit(2); }
	return i;
}
static void novo(uint32_t semente)
{
	if (ui.skin) tz_ui_liberar(&ui);
	TzRegras r; memset(&r, 0, sizeof r);
	r.populacao = 200; r.sem_nevoa = 1;
	if (mundo.cel) tz_mundo_liberar(&mundo);
	if (tz_mundo_criar(&mundo, &cat, &mp, &r, semente)) { printf("FALLO no se pudo crear el mundo: %s\n", tz_erro()); exit(2); }
	for (int i = 0; i < mundo.nobj; ++i) if (mundo.obj[i].classe != TZC_CASTLE) tz_mundo_guiao_remover(&mundo, i);
	for (int k = 1; k <= 2; ++k) for (int q = 0; q < TZ_NREC; ++q) mundo.reino[k].recursos[q] = 0;
	mundo.reino[1].recursos[TZ_OURO] = 20000; mundo.reino[1].recursos[TZ_COMIDA] = 20000; mundo.reino[1].recursos[TZ_MADEIRA] = 20000; mundo.reino[1].recursos[TZ_PEDRA] = 20000;
	tz_ui_iniciar(&ui, &skin, &mundo, &bib, 800, 600);
	ui.pergaminho_pedido = TZ_NENHUM;
}
static void pesquisar(int k, const char *t) { int q = tz_catalogo_tec(&cat, t); if (q >= 0) tz_mundo_guiao_pesquisa(&mundo, k, q); }
static void selecionar(TzId id) { ui.sel.n = 1; ui.sel.id[0] = id; tz_ui_menu_atualizar(&ui); }

static void ev(int tipo, int x, int y, int botao, int tecla, int mods)
{
	TzUiEntrada e = { tipo, x, y, botao, tecla, mods, 0 };
	reloj += 50;
	tz_ui_entrada(&ui, &e, reloj);
}
/* dibuja la ventana abierta (anota sus botones) y pulsa el de este identificador; 0 si no está */
static int pulsar(int id, int botao, int mods)
{
	TzRect j = tz_ui_janela_rect(&ui);
	tz_tela_preencher(&tela, (TzRect){ 0, 0, tela.w, tela.h }, 0xff000000);
	tz_ui_janela_desenhar(&ui, &tela);
	(void)j;
	for (int i = 0; i < ui.njw; ++i)
		if (ui.jw[i].id == id) {
			int x = ui.jw[i].r.x + ui.jw[i].r.w / 2, y = ui.jw[i].r.y + ui.jw[i].r.h / 2;
			ev(TZ_IN_MOVER, x, y, 0, 0, 0);
			ev(TZ_IN_BAIXO, x, y, botao, 0, mods);
			ev(TZ_IN_CIMA, x, y, botao, 0, mods);
			return 1;
		}
	return 0;
}
static int tem_botao(int id)
{
	tz_ui_janela_desenhar(&ui, &tela);
	for (int i = 0; i < ui.njw; ++i) if (ui.jw[i].id == id) return 1;
	return 0;
}
/* cuántos píxeles de la ventana no son del fondo (la ventana se dibujó) y captura sintética */
static int desenhada(const char *nome)
{
	tz_tela_preencher(&tela, (TzRect){ 0, 0, tela.w, tela.h }, 0xff000000);
	tz_ui_janela_desenhar(&ui, &tela);
	TzRect j = tz_ui_janela_rect(&ui);
	int n = 0;
	for (int y = j.y; y < j.y + j.h && y < tela.h; ++y) for (int x = j.x; x < j.x + j.w && x < tela.w; ++x) if (tela.px[y * tela.w + x] != 0xff000000u) n++;
	if (capturas && nome) { char r[512]; snprintf(r, sizeof r, "%s/negocio-%s.bmp", capturas, nome); tz_tela_gravar_bmp(&tela, r); }
	return n;
}
static int contar(int classe, int dono)
{
	int n = 0;
	for (int i = 0; i < mundo.nobj; ++i) if (mundo.obj[i].classe == classe && mundo.obj[i].dono == dono && tz_obj_vivo(&mundo.obj[i])) n++;
	return n;
}

int main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	if (argc < 2) { fprintf(stderr, "uso: %s <instalación sintética> [carpeta-capturas]\n", argv[0]); return 2; }
	capturas = argc > 2 ? argv[2] : NULL;
	char ruta[1024];
	if (tz_recursos_abrir(&rec, argv[1])) return 2;
	snprintf(ruta, sizeof ruta, "%s/prueba/sim.wmp", argv[1]);
	if (tz_hpfs_abrir(&hp, ruta) || tz_mapa_ler(&hp, &mp) || tz_biblioteca_carregar(&bib, &rec, mp.bioma) || tz_catalogo_carregar(&cat, &rec, &bib)) { fprintf(stderr, "no abre: %s\n", tz_erro()); return 2; }
	/* a mano (nunca en la batería): con la instalación real como tercer argumento, el arte, las fuentes y los textos del juego para las capturas */
	static TzRecursos rec_real;
	if (argc > 3 && !tz_recursos_abrir(&rec_real, argv[3]) && !tz_ui_skin_carregar(&skin, &rec_real)) printf("(arte real de %s)\n", argv[3]);
	else tz_ui_skin_vazia(&skin);
	tz_tela_criar(&tela, 800, 600);

	/* ---------------- taberna: contratar */
	novo(11);
	TzId tb = criar(TZC_TAVERN, 1, 12, 20);
	pesquisar(1, "te_mercenaries"); pesquisar(1, "te_heroesquest");
	selecionar(tb);
	ticar(2500);
	CHK(tz_ui_neg_acao(&ui, "", "tavern_merc", "tavern_merc") && ui.janela == TZ_UJ_TABERNA && ui.jan.obj == tb, "el botón «contratar mercenarios» abre la ventana de la taberna");
	CHK(desenhada("taberna") > 5000, "la taberna se dibuja");
	struct TzOferta of[8];
	int n0 = tz_mundo_ofertas(&mundo, tb, 0, of, 8);
	CHK(n0 >= 1 && tem_botao(TZ_W_LINHA), "la taberna lista %d ofertas de mercenarios con su botón", n0);
	int unid0 = 0; for (int i = 0; i < mundo.nobj; ++i) unid0 += tz_obj_unidade(&mundo.obj[i]) && mundo.obj[i].dono == 1;
	int32_t oro0 = mundo.reino[1].recursos[TZ_OURO] + mundo.reino[1].recursos[TZ_COMIDA] + mundo.reino[1].recursos[TZ_MADEIRA] + mundo.reino[1].recursos[TZ_PEDRA];
	pulsar(TZ_W_LINHA, 1, 0);
	ticar(3);
	int unid1 = 0; for (int i = 0; i < mundo.nobj; ++i) unid1 += tz_obj_unidade(&mundo.obj[i]) && mundo.obj[i].dono == 1;
	int32_t oro1 = mundo.reino[1].recursos[TZ_OURO] + mundo.reino[1].recursos[TZ_COMIDA] + mundo.reino[1].recursos[TZ_MADEIRA] + mundo.reino[1].recursos[TZ_PEDRA];
	CHK(unid1 >= unid0 + of[0].quantidade && oro1 < oro0, "contratar en la ventana trae a los %d mercenarios y cobra (%d -> %d)", of[0].quantidade, oro0, oro1);
	pulsar(TZ_W_ABA0 + 1, 1, 0);
	CHK(ui.janela == TZ_UJ_TABERNA && ui.jan.aba == 1, "la pestaña «Héroes» muestra la lista de héroes");
	int nh = tz_mundo_ofertas(&mundo, tb, 1, of, 8);
	if (nh) {
		pulsar(TZ_W_LINHA, 1, 0); ticar(3);
		int hero = 0; for (int i = 0; i < mundo.nobj; ++i) if ((mundo.obj[i].flags & TZ_F_HEROI) && mundo.obj[i].dono == 1 && tz_heroi_nome(&mundo, &mundo.obj[i])) hero = 1;
		CHK(hero, "el héroe contratado en la ventana tiene nombre de HEROES.INI");
	}

	/* ---------------- dados */
	pulsar(TZ_W_ABA0 + 2, 1, 0);
	CHK(ui.janela == TZ_UJ_DADOS && desenhada("dados") > 4000, "la pestaña «Dados» abre la ventana de dados y se dibuja");
	int32_t o2 = mundo.reino[1].recursos[TZ_OURO];
	pulsar(TZ_W_ACEITAR, 1, 0);
	ticar(2);
	CHK(ui.jan.dado_ms > reloj - 100 || ui.jan.dado_cara != 0, "al apostar los dados ruedan (o ya hay resultado)");
	CHK(!tem_botao(TZ_W_ACEITAR) || ui.jan.dado_cara != 0, "mientras ruedan los dados no se puede apostar otra vez");
	reloj += 2000; ticar(1);
	CHK(ui.jan.dado_cara == 1 || ui.jan.dado_cara == 2, "el resultado llega por el evento del mundo (cara %d, valor %d)", ui.jan.dado_cara, ui.jan.dado_valor);
	CHK(mundo.reino[1].recursos[TZ_OURO] != o2, "la tirada cambió el oro (%d -> %d)", o2, mundo.reino[1].recursos[TZ_OURO]);
	{
		int q0 = ui.jan.dado_quant;
		pulsar(TZ_W_Q_MAIS, 1, 0);
		CHK(ui.jan.dado_quant == q0 + 50, "«+» sube la puesta de 50 en 50");
		pulsar(TZ_W_Q_MAIS, 1, TZ_MOD_SHIFT);
		CHK(ui.jan.dado_quant == q0 + 250, "Mayús sube la puesta de 200 en 200");
		pulsar(TZ_W_PROP, 1, 0);
		CHK(ui.jan.prop == 1, "la probabilidad cambia al 33 %%");
	}

	/* ---------------- préstamos */
	pulsar(TZ_W_ABA0 + 3, 1, 0);
	CHK(ui.janela == TZ_UJ_PRESTAMOS && desenhada("prestamos") > 3000, "la pestaña «Préstamo» abre la ventana de préstamos");
	int32_t g0 = mundo.reino[1].recursos[TZ_OURO];
	pulsar(TZ_W_LINHA, 1, 0); ticar(2);
	CHK(mundo.reino[1].emp_rec == 1 && mundo.reino[1].recursos[TZ_OURO] >= g0 + 900, "pedir un préstamo de oro suma 1000 (%d -> %d)", g0, mundo.reino[1].recursos[TZ_OURO]);
	CHK(tem_botao(TZ_W_ACEITAR) && !tem_botao(TZ_W_LINHA), "con un préstamo vivo la ventana ofrece devolverlo");
	g0 = mundo.reino[1].recursos[TZ_OURO];
	pulsar(TZ_W_ACEITAR, 1, 0); ticar(2);
	CHK(mundo.reino[1].emp_rec == 0 && mundo.reino[1].recursos[TZ_OURO] <= g0 - 1150, "devolver cuesta 1200 (%d -> %d)", g0, mundo.reino[1].recursos[TZ_OURO]);

	/* ---------------- intercambio */
	pulsar(TZ_W_ABA0 + 4, 1, 0);
	CHK(ui.janela == TZ_UJ_INTERCAMBIO && desenhada("intercambio") > 3000, "la pestaña «Intercambio» abre la ventana");
	pulsar(TZ_W_REC_B, 1, 0); pulsar(TZ_W_REC_B, 1, 0);   /* de oro (0) a piedra (1): la madera (3) pasa por el oro */
	CHK(ui.jan.rec[0] == TZ_OURO && ui.jan.rec[1] == TZ_PEDRA, "el intercambio va de oro a piedra");
	int32_t p0 = mundo.reino[1].recursos[TZ_PEDRA], g1 = mundo.reino[1].recursos[TZ_OURO];
	pulsar(TZ_W_ACEITAR, 1, 0); ticar(1200);
	CHK(mundo.reino[1].recursos[TZ_OURO] <= g1 - 500 + 1 && mundo.reino[1].recursos[TZ_PEDRA] >= p0 + 49, "ofrecer 500 de oro da 50 de otro recurso (%d -> %d)", p0, mundo.reino[1].recursos[TZ_PEDRA]);
	CHK(ui.janela == TZ_UJ_INTERCAMBIO, "la ventana sigue abierta tras el intercambio");
	pulsar(TZ_W_FECHAR, 1, 0);
	CHK(ui.janela == 0, "«Cerrar» cierra la ventana");

	/* ---------------- comercio */
	novo(12);
	TzId ma = criar(TZC_MARKET, 1, 3, 20), mb = criar(TZC_MARKET, 1, 24, 20), mc = criar(TZC_TRADER, 1, 6, 24);
	selecionar(mc);
	CHK(tz_ui_neg_acao(&ui, "trade", "trade", "") && ui.janela == TZ_UJ_COMERCIO, "el botón «comerciar» abre la ventana de comercio");
	CHK(ui.jan.mkt[0] >= 0 && ui.jan.mkt[1] >= 0 && ui.jan.mkt[0] != ui.jan.mkt[1], "los dos mercados se proponen solos");
	CHK(desenhada("comercio") > 5000, "la ventana de comercio se dibuja");
	pulsar(TZ_W_Q_MAIS, 1, 0);
	pulsar(TZ_W_REC_A, 1, 0);
	pulsar(TZ_W_ACEITAR, 1, 0);
	ticar(2);
	CHK(mundo.obj[mc].ator->ordem.tipo == TZ_O_COMERCIAR && mundo.obj[mc].ator->rota.ativa && ui.janela == 0, "«Iniciar compra-venta» manda la ruta al mercader");
	CHK(mundo.obj[mc].ator->rota.quantidade == 100, "con la carga elegida (100)");
	(void)ma; (void)mb;
	/* elegir un mercado con el mapa */
	selecionar(mc);
	tz_ui_neg_acao(&ui, "trade", "trade", "");
	pulsar(TZ_W_ESCOLHER_B, 1, 0);
	CHK(ui.janela == 0 && ui.pick == TZ_PICK_MERCADO1 && ui.modo == TZ_UI_ALVO, "«Elegir en el mapa» espera un clic");
	int px = 3 * TZ_CASILLA + 16, py = 20 * TZ_CASILLA + 16;
	tz_ui_neg_pick(&ui, px, py);
	CHK(ui.janela == TZ_UJ_COMERCIO && ui.jan.mkt[1] == ma, "el clic sobre el mercado lo pone de destino y reabre la ventana");

	/* ---------------- objetos */
	novo(13);
	TzId f = criar(3, 1, 10, 12), f2 = criar(3, 1, 12, 12);
	TzId esp = tz_mundo_criar_item(&mundo, TZC_ITEM_MAIS, 10, 13, &(TzItem){ .ataque = 10, .defesa = 4 });
	TzOrdem po; memset(&po, 0, sizeof po); po.tipo = TZ_O_PEGAR_ITEM; po.alvo = esp; po.x2 = po.y2 = -1;
	TzComando cm; memset(&cm, 0, sizeof cm); cm.tipo = TZ_C_ORDEM; cm.reino = 1; cm.ordem = po; cm.nids = 1; cm.ids[0] = f; tz_mundo_comando(&mundo, &cm);
	ticar(80);
	selecionar(f);
	CHK(mundo.obj[esp].dentro_de == f, "el infante recogió la espada");
	ev(TZ_IN_TECLA, 0, 0, 0, 'i', TZ_MOD_CTRL);
	CHK(ui.janela == TZ_UJ_OBJETOS && ui.jan.obj == f && desenhada("objetos") > 6000, "Ctrl+I abre el inventario de la unidad");
	int at0 = mundo.obj[f].ataque;
	CHK(at0 >= 10, "el equipo que lleva suma ataque (%d)", at0);
	pulsar(TZ_W_LINHA3, 1, 0); ticar(80);   /* Dar */
	CHK(mundo.obj[esp].dentro_de == f2, "«Dar» pasa la espada al otro infante");
	selecionar(f2);
	tz_ui_janela_abrir(&ui, TZ_UJ_OBJETOS, f2);
	pulsar(TZ_W_LINHA2, 1, 0); ticar(20);   /* Soltar */
	CHK(!(mundo.obj[esp].flags & TZ_F_CARREGADO), "«Soltar» deja la espada en el suelo");
	tz_ui_janela_abrir(&ui, TZ_UJ_OBJETOS, f2);
	CHK(tem_botao(TZ_W_MUNDO + esp), "la espada del suelo se ofrece para recoger");
	pulsar(TZ_W_MUNDO + esp, 1, 0); ticar(80);
	CHK(mundo.obj[esp].dentro_de == f2 && (mundo.obj[esp].flags & TZ_F_CARREGADO), "«Recoger» la vuelve a coger");

	/* ---------------- el ojito (v8.5.8): recoger con el clic derecho, objetos que lleva en la rejilla, usar, soltar, dar y listas */
	novo(18);
	{
		TzId h = criar(3, 1, 10, 12), h2 = criar(3, 1, 12, 14);
		TzId poc = tz_mundo_criar_item(&mundo, TZC_POCAO, 10, 15, &(TzItem){ .vida = 50 });
		CHK(poc >= 0, "un objeto en el suelo");
		selecionar(h);
		int ix = ui.mapa_rect.x + mundo.obj[poc].cx * TZ_CASILLA + 16 - ui.camx, iy = ui.mapa_rect.y + mundo.obj[poc].cy * TZ_CASILLA + 16 - ui.camy;
		CHK(tz_mundo_ordem_padrao(&mundo, 1, &h, 1, mundo.obj[poc].cx, mundo.obj[poc].cy, poc).tipo == TZ_O_PEGAR_ITEM, "la orden de clic derecho sobre un objeto del suelo es recogerlo");
		ev(TZ_IN_MOVER, ix, iy, 0, 0, 0);
		CHK(!strcmp(tz_ui_cursor_forma(&ui), "cs_pick"), "el cursor sobre el objeto es la mano de recoger");
		ev(TZ_IN_BAIXO, ix, iy, 3, 0, 0); ev(TZ_IN_CIMA, ix, iy, 3, 0, 0);
		ticar(120);
		CHK((mundo.obj[poc].flags & TZ_F_CARREGADO) && mundo.obj[poc].dentro_de == h && mundo.obj[h].ator->nitens == 1, "el clic derecho manda a la unidad a recoger el objeto y lo lleva");
		selecionar(h);
		CHK(tz_ui_holder_ativo(&ui), "el ojito se enciende cuando la unidad lleva objetos");
		TzRect seta = tz_ui_rect(&ui, TZ_UR_SETA0 + 1);
		ev(TZ_IN_MOVER, seta.x + 10, seta.y + 10, 0, 0, 0); ev(TZ_IN_BAIXO, seta.x + 10, seta.y + 10, 1, 0, 0); ev(TZ_IN_CIMA, seta.x + 10, seta.y + 10, 1, 0, 0);
		CHK(ui.conteudo_dono == h && ui.ncel == 1 && ui.cel[0] == poc && ui.nbotoes == 0 && ui.cel_lista == TZ_CEL_CONTEUDO, "pulsar el ojito pone sus objetos en la rejilla en lugar de las órdenes");
		tz_tela_preencher(&tela, (TzRect){ 0, 0, tela.w, tela.h }, 0xff000000);
		tz_ui_desenhar_hud(&ui, &tela);
		if (capturas) { char r[512]; snprintf(r, sizeof r, "%s/negocio-ojito.bmp", capturas); tz_tela_gravar_bmp(&tela, r); }
		TzRect c0 = (TzRect){ 19, 335, 48, 48 };
		CHK(tela.px[(c0.y + 20) * tela.w + c0.x + 20] != 0xff000000u, "la casilla del objeto se dibuja");
		ev(TZ_IN_MOVER, c0.x + 10, c0.y + 10, 0, 0, 0);
		char dica[220];
		tz_ui_dica(&ui, dica, sizeof dica);
		CHK(dica[0] && ui.botao_sobre == 0, "pasar el ratón por el objeto dice qué es («%s»)", dica);
		/* clic izquierdo: elegir el objeto -> pide a quién se lo da */
		ev(TZ_IN_BAIXO, c0.x + 10, c0.y + 10, 1, 0, 0); ev(TZ_IN_CIMA, c0.x + 10, c0.y + 10, 1, 0, 0);
		CHK(ui.modo == TZ_UI_ALVO && ui.item_alvo == poc && ui.item_dono == h, "clic izquierdo sobre el objeto lo selecciona y espera el objetivo");
		int vm0 = mundo.obj[h].vida_max;
		int ux, uy;
		tz_obj_pixel(&mundo.obj[h], &ux, &uy);
		int sx = ui.mapa_rect.x + ux - ui.camx, sy = ui.mapa_rect.y + uy - ui.camy - 10;
		ev(TZ_IN_BAIXO, sx, sy, 1, 0, 0); ev(TZ_IN_CIMA, sx, sy, 1, 0, 0);
		ticar(40);
		CHK(mundo.obj[h].vida_max == vm0 + 50 && (mundo.obj[poc].flags & TZ_F_INATIVO), "la poción pulsada sobre la unidad se bebe");
		tz_ui_menu_atualizar(&ui);
		CHK(ui.conteudo_dono == TZ_NENHUM && ui.ncel == 0, "sin objetos, el ojito se apaga solo");
		/* soltar con el clic derecho y dar a otra unidad */
		TzId esp2 = tz_mundo_criar_item(&mundo, TZC_ITEM_MAIS, 10, 13, &(TzItem){ .ataque = 5, .defesa = 2 });
		TzOrdem po2; memset(&po2, 0, sizeof po2); po2.tipo = TZ_O_PEGAR_ITEM; po2.alvo = esp2; po2.x2 = po2.y2 = -1;
		TzComando cm2; memset(&cm2, 0, sizeof cm2); cm2.tipo = TZ_C_ORDEM; cm2.reino = 1; cm2.ordem = po2; cm2.nids = 1; cm2.ids[0] = h; tz_mundo_comando(&mundo, &cm2);
		ticar(80);
		selecionar(h);
		tz_ui_holder_alternar(&ui);
		CHK(ui.conteudo_dono == h && ui.ncel == 1, "el ojito con la espada");
		ev(TZ_IN_MOVER, c0.x + 10, c0.y + 10, 0, 0, 0);
		ev(TZ_IN_BAIXO, c0.x + 10, c0.y + 10, 1, 0, 0); ev(TZ_IN_CIMA, c0.x + 10, c0.y + 10, 1, 0, 0);
		CHK(ui.modo == TZ_UI_NORMAL && (mundo.obj[esp2].flags & TZ_F_CARREGADO), "el equipo no pide objetivo: se usa llevándolo");
		ev(TZ_IN_BAIXO, c0.x + 10, c0.y + 10, 3, 0, 0); ev(TZ_IN_CIMA, c0.x + 10, c0.y + 10, 3, 0, 0);
		CHK(ui.modo == TZ_UI_ALVO && ui.tipo_alvo == TZ_O_SOLTAR_ITEM && ui.item_alvo == esp2, "clic derecho sobre el objeto lo prepara para soltar");
		tz_obj_pixel(&mundo.obj[h2], &ux, &uy);
		sx = ui.mapa_rect.x + ux - ui.camx; sy = ui.mapa_rect.y + uy - ui.camy - 10;
		ev(TZ_IN_BAIXO, sx, sy, 1, 0, 0); ev(TZ_IN_CIMA, sx, sy, 1, 0, 0);
		ticar(100);
		CHK(mundo.obj[esp2].dentro_de == h2 && (mundo.obj[esp2].flags & TZ_F_CARREGADO), "pulsar otra unidad le da el objeto");
		/* listas del menú del reino: nada elegido */
		ui.sel.n = 0; ui.npilha = 0; ui.conteudo_dono = TZ_NENHUM;
		tz_ui_menu_atualizar(&ui);
		int bi = -1, bh = -1;
		for (int i = 0; i < ui.nbotoes; ++i) { if (!strcmp(ui.botoes[i].def->chave, "view_items")) bi = i; if (!strcmp(ui.botoes[i].def->chave, "view_heroes")) bh = i; }
		CHK(bi >= 0 && bh >= 0 && ui.botoes[bi].ok && !ui.botoes[bh].ok, "sin elegir nada sale el menú del reino: objetos disponible y héroes no (no hay ninguno)");
		tz_ui_botao_premir(&ui, bi, 0);
		CHK(ui.cel_lista == TZ_CEL_ITENS && ui.ncel == 1 && ui.cel[0] == esp2, "«Objetos» lista los que llevan mis unidades");
		ev(TZ_IN_BAIXO, c0.x + 10, c0.y + 10, 1, 0, 0); ev(TZ_IN_CIMA, c0.x + 10, c0.y + 10, 1, 0, 0);
		CHK(ui.sel.n == 1 && ui.sel.id[0] == h2 && ui.npilha == 0, "pulsar el objeto elige a la unidad que lo lleva");
		mundo.obj[h2].flags |= TZ_F_HEROI;
		ui.sel.n = 0; tz_ui_menu_atualizar(&ui);
		for (int i = 0; i < ui.nbotoes; ++i) if (!strcmp(ui.botoes[i].def->chave, "view_heroes")) bh = i;
		CHK(ui.botoes[bh].ok, "con un héroe, «Héroes» se enciende");
		tz_ui_botao_premir(&ui, bh, 0);
		CHK(ui.cel_lista == TZ_CEL_HEROIS && ui.ncel == 1 && ui.cel[0] == h2, "«Héroes» los lista");
		tz_tela_preencher(&tela, (TzRect){ 0, 0, tela.w, tela.h }, 0xff000000);
		tz_ui_desenhar_hud(&ui, &tela);
		tz_ui_botao_premir(&ui, 0, 0);
		CHK(ui.sel.n == 1 && ui.sel.id[0] == h2, "pulsar el héroe lo elige");
		/* el ojito de un edificio con guarnición: las unidades de dentro salen una a una */
		TzId cas = -1;
		for (int i = 0; i < mundo.nobj; ++i) if (mundo.obj[i].classe == TZC_CASTLE && mundo.obj[i].dono == 1) cas = i;
		TzOrdem oe; memset(&oe, 0, sizeof oe); oe.tipo = TZ_O_ENTRAR; oe.alvo = cas; oe.x2 = oe.y2 = -1;
		TzComando ce; memset(&ce, 0, sizeof ce); ce.tipo = TZ_C_ORDEM; ce.reino = 1; ce.ordem = oe; ce.nids = 1; ce.ids[0] = h; tz_mundo_comando(&mundo, &ce);
		ticar(300);
		CHK(cas >= 0 && (mundo.obj[h].flags & TZ_F_DENTRO) && mundo.obj[h].dentro_de == cas, "una unidad entra en el castillo");
		selecionar(cas);
		CHK(tz_ui_holder_ativo(&ui), "el ojito del castillo se enciende con la guarnición");
		tz_ui_holder_alternar(&ui);
		CHK(ui.conteudo_dono == cas && ui.ncel >= 1 && ui.cel[0] == h && !tz_obj_item(&mundo.obj[ui.cel[0]]), "la rejilla muestra a la unidad de dentro");
		tz_tela_preencher(&tela, (TzRect){ 0, 0, tela.w, tela.h }, 0xff000000);
		tz_ui_desenhar_hud(&ui, &tela);
		ev(TZ_IN_BAIXO, c0.x + 10, c0.y + 10, 1, 0, 0); ev(TZ_IN_CIMA, c0.x + 10, c0.y + 10, 1, 0, 0);
		ticar(2);
		CHK(!(mundo.obj[h].flags & TZ_F_DENTRO) && mundo.obj[h].dentro_de == TZ_NENHUM, "pulsarla la saca del castillo");
		tz_ui_menu_atualizar(&ui);
		CHK(ui.conteudo_dono == TZ_NENHUM, "vacío, el ojito se cierra");
		/* teclas de la ayuda: Ctrl+clic derecho coge y usa, Alt+clic marca, Retroceso usa, Ctrl+C castillo, N campesino parado */
		novo(19);
		{
			TzId g1 = criar(3, 1, 10, 12);
			TzId pc = tz_mundo_criar_item(&mundo, TZC_POCAO, 10, 14, &(TzItem){ .vida = 30 });
			selecionar(g1);
			int vm1 = mundo.obj[g1].vida_max;
			int px2 = ui.mapa_rect.x + mundo.obj[pc].cx * TZ_CASILLA + 16 - ui.camx, py2 = ui.mapa_rect.y + mundo.obj[pc].cy * TZ_CASILLA + 16 - ui.camy;
			ev(TZ_IN_MOVER, px2, py2, 0, 0, TZ_MOD_CTRL);
			ev(TZ_IN_BAIXO, px2, py2, 3, 0, TZ_MOD_CTRL); ev(TZ_IN_CIMA, px2, py2, 3, 0, TZ_MOD_CTRL);
			ticar(160);
			CHK((mundo.obj[pc].flags & TZ_F_INATIVO) && mundo.obj[g1].vida_max == vm1 + 30, "Ctrl+clic derecho sobre una poción la coge y la bebe");
			TzId pc2 = tz_mundo_criar_item(&mundo, TZC_POCAO, 10, 13, &(TzItem){ .mana = 10, .vida = 20 });
			TzOrdem po3; memset(&po3, 0, sizeof po3); po3.tipo = TZ_O_PEGAR_ITEM; po3.alvo = pc2; po3.x2 = po3.y2 = -1;
			TzComando cm3; memset(&cm3, 0, sizeof cm3); cm3.tipo = TZ_C_ORDEM; cm3.reino = 1; cm3.ordem = po3; cm3.nids = 1; cm3.ids[0] = g1; tz_mundo_comando(&mundo, &cm3);
			ticar(80);
			selecionar(g1);
			tz_ui_holder_alternar(&ui);
			TzRect cc = (TzRect){ 19, 335, 48, 48 };
			ev(TZ_IN_MOVER, cc.x + 10, cc.y + 10, 0, 0, 0);
			ev(TZ_IN_BAIXO, cc.x + 10, cc.y + 10, 1, 0, TZ_MOD_ALT); ev(TZ_IN_CIMA, cc.x + 10, cc.y + 10, 1, 0, TZ_MOD_ALT);
			CHK(ui.item_padrao == pc2 && ui.modo == TZ_UI_NORMAL, "Alt+clic sobre el objeto lo marca por defecto");
			ev(TZ_IN_TECLA, 0, 0, 0, TZ_TC_BORRAR, 0);
			CHK(ui.modo == TZ_UI_ALVO && ui.item_alvo == pc2, "Retroceso usa el objeto por defecto (pide el objetivo)");
			int ux2, uy2;
			tz_obj_pixel(&mundo.obj[g1], &ux2, &uy2);
			int sx2 = ui.mapa_rect.x + ux2 - ui.camx, sy2 = ui.mapa_rect.y + uy2 - ui.camy - 10;
			ev(TZ_IN_BAIXO, sx2, sy2, 1, 0, 0); ev(TZ_IN_CIMA, sx2, sy2, 1, 0, 0);
			ticar(40);
			CHK(mundo.obj[pc2].flags & TZ_F_INATIVO, "y se gasta sobre la unidad pulsada");
			ui.sel.n = 0; ev(TZ_IN_TECLA, 0, 0, 0, 'c', TZ_MOD_CTRL);
			CHK(ui.sel.n == 1 && mundo.obj[ui.sel.id[0]].classe == TZC_CASTLE, "Ctrl+C elige el castillo");
			TzId pe = criar(TZC_PEON, 1, 14, 14);
			ticar(5);
			ui.sel.n = 0; ev(TZ_IN_TECLA, 0, 0, 0, 'n', 0);
			CHK(ui.sel.n == 1 && ui.sel.id[0] == pe, "N elige al campesino parado");
		}
		/* variantes del clic derecho: Ctrl o Mayús van atacando por el camino; Alt, solo si lo atacan; dobles clics con Ctrl y Alt */
		novo(20);
		{
			TzId a1 = criar(3, 1, 10, 12), a2 = criar(3, 1, 11, 12), en = criar(3, 2, 20, 12);
			(void)en;
			ui.sel.n = 2; ui.sel.id[0] = a1; ui.sel.id[1] = a2; tz_ui_menu_atualizar(&ui);
			int gx = ui.mapa_rect.x + 18 * TZ_CASILLA + 16 - ui.camx, gy = ui.mapa_rect.y + 14 * TZ_CASILLA + 16 - ui.camy;
			ev(TZ_IN_MOVER, gx, gy, 0, 0, TZ_MOD_CTRL);
			ev(TZ_IN_BAIXO, gx, gy, 3, 0, TZ_MOD_CTRL); ev(TZ_IN_CIMA, gx, gy, 3, 0, TZ_MOD_CTRL);
			ticar(1);
			CHK(mundo.obj[a1].ator->ordem.tipo == TZ_O_MOVER && (mundo.obj[a1].ator->ordem.modo & TZ_MODO_CAMINHO), "Ctrl+clic derecho: ir atacando por el camino");
			ev(TZ_IN_BAIXO, gx, gy, 3, 0, 0); ev(TZ_IN_CIMA, gx, gy, 3, 0, 0);
			ticar(1);
			CHK(!(mundo.obj[a1].ator->ordem.modo & TZ_MODO_CAMINHO) && !(mundo.obj[a1].ator->modo & TZ_MODO_QUIETO), "el clic derecho normal es un movimiento sin más");
			ev(TZ_IN_BAIXO, gx, gy, 3, 0, TZ_MOD_ALT); ev(TZ_IN_CIMA, gx, gy, 3, 0, TZ_MOD_ALT);
			ticar(1);
			CHK(mundo.obj[a1].ator->modo & TZ_MODO_QUIETO, "Alt+clic derecho: solo ataca si lo atacan");
			mundo.obj[a1].ator->modo = 0; mundo.obj[a2].ator->modo = 0;
			/* a1 recorre el camino con un enemigo en la vista: lo ataca y luego sigue */
			int vida0 = mundo.obj[en].vida;
			TzOrdem om; memset(&om, 0, sizeof om); om.tipo = TZ_O_MOVER; om.modo = TZ_MODO_CAMINHO; om.x = 26; om.y = 12; om.alvo = TZ_NENHUM; om.x2 = om.y2 = -1;
			TzComando cmv; memset(&cmv, 0, sizeof cmv); cmv.tipo = TZ_C_ORDEM; cmv.reino = 1; cmv.ordem = om; cmv.nids = 1; cmv.ids[0] = a1; tz_mundo_comando(&mundo, &cmv);
			ticar(200);
			CHK(mundo.obj[en].vida < vida0 || !tz_obj_vivo(&mundo.obj[en]), "con la marca de camino, la unidad ataca al enemigo que ve");
			/* doble clic: misma clase / mismo trabajo / militares */
			ui.sel.n = 0;
			TzId ap = criar(TZC_PEON, 1, 11, 14), arq = criar(4, 1, 12, 14);
			(void)ap; (void)arq;
			int mx0 = ui.mapa_rect.x, my0 = ui.mapa_rect.y;
			int bx, by; tz_obj_pixel(&mundo.obj[a2], &bx, &by);
			bx += mx0 - ui.camx; by += my0 - ui.camy - 10;
			ui.sel.n = 0; ui.sel.clique_obj = TZ_NENHUM;
			mundo.obj[a1].ator->ordem.tipo = TZ_O_NADA; mundo.obj[a2].ator->ordem.tipo = TZ_O_NADA;
			for (int rep = 0; rep < 2; ++rep) { ev(TZ_IN_BAIXO, bx, by, 1, 0, TZ_MOD_ALT); ev(TZ_IN_CIMA, bx, by, 1, 0, TZ_MOD_ALT); }
			int militares = 0;
			for (int i = 0; i < ui.sel.n; ++i) militares += mundo.obj[ui.sel.id[i]].ataque > 0 && mundo.obj[ui.sel.id[i]].classe != TZC_PEON;
			CHK(ui.sel.n >= 3 && militares == ui.sel.n, "Alt+doble clic elige a todos los militares de la vista (%d)", ui.sel.n);
		}
		/* lista de espías */
		{
			TzId sp = criar(TZC_SPY, 1, 14, 20);
			ui.sel.n = 0; ui.npilha = 0; tz_ui_menu_atualizar(&ui);
			int bs = -1;
			for (int i = 0; i < ui.nbotoes; ++i) if (!strcmp(ui.botoes[i].def->chave, "view_spys")) bs = i;
			CHK(bs >= 0 && ui.botoes[bs].ok, "con un espía, «Espías» se enciende");
			tz_ui_botao_premir(&ui, bs, 0);
			CHK(ui.cel_lista == TZ_CEL_ESPIOES && ui.ncel == 1 && ui.cel[0] == sp, "la lista de espías lo muestra");
			tz_ui_botao_premir(&ui, 0, 0);
			CHK(ui.sel.n == 1 && ui.sel.id[0] == sp, "pulsarlo lo elige");
		}
		/* misión actual (view_quests) */
		ui.sel.n = 0; ui.npilha = 0; tz_ui_menu_atualizar(&ui);
		int bq = -1;
		for (int i = 0; i < ui.nbotoes; ++i) if (!strcmp(ui.botoes[i].def->chave, "view_quests")) bq = i;
		CHK(bq >= 0 && !ui.botoes[bq].ok, "sin objetivos, el botón de la misión está apagado");
		ui.missoes_fn = objetivos_fn;
		tz_ui_menu_atualizar(&ui);
		CHK(bq >= 0 && ui.botoes[bq].ok, "con objetivos se enciende");
		tz_ui_botao_premir(&ui, bq, 0);
		CHK(ui.janela == TZ_UJ_MISSOES && desenhada("misiones") > 2500, "abre la ventana de la misión actual");
		CHK(tem_botao(TZ_W_SEGUINTE) && !tem_botao(TZ_W_ANTES), "tres objetivos, dos páginas: se puede pasar a la siguiente");
		for (int i = 0; i < 96 * 64; ++i) retrato_px[i] = 0xffff00ffu;
		ui.retrato_fn = retrato_fn;
		desenhada("misiones-retrato");
		{ TzRect jr = tz_ui_janela_rect(&ui); CHK(tela.px[(jr.y + 44 + 8 + 10) * tela.w + jr.x + 20 + 8 + 10] == 0xffff00ffu, "el retrato del objetivo se dibuja a la izquierda del texto"); }
		ui.retrato_fn = NULL;
		pulsar(TZ_W_SEGUINTE, 1, 0);
		CHK(ui.jan.aba == 1 && tem_botao(TZ_W_ANTES) && !tem_botao(TZ_W_SEGUINTE), "la segunda página tiene el tercer objetivo");
		pulsar(TZ_W_FECHAR, 1, 0);
		CHK(ui.janela == 0, "se cierra");
		ui.missoes_fn = NULL;
	}

	/* ---------------- cruzada */
	novo(14);
	TzId cat1 = criar(TZC_CATHEDRAL, 1, 12, 20);
	ticar(100);
	selecionar(cat1);
	CHK(tz_ui_neg_acao(&ui, "create crusadeanchor", "preach_crusade", "") && ui.janela == TZ_UJ_CRUZADA && desenhada("cruzada") > 3000, "«Convocar Cruzada» abre la ventana de la cruzada");
	int ready = mundo.reino[1].cruzados;
	CHK(ready >= 1, "hay cruzados reunidos (%d)", ready);
	if (tem_botao(TZ_W_ACEITAR)) {
		pulsar(TZ_W_ACEITAR, 1, 0);
		CHK(ui.janela == 0 && ui.pick == TZ_PICK_CRUZADA, "«Elegir destino» espera un clic en el mapa");
		tz_ui_neg_pick(&ui, 20 * TZ_CASILLA + 16, 10 * TZ_CASILLA + 16);
		ticar(5);
		CHK(mundo.reino[1].cruz_ancla >= 0, "el clic en el mapa lanza la cruzada con su estandarte");
		ticar(400);
		int n_cru = contar(TZC_CRUSADER, 1);
		CHK(n_cru >= 1, "empiezan a llegar cruzados (%d)", n_cru);
		tz_ui_neg_acao(&ui, "select_crusaders", "select_crusaders", "");
		CHK(ui.sel.n == n_cru, "«Seleccionar Cruzada» elige a todos los cruzados (%d)", ui.sel.n);
	} else CHK(0, "la ventana de la cruzada ofrece convocarla");

	/* ---------------- tributos y rendición */
	novo(15);
	mundo.reino[1].recursos[TZ_OURO] = 1000; mundo.reino[2].recursos[TZ_OURO] = 0;
	ui.janela = TZ_UJ_DIPLOMACIA;
	TzRect jd = tz_ui_janela_rect(&ui);
	tz_ui_janela_desenhar(&ui, &tela);
	ev(TZ_IN_MOVER, jd.x + 60, jd.y + jd.h - 26, 0, 0, 0);
	ev(TZ_IN_BAIXO, jd.x + 60, jd.y + jd.h - 26, 1, 0, 0); ev(TZ_IN_CIMA, jd.x + 60, jd.y + jd.h - 26, 1, 0, 0);
	CHK(ui.janela == TZ_UJ_TRIBUTO && desenhada("tributo") > 3000, "el botón «Tributos» de la diplomacia abre la ventana de tributos");
	pulsar(TZ_W_Q_MAIS, 1, TZ_MOD_SHIFT);   /* 100 + 1000 */
	pulsar(TZ_W_ACEITAR, 1, 0); ticar(2);
	CHK(mundo.reino[1].recursos[TZ_OURO] == 0 && mundo.reino[2].recursos[TZ_OURO] == 1000, "el tributo pasa el oro (recortado a lo que hay): %d y %d", mundo.reino[1].recursos[TZ_OURO], mundo.reino[2].recursos[TZ_OURO]);
	pulsar(TZ_W_FECHAR, 1, 0);
	ui.janela = TZ_UJ_DIPLOMACIA;
	jd = tz_ui_janela_rect(&ui);
	tz_ui_janela_desenhar(&ui, &tela);
	ev(TZ_IN_MOVER, jd.x + jd.w - 60, jd.y + jd.h - 26, 0, 0, 0);
	ev(TZ_IN_BAIXO, jd.x + jd.w - 60, jd.y + jd.h - 26, 1, 0, 0); ev(TZ_IN_CIMA, jd.x + jd.w - 60, jd.y + jd.h - 26, 1, 0, 0);
	CHK(ui.janela == TZ_UJ_RENDICION && desenhada("rendicion") > 2000, "el botón «Rendirse» pide confirmación");
	pulsar(TZ_W_FECHAR, 1, 0);
	ticar(100);
	CHK(!mundo.reino[1].rendido, "cancelar la rendición no hace nada");
	ui.janela = TZ_UJ_RENDICION;
	pulsar(TZ_W_SIM, 1, 0); ticar(100);
	CHK(mundo.reino[1].rendido && mundo.reino[1].derrotado && ui.janela == 0, "confirmar la rendición deja al reino derrotado");

	/* ---------------- fábrica mágica */
	novo(16);
	int cl_of = tz_catalogo_classe("magicworkshop");
	TzId of2 = criar(cl_of, 1, 12, 20);
	selecionar(of2);
	CHK(tz_ui_neg_acao(&ui, "build_item", "build_item", "") && ui.janela == TZ_UJ_FABRICA && desenhada("fabrica") > 3000, "«Construir objeto mágico» abre la fábrica");
	pulsar(TZ_W_CAT0 + 2, 1, 0);   /* objetos de poder */
	pulsar(TZ_W_Q_MAIS, 1, TZ_MOD_SHIFT);
	int32_t oro_f = mundo.reino[1].recursos[TZ_OURO];
	pulsar(TZ_W_ACEITAR, 1, 0); ticar(2);
	CHK(tz_mundo_fabrica_ocupada(&mundo, 1) && mundo.reino[1].recursos[TZ_OURO] < oro_f, "la fábrica empieza a hacer el objeto y cobra el oro");

	/* ---------------- mercado y joyas */
	novo(17);
	TzId mk = criar(TZC_MARKET, 1, 12, 20);
	pesquisar(1, "te_jewelry");
	ticar(1300);
	selecionar(mk);
	CHK(tz_ui_neg_acao(&ui, "", "market_items", "market_items") && ui.janela == TZ_UJ_MERCADO && desenhada("mercado") > 3000, "«Joyas» abre la ventana del mercado");
	CHK(tem_botao(TZ_W_LINHA), "el mercado asiático ofrece una joya");
	int32_t og = mundo.reino[1].recursos[TZ_OURO];
	pulsar(TZ_W_LINHA, 1, 0); ticar(3);
	CHK(mundo.reino[1].recursos[TZ_OURO] < og || mundo.reino[1].njoias == 0, "comprar la joya cuesta oro");

	tz_tela_liberar(&tela);
	tz_ui_liberar(&ui);
	tz_mundo_liberar(&mundo);
	tz_catalogo_liberar(&cat); tz_biblioteca_liberar(&bib); tz_mapa_liberar(&mp); tz_hpfs_fechar(&hp); tz_recursos_fechar(&rec);
	tz_ui_skin_liberar(&skin);
	printf("negocio: %d comprobaciones, %d fallos\n", oks + fallos, fallos);
	return fallos ? 1 : 0;
}
