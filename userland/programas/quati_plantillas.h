// SPDX-License-Identifier: GPL-3.0-or-later
/* quati_plantillas.h - las plantillas de Quati (D496): folleto, tríptico, cartel, tarjeta de visita (y varias por hoja), boletín, diploma,
 * calendario y etiquetas. Cada una es una función que rellena el documento con cuadros; todo el contenido es sintético. */
#ifndef QUATI_PLANTILLAS_H
#define QUATI_PLANTILLAS_H

static const char *const PLANTILLAS[] = { "folleto", "triptico", "cartel", "tarjeta", "tarjetas", "boletin", "diploma", "calendario", "etiquetas" };
#define PLANTILLAS_N 9
static const char *const PLANTILLAS_NOMBRE[PLANTILLAS_N] = {
    N_("Folleto"), N_("Tríptico"), N_("Cartel"), N_("Tarjeta de visita"), N_("Tarjetas (10 por hoja)"), N_("Boletín"), N_("Diploma"), N_("Calendario"), N_("Etiquetas (24 por hoja)")
};

static const char *LOREM =
    "La huerta comunitaria abre sus puertas cada sábado por la mañana. Quien quiera puede acercarse a plantar, regar o simplemente "
    "conocer a los vecinos. Hay herramientas para todos, semillas de temporada y un rincón con sombra para descansar.\n"
    "Este mes empezamos con las lechugas, las acelgas y los rabanitos. Si tienes semillas en casa, tráelas: el intercambio es parte "
    "de la fiesta. Los niños pueden sembrar su propia maceta y llevársela a casa al terminar la jornada.\n"
    "La asociación se sostiene con el trabajo de sus socios y las aportaciones voluntarias. Cada euro se destina a tierra, agua y "
    "material. Las cuentas están a disposición de quien las quiera ver en el local de la asociación.";

/* ---- ayudas para construir ---- */
static int t_estilo(int tam, uint32_t col, int est)
{
    estilo_t e = est_defecto();
    e.tam = tam; e.color = col & 0xFFFFFF; e.est = (uint8_t)est;
    return est_buscar(&e);
}
/* Cuadro de texto con un solo estilo. */
static cuadro_t *t_texto(pagina_t *p, int x, int y, int l, int a, const char *txt, int tam, uint32_t col, int est, int alin)
{
    cuadro_t *c = pag_nuevo_cuadro(p);
    if (!c) return NULL;
    int h = his_nueva(txt);
    if (h < 0) { p->n--; return NULL; }
    int st = t_estilo(tam, col, est);
    memset(D.his[h].s, st, (size_t)D.his[h].n);
    D.his[h].alin = alin;
    c->tipo = Q_TEXTO; c->x = x; c->y = y; c->l = l; c->a = a; c->his = h;
    return c;
}
static cuadro_t *t_forma(pagina_t *p, int sub, int x, int y, int l, int a, uint32_t rel, uint32_t lin, int grosor)
{
    cuadro_t *c = pag_nuevo_cuadro(p);
    if (!c) return NULL;
    c->tipo = Q_FORMA; c->sub = sub; c->x = x; c->y = y; c->l = l; c->a = a; c->relleno = rel; c->linea = lin; c->grosor = grosor;
    return c;
}
static cuadro_t *t_linea(pagina_t *p, int x, int y, int l, int a, uint32_t col, int grosor)
{
    cuadro_t *c = pag_nuevo_cuadro(p);
    if (!c) return NULL;
    c->tipo = Q_LINEA; c->x = x; c->y = y; c->l = l; c->a = a; c->linea = col; c->grosor = grosor;
    return c;
}
/* Deja el cuadro con la proporción natural del WordArt, centrado en el hueco que tenía. */
static void wordart_ajustar(cuadro_t *c)
{
    int lt, at;
    wordart_tamanho_natural(c->wtxt, c->west, c->wfam, c->wsty, 40, &lt, &at);
    int ld = tw_dmm(lt), ad = tw_dmm(at);
    if (ld < 1 || ad < 1) return;
    if ((long long)c->l * ad > (long long)c->a * ld) { int nl = (int)((long long)c->a * ld / ad); c->x += (c->l - nl) / 2; c->l = nl; }
    else { int na = (int)((long long)c->l * ad / ld); c->y += (c->a - na) / 2; c->a = na; }
}
static cuadro_t *t_wordart(pagina_t *p, int x, int y, int l, int a, const char *txt, int estilo)
{
    cuadro_t *c = pag_nuevo_cuadro(p);
    if (!c) return NULL;
    c->tipo = Q_WORDART; c->x = x; c->y = y; c->l = l; c->a = a; c->west = estilo;
    copia_texto(c->wtxt, txt, sizeof c->wtxt);
    wordart_padrao(estilo, &c->wfam, &c->wsty);
    wordart_ajustar(c);
    return c;
}
static cuadro_t *t_tabla(pagina_t *p, int x, int y, int l, int a, int nf, int nc, const char *celdas, int tam)
{
    cuadro_t *c = pag_nuevo_cuadro(p);
    if (!c) return NULL;
    c->tipo = Q_TABLA; c->x = x; c->y = y; c->l = l; c->a = a; c->nf = nf; c->nc = nc; c->tam = tam;
    copia_texto(c->celdas, celdas, sizeof c->celdas);
    return c;
}
static pagina_t *t_pagina(const char *nombre)
{
    if (D.npag >= MAXP || !pag_iniciar(&D.pag[D.npag], nombre)) return NULL;
    return &D.pag[D.npag++];
}
static void t_guias(int *v, int nv, int *h, int nh)
{
    for (int i = 0; i < nv && D.ngv < MAXGUIA; i++) D.gv[D.ngv++] = v[i];
    for (int i = 0; i < nh && D.ngh < MAXGUIA; i++) D.gh[D.ngh++] = h[i];
}

#define AZUL 0xFF1F4E79u
#define VERDE 0xFF2E7D4Bu
#define GRIS 0xFF555555u
#define CLARO 0xFFEAF2F8u

static void pl_folleto(void)
{
    doc_nuevo_con(0, false, 150);
    copia_texto(D.titulo, "Folleto: huerta comunitaria", sizeof D.titulo);
    pagina_t *p = &D.pag[0];
    copia_texto(p->nombre, "Portada", sizeof p->nombre);
    t_forma(p, F_RECT, 0, 0, 2100, 700, VERDE, 0, 0);
    t_wordart(p, 150, 120, 1800, 460, "Huerta viva", 3);
    t_texto(p, 150, 760, 1800, 160, "Un espacio para sembrar y aprender", 20, VERDE, 1, AL_CEN);
    t_forma(p, F_REDOND, 150, 1000, 1800, 900, 0xFFE3F2E1, VERDE, 10);
    t_texto(p, 150, 1000, 1800, 900, "Aquí va una fotografía de la huerta", 14, GRIS, 2, AL_CEN);
    cuadro_t *c = t_texto(p, 150, 1960, 1800, 800, LOREM, 12, 0x000000, 0, AL_JUST);
    c->cols = 2; c->canal = 60;
    t_texto(p, 150, 2780, 1800, 100, "Calle del Olivo 12 · sabados de 10 a 13 h", 11, GRIS, 1, AL_CEN);
    pagina_t *q = t_pagina("Actividades");
    t_texto(q, 150, 150, 1800, 200, "Actividades del mes", 26, VERDE, 1, AL_IZQ);
    t_tabla(q, 150, 420, 1800, 700, 5, 3,
            "Día\tActividad\tHora\n4 sábado\tSiembra de primavera\t10:00\n11 sábado\tTaller de compost\t11:00\n18 sábado\tIntercambio de semillas\t10:30\n25 sábado\tFiesta de la cosecha\t12:00", 12);
    t_texto(q, 150, 1250, 1800, 1000, "Cómo participar\nBasta con venir. No hace falta experiencia ni material: ponemos las herramientas. "
            "Si quieres hacerte socio, pídenos el formulario en la mesa de entrada.", 13, 0x000000, 0, AL_IZQ);
    t_forma(q, F_ESTRELLA, 1500, 2200, 400, 400, 0xFFFFD54F, 0xFFB8860B, 15);
}

static void pl_triptico(void)
{
    doc_nuevo_con(0, true, 100);
    copia_texto(D.titulo, "Tríptico informativo", sizeof D.titulo);
    int gv[2] = { 990, 1980 };
    t_guias(gv, 2, NULL, 0);
    pagina_t *p = &D.pag[0];
    copia_texto(p->nombre, "Exterior", sizeof p->nombre);
    t_texto(p, 100, 150, 790, 1700, "Quién somos\nUna asociación de vecinos que cuida un huerto compartido desde hace diez años.", 14, 0x000000, 0, AL_IZQ);
    t_texto(p, 1090, 150, 790, 1700, "Contacto\nCalle del Olivo 12\ninfo@ejemplo.org\n600 000 000", 14, 0x000000, 0, AL_IZQ);
    t_forma(p, F_RECT, 2080, 0, 890, 2100, AZUL, 0, 0);
    t_wordart(p, 2130, 700, 790, 400, "Huerta", 5);
    t_texto(p, 2130, 1200, 790, 400, "Información para nuevos socios", 18, 0xFFFFFF, 1, AL_CEN);
    pagina_t *q = t_pagina("Interior");
    t_texto(q, 100, 150, 790, 1800, "Qué hacemos\nCultivamos hortalizas de temporada, organizamos talleres y repartimos la cosecha entre los socios.", 14, 0x000000, 0, AL_IZQ);
    t_texto(q, 1090, 150, 790, 1800, "Cuándo\nSábados de 10 a 13 h.\nEn verano también los martes por la tarde.", 14, 0x000000, 0, AL_IZQ);
    t_texto(q, 2080, 150, 790, 1800, "Cuota\nUna aportación anual de veinte euros que cubre agua y material.", 14, 0x000000, 0, AL_IZQ);
    t_linea(q, 990, 100, 0, 1900, 0xFFAAAAAA, 5);
    t_linea(q, 1980, 100, 0, 1900, 0xFFAAAAAA, 5);
}

static void pl_cartel(void)
{
    doc_nuevo_con(2, false, 200);
    copia_texto(D.titulo, "Cartel: gran mercadillo", sizeof D.titulo);
    pagina_t *p = &D.pag[0];
    copia_texto(p->nombre, "Cartel", sizeof p->nombre);
    t_forma(p, F_RECT, 0, 0, 2970, 1400, 0xFFC62828, 0, 0);
    t_wordart(p, 300, 200, 2370, 900, "Mercadillo", 8);
    t_texto(p, 300, 1500, 2370, 500, "Sábado 12 de junio", 60, AZUL, 1, AL_CEN);
    t_texto(p, 300, 2100, 2370, 700, "De 10:00 a 20:00 en la plaza mayor\nEntrada libre · Música en directo", 28, 0x000000, 0, AL_CEN);
    t_forma(p, F_ESTRELLA, 2200, 2800, 600, 600, 0xFFFFD54F, 0xFFB8860B, 20);
    t_forma(p, F_FLECHA, 300, 3000, 1200, 500, VERDE, 0, 0);
    t_texto(p, 300, 3050, 1000, 400, "¡Te esperamos!", 32, 0xFFFFFF, 1, AL_CEN);
}

static void tarjeta_en(pagina_t *p, int x, int y, bool marco)
{
    t_forma(p, F_RECT, x, y, 850, 550, 0xFFFFFFFF, marco ? 0xFFBBBBBB : 0, marco ? 3 : 0);
    t_forma(p, F_RECT, x, y, 90, 550, AZUL, 0, 0);
    cuadro_t *c = t_texto(p, x + 140, y + 60, 680, 180, "{{nombre}}", 16, AZUL, 1, AL_IZQ);
    if (c) c->margen = 0;
    c = t_texto(p, x + 140, y + 230, 680, 120, "{{cargo}}", 10, GRIS, 2, AL_IZQ);
    if (c) c->margen = 0;
    c = t_texto(p, x + 140, y + 360, 680, 160, "{{telefono}}\n{{correo}}", 9, 0x000000, 0, AL_IZQ);
    if (c) c->margen = 0;
}
static void pl_tarjeta(void)
{
    doc_nuevo_con(5, true, 0);
    copia_texto(D.titulo, "Tarjeta de visita", sizeof D.titulo);
    D.sangrado = 30;
    tarjeta_en(&D.pag[0], 0, 0, false);
    copia_texto(D.pag[0].nombre, "Tarjeta", sizeof D.pag[0].nombre);
}
static void pl_tarjetas(void)
{
    doc_nuevo_con(0, false, 0);
    copia_texto(D.titulo, "Tarjetas de visita (10 por hoja)", sizeof D.titulo);
    copia_texto(D.pag[0].nombre, "Hoja", sizeof D.pag[0].nombre);
    for (int f = 0; f < 5; f++) for (int k = 0; k < 2; k++) tarjeta_en(&D.pag[0], 200 + k * 850, 110 + f * 550, true);
}
static void pl_boletin(void)
{
    doc_nuevo_con(0, false, 150);
    copia_texto(D.titulo, "Boletín de la asociación", sizeof D.titulo);
    D.doble = true;
    copia_texto(D.mae[0].nombre, "Maestra", sizeof D.mae[0].nombre);
    pag_iniciar(&D.mae[0], "Maestra");
    D.nmae = 1;
    pagina_t *m = &D.mae[0];
    t_forma(m, F_RECT, 0, 0, 2100, 120, AZUL, 0, 0);
    t_texto(m, 150, 160, 1800, 140, "Boletín de la huerta · número 12", 10, GRIS, 2, AL_IZQ);
    t_linea(m, 150, 2800, 1800, 0, 0xFFAAAAAA, 3);
    t_texto(m, 150, 2830, 1800, 120, "Página \x01", 10, GRIS, 0, AL_CEN);
    D.pag[0].maestra = 0;
    copia_texto(D.pag[0].nombre, "1", sizeof D.pag[0].nombre);
    pagina_t *p = &D.pag[0];
    t_wordart(p, 150, 330, 1800, 380, "El boletín", 1);
    cuadro_t *a = t_texto(p, 150, 780, 1800, 1950, "", 11, 0x000000, 0, AL_JUST);
    a->cols = 2; a->canal = 80;
    int hs = a->his;
    char largo[4000] = "";
    for (int i = 0; i < 6; i++) { junta_texto(largo, LOREM, sizeof largo); junta_texto(largo, "\n", sizeof largo); }
    historia_t *h = &D.his[hs];
    his_reemplazar(h, 0, 0, largo, (int)tam_texto(largo), t_estilo(11, 0, 0));
    pagina_t *q = t_pagina("2");
    q->maestra = 0;
    cuadro_t *b = t_texto(q, 150, 330, 1800, 2400, "", 11, 0x000000, 0, AL_JUST);
    b->cols = 2; b->canal = 80; b->his = hs;
    a->sig = b->id;
    pagina_t *r = t_pagina("3");
    r->maestra = 0;
    cuadro_t *c = t_texto(r, 150, 330, 1800, 2400, "", 11, 0x000000, 0, AL_JUST);
    c->cols = 2; c->canal = 80; c->his = hs;
    b->sig = c->id;
}
static void pl_diploma(void)
{
    doc_nuevo_con(0, true, 100);
    copia_texto(D.titulo, "Diploma", sizeof D.titulo);
    pagina_t *p = &D.pag[0];
    copia_texto(p->nombre, "Diploma", sizeof p->nombre);
    t_forma(p, F_RECT, 150, 150, 2670, 1800, 0, 0xFFB8860B, 40);
    t_forma(p, F_RECT, 230, 230, 2510, 1640, 0, 0xFFB8860B, 10);
    t_wordart(p, 700, 330, 1570, 420, "Diploma", 9);
    t_texto(p, 300, 850, 2370, 180, "Se otorga el presente reconocimiento a", 16, GRIS, 0, AL_CEN);
    t_texto(p, 300, 1050, 2370, 300, "{{nombre}}", 40, AZUL, 3, AL_CEN);
    t_texto(p, 300, 1400, 2370, 250, "por su participación y constancia durante el curso", 16, GRIS, 0, AL_CEN);
    t_linea(p, 1000, 1750, 970, 0, 0xFF000000, 4);
    t_texto(p, 1000, 1760, 970, 100, "La dirección", 10, GRIS, 0, AL_CEN);
    t_forma(p, F_ESTRELLA, 2350, 1380, 380, 380, 0xFFFFD54F, 0xFFB8860B, 10);
}
static void pl_calendario(void)
{
    doc_nuevo_con(0, true, 150);
    copia_texto(D.titulo, "Calendario", sizeof D.titulo);
    pagina_t *p = &D.pag[0];
    copia_texto(p->nombre, "Enero", sizeof p->nombre);
    t_texto(p, 150, 100, 2670, 280, "Enero 2027", 36, AZUL, 1, AL_CEN);
    char celdas[TXT_TABLA] = "L\tM\tX\tJ\tV\tS\tD\n";
    int dia = 1;                                    /* el 1 de enero de 2027 cae en viernes */
    for (int f = 0; f < 5; f++) {
        for (int k = 0; k < 7; k++) {
            char num[8] = "";
            if ((f > 0 || k >= 4) && dia <= 31) formatar_texto(num, sizeof num, "%d", dia++);
            junta_texto(celdas, num, sizeof celdas);
            junta_texto(celdas, k < 6 ? "\t" : "\n", sizeof celdas);
        }
    }
    cuadro_t *c = t_tabla(p, 150, 450, 2670, 1500, 6, 7, celdas, 14);
    c->relleno = 0xFFFFFFFFu;
    t_texto(p, 150, 1990, 2670, 100, "Reunión general el segundo sábado del mes", 10, GRIS, 2, AL_CEN);
}
static void pl_etiquetas(void)
{
    doc_nuevo_con(0, false, 0);
    copia_texto(D.titulo, "Etiquetas (24 por hoja)", sizeof D.titulo);
    copia_texto(D.pag[0].nombre, "Hoja", sizeof D.pag[0].nombre);
    for (int f = 0; f < 8; f++) for (int k = 0; k < 3; k++) {
        cuadro_t *c = t_texto(&D.pag[0], 0 + k * 700, 60 + f * 370, 700, 370, "{{nombre}}\n{{direccion}}\n{{ciudad}}", 10, 0x000000, 0, AL_IZQ);
        if (c) c->margen = 60;
    }
}

static bool plantilla_crear(const char *nombre)
{
    typedef void (*pl_f)(void);
    static const pl_f F[PLANTILLAS_N] = { pl_folleto, pl_triptico, pl_cartel, pl_tarjeta, pl_tarjetas, pl_boletin, pl_diploma, pl_calendario, pl_etiquetas };
    for (int i = 0; i < PLANTILLAS_N; i++) if (compara_texto(PLANTILLAS[i], nombre) == 0) { F[i](); lay_invalidar(); return true; }
    return false;
}

#endif
