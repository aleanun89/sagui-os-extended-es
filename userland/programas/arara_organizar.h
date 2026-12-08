// SPDX-License-Identifier: GPL-3.0-or-later
/* arara_organizar.h - lo que Arara hace con el conjunto del diagrama (D539): organización automática (árbol, flujo por capas,
 * círculo), guías inteligentes al mover, capas, grupos, bloqueo, temas de color y plantillas (con el Gantt sencillo).
 *
 * Todo trabaja sobre un pag_t, sin interfaz, para poder probarlo en el modo sin ventana. Solo enteros. */
#ifndef ARARA_ORGANIZAR_H
#define ARARA_ORGANIZAR_H

/* ------------------------------------------------------------ capas, grupos y bloqueo */

static int capa_nueva(pag_t *p, const char *nombre)
{
    if (p->ncapa >= MAX_CAPA) return -1;
    capa_t *c = &p->capa[p->ncapa];
    memset(c, 0, sizeof *c);
    copia_texto(c->nombre, nombre, sizeof c->nombre);
    c->vis = true;
    return p->ncapa++;
}

/* Cambia dos capas de sitio (sube o baja el orden de apilado) y rehace los índices de figuras y conectores. */
static bool capa_intercambiar(pag_t *p, int a, int b)
{
    if (a < 0 || b < 0 || a >= p->ncapa || b >= p->ncapa || a == b) return false;
    capa_t t = p->capa[a]; p->capa[a] = p->capa[b]; p->capa[b] = t;
    for (int i = 0; i < p->nfig; i++) { if (p->fig[i].capa == a) p->fig[i].capa = b; else if (p->fig[i].capa == b) p->fig[i].capa = a; }
    for (int i = 0; i < p->ncon; i++) { if (p->con[i].capa == a) p->con[i].capa = b; else if (p->con[i].capa == b) p->con[i].capa = a; }
    if (p->capa_act == a) p->capa_act = b; else if (p->capa_act == b) p->capa_act = a;
    return true;
}

/* Borra una capa: lo que tenía pasa a la anterior (o a la primera). */
static bool capa_borrar(pag_t *p, int k)
{
    if (p->ncapa <= 1 || k < 0 || k >= p->ncapa) return false;
    int dest = k > 0 ? k - 1 : 0;
    for (int i = 0; i < p->nfig; i++) { int *c = &p->fig[i].capa; if (*c == k) *c = dest; if (*c > k) (*c)--; }
    for (int i = 0; i < p->ncon; i++) { int *c = &p->con[i].capa; if (*c == k) *c = dest; if (*c > k) (*c)--; }
    for (int i = k; i + 1 < p->ncapa; i++) p->capa[i] = p->capa[i + 1];
    p->ncapa--;
    if (p->capa_act >= p->ncapa) p->capa_act = p->ncapa - 1;
    else if (p->capa_act > k) p->capa_act--;
    if (dest > k) dest--;
    return true;
}

/* Los grupos que se quedaron con menos de dos figuras desaparecen. */
static void grupos_limpiar(pag_t *p)
{
    int m = 0;
    for (int g = 0; g < p->ngru; g++) {
        int n = 0;
        for (int i = 0; i < p->nfig; i++) if (p->fig[i].grupo == p->gru[g].id) n++;
        if (n >= 2) p->gru[m++] = p->gru[g];
    }
    p->ngru = m;
    for (int i = 0; i < p->nfig; i++) {
        bool hay = false;
        for (int g = 0; g < p->ngru; g++) if (p->gru[g].id == p->fig[i].grupo) hay = true;
        if (!hay) p->fig[i].grupo = 0;
    }
}

static int grupo_idx(const pag_t *p, int id)
{
    for (int g = 0; g < p->ngru; g++) if (p->gru[g].id == id) return g;
    return -1;
}

/* Agrupa las figuras elegidas (al menos dos). Devuelve el id del grupo o 0. */
static int agrupar_sel(pag_t *p)
{
    int n = 0, maxid = 0;
    for (int i = 0; i < p->nfig; i++) if (p->fig[i].sel) n++;
    if (n < 2 || p->ngru >= MAX_GRU) return 0;
    for (int g = 0; g < p->ngru; g++) if (p->gru[g].id > maxid) maxid = p->gru[g].id;
    grupo_t *g = &p->gru[p->ngru++];
    memset(g, 0, sizeof *g);
    g->id = maxid + 1;
    formatar_texto(g->nombre, sizeof g->nombre, "%s %d", _("Grupo"), g->id);
    g->marco = true; g->relleno = 0x30DCEBFA; g->linea = 0xFF2F5F8F;
    for (int i = 0; i < p->nfig; i++) if (p->fig[i].sel) p->fig[i].grupo = g->id;
    grupos_limpiar(p);
    return g->id;
}

static int desagrupar_sel(pag_t *p)
{
    int n = 0;
    for (int i = 0; i < p->nfig; i++) {
        if (!p->fig[i].sel || !p->fig[i].grupo) continue;
        int id = p->fig[i].grupo;
        for (int k = 0; k < p->nfig; k++) if (p->fig[k].grupo == id) { p->fig[k].grupo = 0; n++; }
    }
    grupos_limpiar(p);
    return n;
}

/* Elegir una figura de un grupo elige el grupo entero. */
static void sel_grupos(pag_t *p)
{
    for (int g = 0; g < p->ngru; g++) {
        bool alguna = false;
        for (int i = 0; i < p->nfig; i++) if (p->fig[i].grupo == p->gru[g].id && p->fig[i].sel) alguna = true;
        if (!alguna) continue;
        for (int i = 0; i < p->nfig; i++) if (p->fig[i].grupo == p->gru[g].id && !fig_fija(p, &p->fig[i])) p->fig[i].sel = true;
    }
}

/* El estilo del grupo: sus figuras toman el relleno y la línea del grupo, y el marco se pinta con ellos. */
static void grupo_aplicar_estilo(pag_t *p, int idx)
{
    grupo_t *g = &p->gru[idx];
    for (int i = 0; i < p->nfig; i++) {
        if (p->fig[i].grupo != g->id || p->fig[i].tipo == T_TEXTO) continue;
        p->fig[i].relleno = g->relleno | 0xFF000000u; p->fig[i].linea = g->linea;
    }
}

static int bloquear_sel(pag_t *p, bool bloquear)
{
    int n = 0;
    for (int i = 0; i < p->nfig; i++) if (p->fig[i].sel) { p->fig[i].bloq = bloquear; if (bloquear) p->fig[i].sel = false; n++; }
    return n;
}
static void desbloquear_todo(pag_t *p)
{
    for (int i = 0; i < p->nfig; i++) p->fig[i].bloq = false;
    for (int k = 0; k < p->ncapa; k++) p->capa[k].bloq = false;
}

/* ------------------------------------------------------------ organización automática */

enum { LAY_ARBOL, LAY_ARBOL_H, LAY_FLUJO, LAY_FLUJO_H, LAY_CIRCULO, LAY_N };
static const char *const LAY_CLAVES[LAY_N] = { "arbol", "arbol-h", "flujo", "flujo-h", "circulo" };

#define LAY_HUECO_C 32       /* separación entre hermanos (eje transversal) */
#define LAY_HUECO_P 56       /* separación entre niveles (eje principal) */

typedef struct {
    int n, *idx;                       /* figuras que se colocan (índices en la página) */
    int ne, *eu, *ev;                  /* aristas entre ellas (índices locales) */
    int *ms, *cs;                      /* tamaño sobre el eje principal y el transversal */
    int *pm, *pc;                      /* resultado: posición del centro (principal, transversal) */
    int *niv;                          /* nivel (capa) */
} lay_t;

static int lay_local(const lay_t *L, const pag_t *p, int fig_id)
{
    int i = fig_idx(p, fig_id);
    if (i < 0) return -1;
    for (int k = 0; k < L->n; k++) if (L->idx[k] == i) return k;
    return -1;
}

/* Árbol: cada figura cuelga de la que le llega por un conector; las demás son raíces. Un nivel por profundidad. */
static void lay_arbol(lay_t *L)
{
    int n = L->n;
    int *padre = aloca_zerado(sizeof(int) * (size_t)n * 4), *vis, *pos_sub;
    if (!padre) return;
    vis = padre + n; pos_sub = padre + 2 * n;
    int *orden = padre + 3 * n;                                      /* orden de visita */
    int no = 0;
    for (int i = 0; i < n; i++) padre[i] = -1;
    int *entra = aloca_zerado(sizeof(int) * (size_t)n);
    if (!entra) { libera(padre); return; }
    for (int e = 0; e < L->ne; e++) entra[L->ev[e]]++;
    /* raíces: sin entradas, de izquierda a derecha según donde estaban */
    int *raices = aloca(sizeof(int) * (size_t)n);
    if (!raices) { libera(padre); libera(entra); return; }
    int nr = 0;
    for (int i = 0; i < n; i++) if (!entra[i]) raices[nr++] = i;
    /* DFS con una pila explícita para fijar padre y nivel */
    int *pila = aloca(sizeof(int) * (size_t)(n + 1));
    if (!pila) { libera(padre); libera(entra); libera(raices); return; }
    for (int pasada = 0; pasada < 2; pasada++) {
        for (int r = 0; r < (pasada == 0 ? nr : n); r++) {
            int raiz = pasada == 0 ? raices[r] : r;
            if (vis[raiz]) continue;
            vis[raiz] = 1; L->niv[raiz] = 0; padre[raiz] = -1;
            int sp = 0;
            pila[sp++] = raiz;
            orden[no++] = raiz;
            while (sp > 0) {                                           /* recorrido en anchura por el orden de los conectores: cola simple */
                int v = pila[--sp];
                for (int e = 0; e < L->ne; e++) {
                    if (L->eu[e] != v || vis[L->ev[e]]) continue;
                    int w = L->ev[e];
                    vis[w] = 1; padre[w] = v; L->niv[w] = L->niv[v] + 1;
                    orden[no++] = w;
                    pila[sp++] = w;
                }
            }
        }
    }
    /* ancho de cada subárbol, de las hojas hacia la raíz (orden inverso de visita) */
    for (int k = n - 1; k >= 0; k--) {
        int v = orden[k], suma = 0, nh = 0;
        for (int w = 0; w < n; w++) if (padre[w] == v) { suma += L->cs[w] > 0 ? pos_sub[w] : 0; nh++; }
        if (nh) suma += (nh - 1) * LAY_HUECO_C;
        pos_sub[v] = suma > L->cs[v] ? suma : L->cs[v];
    }
    /* posición transversal (centros): recursivo con una pila; cada nodo reparte su franja entre sus hijos */
    int *izq = aloca_zerado(sizeof(int) * (size_t)n);
    int cursor = 0;
    if (izq) {
        for (int r = 0; r < n; r++) {
            if (padre[r] != -1) continue;
            izq[r] = cursor;
            cursor += pos_sub[r] + LAY_HUECO_C * 2;
        }
        for (int k = 0; k < n; k++) {                                   /* en orden de visita el padre va antes que los hijos */
            int v = orden[k], suma = 0, nh = 0;
            for (int w = 0; w < n; w++) if (padre[w] == v) { suma += pos_sub[w]; nh++; }
            if (nh) suma += (nh - 1) * LAY_HUECO_C;
            int x = izq[v] + (pos_sub[v] - suma) / 2;
            for (int w = 0; w < n; w++) if (padre[w] == v) { izq[w] = x; x += pos_sub[w] + LAY_HUECO_C; }
        }
        for (int v = 0; v < n; v++) {
            int nh = 0, pri = -1, ult = -1;
            for (int w = 0; w < n; w++) if (padre[w] == v) { if (pri < 0) pri = w; ult = w; nh++; }
            /* centro del padre = centro de sus hijos (si no tiene, el centro de su franja) */
            L->pc[v] = nh ? 0 : izq[v] + pos_sub[v] / 2;
            if (nh) L->pc[v] = (izq[pri] + pos_sub[pri] / 2 + izq[ult] + pos_sub[ult] / 2) / 2;
        }
        /* los centros dependen de los hijos ya colocados: se rehacen de abajo arriba */
        for (int k = n - 1; k >= 0; k--) {
            int v = orden[k], nh = 0, pri = -1, ult = -1;
            for (int w = 0; w < n; w++) if (padre[w] == v) { if (pri < 0) pri = w; ult = w; nh++; }
            if (nh) L->pc[v] = (L->pc[pri] + L->pc[ult]) / 2; else L->pc[v] = izq[v] + pos_sub[v] / 2;
        }
        libera(izq);
    }
    libera(padre); libera(entra); libera(raices); libera(pila);
}

/* Flujo por capas (Sugiyama sencillo): se rompen los ciclos, cada figura va en la capa más larga desde el inicio, se ordena cada capa
 * por el promedio de sus vecinas (barrido arriba-abajo y abajo-arriba) y se centran los nodos bajo sus vecinos manteniendo la separación. */
static void lay_flujo(lay_t *L)
{
    int n = L->n;
    int *mem = aloca_zerado(sizeof(int) * (size_t)(n * 5 + L->ne * 2 + 8));
    if (!mem) return;
    int *estado = mem, *pos = mem + n, *deseo = mem + 2 * n, *orden = mem + 3 * n, *nxt = mem + 4 * n;
    int *ru = mem + 5 * n, *rv = ru + L->ne;                          /* aristas sin ciclos */
    int nre = 0;
    /* ciclos: DFS iterativo; una arista a un nodo que está en la pila se invierte */
    int *pila = aloca(sizeof(int) * (size_t)(n + 1) * 2);
    if (!pila) { libera(mem); return; }
    int *it = pila + n + 1;
    for (int raiz = 0; raiz < n; raiz++) {
        if (estado[raiz]) continue;
        int sp = 0;
        pila[sp] = raiz; it[sp] = 0; sp++; estado[raiz] = 1;
        while (sp > 0) {
            int v = pila[sp - 1];
            if (it[sp - 1] >= L->ne) { estado[v] = 2; sp--; continue; }
            int e = it[sp - 1]++;
            if (L->eu[e] != v) continue;
            int w = L->ev[e];
            if (w == v) continue;
            if (estado[w] == 1) { ru[nre] = w; rv[nre] = v; nre++; }   /* arista de retroceso: se invierte */
            else { ru[nre] = v; rv[nre] = w; nre++; if (estado[w] == 0) { estado[w] = 1; pila[sp] = w; it[sp] = 0; sp++; } }
        }
    }
    /* capas: relajaciones sucesivas de la ruta más larga */
    for (int i = 0; i < n; i++) L->niv[i] = 0;
    for (int vuelta = 0; vuelta <= n; vuelta++) {
        bool cambio = false;
        for (int e = 0; e < nre; e++) if (L->niv[rv[e]] < L->niv[ru[e]] + 1) { L->niv[rv[e]] = L->niv[ru[e]] + 1; cambio = true; }
        if (!cambio) break;
    }
    int nniv = 0;
    for (int i = 0; i < n; i++) if (L->niv[i] + 1 > nniv) nniv = L->niv[i] + 1;
    /* orden inicial dentro de cada capa: según la posición transversal que traían (pc se rellenó con ella) */
    for (int i = 0; i < n; i++) orden[i] = i;
    for (int a = 1; a < n; a++) { int v = orden[a], b = a - 1; while (b >= 0 && L->pc[orden[b]] > L->pc[v]) { orden[b + 1] = orden[b]; b--; } orden[b + 1] = v; }
    for (int i = 0; i < n; i++) pos[orden[i]] = 0;
    {                                                                  /* pos = rango dentro de su capa */
        int *cuenta = aloca_zerado(sizeof(int) * (size_t)(nniv + 1));
        if (cuenta) { for (int k = 0; k < n; k++) { int v = orden[k]; pos[v] = cuenta[L->niv[v]]++; } libera(cuenta); }
    }
    /* barrido del baricentro */
    for (int pasada = 0; pasada < 6; pasada++) {
        bool abajo = (pasada & 1) == 0;
        for (int k = 0; k < n; k++) {
            int v = k;
            int suma = 0, c = 0;
            for (int e = 0; e < nre; e++) {
                if (abajo && rv[e] == v) { suma += pos[ru[e]]; c++; }
                if (!abajo && ru[e] == v) { suma += pos[rv[e]]; c++; }
            }
            deseo[v] = c ? suma * 100 / c : pos[v] * 100;
        }
        for (int nv = 0; nv < nniv; nv++) {                              /* reordena la capa por el baricentro (estable) */
            int m = 0;
            for (int k = 0; k < n; k++) if (L->niv[k] == nv) nxt[m++] = k;
            for (int a = 1; a < m; a++) { int v = nxt[a], b = a - 1; while (b >= 0 && (deseo[nxt[b]] > deseo[v] || (deseo[nxt[b]] == deseo[v] && pos[nxt[b]] > pos[v]))) { nxt[b + 1] = nxt[b]; b--; } nxt[b + 1] = v; }
            for (int a = 0; a < m; a++) pos[nxt[a]] = a;
        }
    }
    /* posición transversal: inicial en fila, después se acerca a los vecinos respetando el orden y la separación */
    for (int nv = 0; nv < nniv; nv++) {
        int m = 0, x = 0;
        for (int a = 0; a < n; a++) if (L->niv[a] == nv) nxt[m++] = a;
        for (int a = 1; a < m; a++) { int v = nxt[a], b = a - 1; while (b >= 0 && pos[nxt[b]] > pos[v]) { nxt[b + 1] = nxt[b]; b--; } nxt[b + 1] = v; }
        for (int a = 0; a < m; a++) { L->pc[nxt[a]] = x + L->cs[nxt[a]] / 2; x += L->cs[nxt[a]] + LAY_HUECO_C; }
    }
    for (int vuelta = 0; vuelta < 8; vuelta++) {
        for (int v = 0; v < n; v++) {
            int suma = 0, c = 0;
            for (int e = 0; e < nre; e++) {
                if (ru[e] == v) { suma += L->pc[rv[e]]; c++; }
                if (rv[e] == v) { suma += L->pc[ru[e]]; c++; }
            }
            deseo[v] = c ? suma / c : L->pc[v];
        }
        for (int nv = 0; nv < nniv; nv++) {
            int m = 0;
            for (int a = 0; a < n; a++) if (L->niv[a] == nv) nxt[m++] = a;
            for (int a = 1; a < m; a++) { int v = nxt[a], b = a - 1; while (b >= 0 && pos[nxt[b]] > pos[v]) { nxt[b + 1] = nxt[b]; b--; } nxt[b + 1] = v; }
            /* de izquierda a derecha: lo más cerca posible del deseo sin pisar al anterior */
            int prev_fin = -0x3FFFFFFF;
            for (int a = 0; a < m; a++) {
                int v = nxt[a], c = deseo[v];
                int min = prev_fin + LAY_HUECO_C + L->cs[v] / 2;
                L->pc[v] = c < min ? min : c;
                prev_fin = L->pc[v] + L->cs[v] / 2;
            }
        }
    }
    libera(pila); libera(mem);
}

/* Reparte las figuras (o las elegidas) por la disposición pedida. Devuelve cuántas se movieron. Las posiciones de partida de la caja se conservan. */
static int organizar(pag_t *p, int modo, bool solo_sel)
{
    lay_t L;
    memset(&L, 0, sizeof L);
    bool alguna_sel = false;
    for (int i = 0; i < p->nfig; i++) if (p->fig[i].sel) alguna_sel = true;
    int *mem = aloca_zerado(sizeof(int) * (size_t)(p->nfig * 8 + MAX_CON * 2 + 16));
    if (!mem) return 0;
    L.idx = mem; L.ms = mem + p->nfig; L.cs = L.ms + p->nfig; L.pm = L.cs + p->nfig; L.pc = L.pm + p->nfig; L.niv = L.pc + p->nfig;
    L.eu = L.niv + p->nfig; L.ev = L.eu + MAX_CON;
    for (int i = 0; i < p->nfig; i++) {
        const fig_t *f = &p->fig[i];
        if (!fig_visible(p, f) || fig_fija(p, f)) continue;
        if (solo_sel && alguna_sel && !f->sel) continue;
        L.idx[L.n++] = i;
    }
    if (L.n < 2) { libera(mem); return 0; }
    for (int k = 0; k < L.n; k++) fig_ajustar_texto(&p->fig[L.idx[k]]);          /* cada caja crece lo que pida su texto */
    for (int e = 0; e < p->ncon; e++) {
        const con_t *c = &p->con[e];
        if (!c->de || !c->a || c->de == c->a) continue;
        int u = lay_local(&L, p, c->de), v = lay_local(&L, p, c->a);
        if (u < 0 || v < 0) continue;
        bool dup = false;
        for (int k = 0; k < L.ne; k++) if (L.eu[k] == u && L.ev[k] == v) dup = true;
        if (!dup && L.ne < MAX_CON) { L.eu[L.ne] = u; L.ev[L.ne] = v; L.ne++; }
    }
    bool horiz = modo == LAY_ARBOL_H || modo == LAY_FLUJO_H;
    int bx0 = 0x7FFFFFFF, by0 = 0x7FFFFFFF, bx1 = -0x7FFFFFFF, by1 = -0x7FFFFFFF;
    for (int k = 0; k < L.n; k++) {
        const fig_t *f = &p->fig[L.idx[k]];
        if (f->x < bx0) bx0 = f->x;
        if (f->y < by0) by0 = f->y;
        if (f->x + f->l > bx1) bx1 = f->x + f->l;
        if (f->y + f->a > by1) by1 = f->y + f->a;
        L.ms[k] = horiz ? f->l : f->a;
        L.cs[k] = horiz ? f->a : f->l;
        L.pc[k] = horiz ? f->y + f->a / 2 : f->x + f->l / 2;
    }
    int nuevo_x[MAX_FIG], nuevo_y[MAX_FIG];
    if (modo == LAY_CIRCULO) {
        int maxd = 0;
        for (int k = 0; k < L.n; k++) { const fig_t *f = &p->fig[L.idx[k]]; int d = f->l > f->a ? f->l : f->a; if (d > maxd) maxd = d; }
        int r = L.n * (maxd + 40) * 159 / 1000;
        if (r < 100) r = 100;
        int cx = (bx0 + bx1) / 2, cy = (by0 + by1) / 2;
        for (int k = 0; k < L.n; k++) {
            int g = 360 * k / L.n - 90;
            const fig_t *f = &p->fig[L.idx[k]];
            nuevo_x[k] = cx + r * edvista_seno(g + 90) / 1000 - f->l / 2;
            nuevo_y[k] = cy + r * edvista_seno(g) / 1000 - f->a / 2;
        }
    } else {
        if (modo == LAY_ARBOL || modo == LAY_ARBOL_H) lay_arbol(&L); else lay_flujo(&L);
        int nniv = 0;
        for (int k = 0; k < L.n; k++) if (L.niv[k] + 1 > nniv) nniv = L.niv[k] + 1;
        int off[MAX_FIG + 1], mx[MAX_FIG + 1];
        for (int v = 0; v <= nniv; v++) mx[v] = 0;
        for (int k = 0; k < L.n; k++) if (L.ms[k] > mx[L.niv[k]]) mx[L.niv[k]] = L.ms[k];
        off[0] = 0;
        for (int v = 1; v <= nniv; v++) off[v] = off[v - 1] + mx[v - 1] + LAY_HUECO_P;
        for (int k = 0; k < L.n; k++) {
            const fig_t *f = &p->fig[L.idx[k]];
            int pm = off[L.niv[k]] + (mx[L.niv[k]] - L.ms[k]) / 2;                 /* arriba (o izquierda) de la figura sobre el eje principal */
            int pcc = L.pc[k] - L.cs[k] / 2;
            nuevo_x[k] = horiz ? pm : pcc;
            nuevo_y[k] = horiz ? pcc : pm;
            (void)f;
        }
        /* se conserva la esquina superior izquierda de lo que se reorganiza */
        int mnx = 0x7FFFFFFF, mny = 0x7FFFFFFF;
        for (int k = 0; k < L.n; k++) { if (nuevo_x[k] < mnx) mnx = nuevo_x[k]; if (nuevo_y[k] < mny) mny = nuevo_y[k]; }
        for (int k = 0; k < L.n; k++) { nuevo_x[k] += bx0 - mnx; nuevo_y[k] += by0 - mny; }
    }
    int movidas = 0;
    for (int k = 0; k < L.n; k++) {
        fig_t *f = &p->fig[L.idx[k]];
        int nx = mundo(nuevo_x[k]), ny = mundo(nuevo_y[k]);
        if (nx != f->x || ny != f->y) movidas++;
        f->x = nx; f->y = ny;
    }
    libera(mem);
    return movidas;
}

/* ------------------------------------------------------------ guías inteligentes al mover */

typedef struct { int x0, y0, x1, y1; } guia_t;
#define GUIAS_MAX 24
static guia_t guias[GUIAS_MAX];
static int nguias;
static bool guias_activas = true;

static void guia_poner(int x0, int y0, int x1, int y1)
{
    if (nguias < GUIAS_MAX) { guias[nguias].x0 = x0; guias[nguias].y0 = y0; guias[nguias].x1 = x1; guias[nguias].y1 = y1; nguias++; }
}

/* ¿Alguna figura que no se mueve tiene un hueco con este tamaño entre dos vecinas (en x si horiz)? Devuelve el hueco más cercano a g, o -1. */
static int hueco_parecido(const pag_t *p, bool horiz, int g, int umbral)
{
    int mejor = -1, md = umbral + 1;
    for (int i = 0; i < p->nfig; i++) {
        const fig_t *a = &p->fig[i];
        if (a->sel || !fig_visible(p, a)) continue;
        int amin = horiz ? a->y : a->x, amax = horiz ? a->y + a->a : a->x + a->l, afin = horiz ? a->x + a->l : a->y + a->a;
        int cerca = 0x7FFFFFFF;                                           /* el vecino siguiente más cercano que se solape en el otro eje */
        for (int k = 0; k < p->nfig; k++) {
            const fig_t *b = &p->fig[k];
            if (k == i || b->sel || !fig_visible(p, b)) continue;
            int bmin = horiz ? b->y : b->x, bmax = horiz ? b->y + b->a : b->x + b->l, bini = horiz ? b->x : b->y;
            if (bmax <= amin || bmin >= amax || bini < afin) continue;
            if (bini - afin < cerca) cerca = bini - afin;
        }
        if (cerca == 0x7FFFFFFF || cerca <= 0) continue;
        int d = iabs(cerca - g);
        if (d < md) { md = d; mejor = cerca; }
    }
    return mejor;
}

/* La caja (bx, by, bl, ba) es donde acabaría lo que se arrastra. Ajusta (*dx, *dy) para alinear bordes y centros con las demás figuras y para igualar
 * separaciones, y deja en guias[] las líneas que se pintan mientras tanto. */
static void guias_calcular(const pag_t *p, int bx, int by, int bl, int ba, int umbral, int *dx, int *dy)
{
    nguias = 0;
    *dx = *dy = 0;
    if (!guias_activas) return;
    int mejor_x = umbral + 1, mejor_y = umbral + 1;
    for (int i = 0; i < p->nfig; i++) {
        const fig_t *f = &p->fig[i];
        if (f->sel || !fig_visible(p, f)) continue;
        int fx[3] = { f->x, f->x + f->l / 2, f->x + f->l }, fy[3] = { f->y, f->y + f->a / 2, f->y + f->a };
        int mx[3] = { bx, bx + bl / 2, bx + bl }, my[3] = { by, by + ba / 2, by + ba };
        for (int a = 0; a < 3; a++) for (int b = 0; b < 3; b++) {
            int d = fx[b] - mx[a];
            if (iabs(d) < mejor_x) { mejor_x = iabs(d); *dx = d; }
            d = fy[b] - my[a];
            if (iabs(d) < mejor_y) { mejor_y = iabs(d); *dy = d; }
        }
    }
    bool alin_x = mejor_x <= umbral, alin_y = mejor_y <= umbral;
    if (!alin_x) *dx = 0;
    if (!alin_y) *dy = 0;
    int nbx = bx + *dx, nby = by + *dy;
    /* igualar separaciones: el vecino más próximo de la caja a cada lado y un hueco igual que ya exista entre otras dos figuras */
    for (int eje = 0; eje < 2; eje++) {
        bool horiz = eje == 0;
        if (horiz ? alin_x : alin_y) continue;
        int pos = horiz ? nbx : nby, tam = horiz ? bl : ba, otro0 = horiz ? nby : nbx, otro1 = otro0 + (horiz ? ba : bl);
        int izq_fin = -0x3FFFFFFF, der_ini = 0x3FFFFFFF;
        for (int i = 0; i < p->nfig; i++) {
            const fig_t *f = &p->fig[i];
            if (f->sel || !fig_visible(p, f)) continue;
            int fo0 = horiz ? f->y : f->x, fo1 = horiz ? f->y + f->a : f->x + f->l;
            if (fo1 <= otro0 || fo0 >= otro1) continue;
            int fi = horiz ? f->x : f->y, ff = fi + (horiz ? f->l : f->a);
            if (ff <= pos && ff > izq_fin) izq_fin = ff;
            if (fi >= pos + tam && fi < der_ini) der_ini = fi;
        }
        int corr = 0;
        bool hay = false;
        if (izq_fin > -0x3FFFFFFF) {
            int g = hueco_parecido(p, horiz, pos - izq_fin, umbral);
            if (g > 0) { corr = izq_fin + g - pos; hay = true; }
        }
        if (!hay && der_ini < 0x3FFFFFFF) {
            int g = hueco_parecido(p, horiz, der_ini - (pos + tam), umbral);
            if (g > 0) { corr = der_ini - g - tam - pos; hay = true; }
        }
        if (hay && iabs(corr) <= umbral) {
            if (horiz) { *dx = corr; nbx += corr; } else { *dy = corr; nby += corr; }
            if (horiz) { if (izq_fin > -0x3FFFFFFF) guia_poner(izq_fin, nby + ba / 2, nbx, nby + ba / 2); if (der_ini < 0x3FFFFFFF) guia_poner(nbx + bl, nby + ba / 2, der_ini, nby + ba / 2); }
            else { if (izq_fin > -0x3FFFFFFF) guia_poner(nbx + bl / 2, izq_fin, nbx + bl / 2, nby); if (der_ini < 0x3FFFFFFF) guia_poner(nbx + bl / 2, nby + ba, nbx + bl / 2, der_ini); }
        }
    }
    /* líneas de alineación: todas las coincidencias exactas tras el ajuste */
    for (int i = 0; i < p->nfig; i++) {
        const fig_t *f = &p->fig[i];
        if (f->sel || !fig_visible(p, f)) continue;
        int fx[3] = { f->x, f->x + f->l / 2, f->x + f->l }, fy[3] = { f->y, f->y + f->a / 2, f->y + f->a };
        int mx[3] = { nbx, nbx + bl / 2, nbx + bl }, my[3] = { nby, nby + ba / 2, nby + ba };
        for (int a = 0; a < 3; a++) for (int b = 0; b < 3; b++) {
            if (fx[b] == mx[a]) { int y0 = f->y < nby ? f->y : nby, y1 = f->y + f->a > nby + ba ? f->y + f->a : nby + ba; guia_poner(fx[b], y0 - 6, fx[b], y1 + 6); }
            if (fy[b] == my[a]) { int x0 = f->x < nbx ? f->x : nbx, x1 = f->x + f->l > nbx + bl ? f->x + f->l : nbx + bl; guia_poner(x0 - 6, fy[b], x1 + 6, fy[b]); }
        }
    }
}

/* ------------------------------------------------------------ temas de color */

typedef struct { const char *nombre; uint32_t rel[3], lin[3], con; } tema_info_t;
#define TEMA_ACENTO 6
#define TEMA_N 7
static const tema_info_t TEMAS[TEMA_N] = {
    { N_("Clásico"),   { 0xFFDCEBFA, 0xFFD5F0DD, 0xFFFFF2B8 }, { 0xFF2F5F8F, 0xFF2E7D4B, 0xFF9A7B00 }, 0xFF2F4F6F },
    { N_("Océano"),    { 0xFFCFE8F3, 0xFFA9D6E5, 0xFFFFE8A3 }, { 0xFF0B5D86, 0xFF014F86, 0xFFB58900 }, 0xFF0B3C5D },
    { N_("Bosque"),    { 0xFFDDEFD3, 0xFFC7E3B0, 0xFFF6E7B4 }, { 0xFF386641, 0xFF2D6A4F, 0xFF8A6D1E }, 0xFF2B4A32 },
    { N_("Atardecer"), { 0xFFFFE1CC, 0xFFFAD1D8, 0xFFFFF0A8 }, { 0xFFC1440E, 0xFF9D2B5B, 0xFFB58900 }, 0xFF5B2A1A },
    { N_("Monocromo"), { 0xFFF2F2F2, 0xFFD9D9D9, 0xFFFFFFFF }, { 0xFF404040, 0xFF303030, 0xFF101010 }, 0xFF303030 },
    { N_("Oscuro"),    { 0xFF3A4A5C, 0xFF2F4F4F, 0xFF5C4A2A }, { 0xFF9EC1E6, 0xFF8FD1B3, 0xFFE0C068 }, 0xFFC8D6E5 },
    { N_("Color del sistema"), { 0, 0, 0 }, { 0, 0, 0 }, 0 },
};

static int tema_rol(int tipo)
{
    switch (tipo) {
    case T_ROMBO: case T_DECISION: case T_TRIANGULO: return 2;
    case T_INICIO: case T_ELIPSE: case T_NUBE: case T_BD: return 1;
    default: return 0;
    }
}

/* Los colores de un tema; el último sale del color de acento del sistema. */
static void tema_colores(int t, uint32_t rel[3], uint32_t lin[3], uint32_t *con)
{
    if (t != TEMA_ACENTO) {
        for (int i = 0; i < 3; i++) { rel[i] = TEMAS[t].rel[i]; lin[i] = TEMAS[t].lin[i]; }
        *con = TEMAS[t].con;
        return;
    }
    uint32_t ac = mod_tema.acento | 0xFF000000u;
    uint32_t r = (ac >> 16) & 255, g = (ac >> 8) & 255, b = ac & 255;
    uint32_t a2 = 0xFF000000u | (b << 16) | (r << 8) | g, a3 = 0xFF000000u | (g << 16) | (b << 8) | r;
    uint32_t base[3] = { ac, a2, a3 };
    for (int i = 0; i < 3; i++) { rel[i] = cmezcla(0xFFFFFFFF, base[i], 22); lin[i] = cmezcla(base[i], 0xFF000000, 25) | 0xFF000000u; }
    *con = cmezcla(ac, 0xFF000000, 45) | 0xFF000000u;
}

/* Recolorea de una vez todas las figuras, conectores y marcos de la página (o de todas). Devuelve cuántas figuras cambió. */
static int tema_aplicar(int t, bool todas)
{
    if (t < 0 || t >= TEMA_N) return 0;
    uint32_t rel[3], lin[3], con;
    tema_colores(t, rel, lin, &con);
    int n = 0;
    for (int k = 0; k < npag; k++) {
        if (!todas && k != cur) continue;
        pag_t *p = &pag[k];
        for (int i = 0; i < p->nfig; i++) {
            fig_t *f = &p->fig[i];
            if (f->tipo == T_TEXTO) continue;
            int r = tema_rol(f->tipo);
            f->relleno = rel[r]; f->linea = lin[r];
            n++;
        }
        for (int i = 0; i < p->ncon; i++) p->con[i].linea = con;
        for (int g = 0; g < p->ngru; g++) { p->gru[g].relleno = (rel[0] & 0xFFFFFF) | 0x30000000u; p->gru[g].linea = lin[0]; }
    }
    return n;
}

/* ------------------------------------------------------------ plantillas */

enum { PL_FLUJO, PL_ORGANIGRAMA, PL_RED, PL_PLANO, PL_MAPA, PL_CRONOGRAMA, PL_GANTT, PL_N };
static const char *const PL_CLAVES[PL_N] = { "flujo", "organigrama", "red", "plano", "mapa", "cronograma", "gantt" };
static const char *const PL_NOMBRES[PL_N] = { N_("Diagrama de flujo"), N_("Organigrama"), N_("Red de oficina"), N_("Plano de oficina"), N_("Mapa mental"), N_("Cronograma"), N_("Gantt sencillo") };

static int pl_fig(pag_t *p, int tipo, int x, int y, int l, int a, const char *texto)
{
    int i = fig_nueva(p, tipo, x, y);
    if (i < 0) return 0;
    fig_t *f = &p->fig[i];
    if (l > 0) f->l = l;
    if (a > 0) f->a = a;
    copia_texto(f->texto, texto, sizeof f->texto);
    fig_ajustar_texto(f);
    return f->id;
}
static void pl_con(pag_t *p, int de, int pde, int a, int pa, int tipo, bool flecha, const char *etq)
{
    if (p->ncon >= MAX_CON || !de || !a) return;
    con_t *c = &p->con[p->ncon++];
    memset(c, 0, sizeof *c);
    c->id = p->sig_id++;
    c->tipo = tipo; c->de = de; c->pde = pde; c->a = a; c->pa = pa;
    c->flecha_fin = flecha; c->linea = 0xFF2F4F6F; c->grosor = 2;
    if (etq) copia_texto(c->etq, etq, sizeof c->etq);
}
static fig_t *pl_f(pag_t *p, int id) { int i = fig_idx(p, id); return i >= 0 ? &p->fig[i] : NULL; }

/* Fechas: días desde 1970-01-01 y vuelta (algoritmo de H. Hinnant, solo enteros). */
static int dias_de_fecha(int y, int m, int d)
{
    y -= m <= 2;
    int era = (y >= 0 ? y : y - 399) / 400, yoe = y - era * 400;
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}
static void fecha_de_dias(int z, int *y, int *m, int *d)
{
    z += 719468;
    int era = (z >= 0 ? z : z - 146096) / 146097, doe = z - era * 146097;
    int yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int yy = yoe + era * 400, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    *d = doy - (153 * mp + 2) / 5 + 1;
    *m = mp + (mp < 10 ? 3 : -9);
    *y = yy + (*m <= 2);
}
static bool fecha_leer(const char *s, int *dias)        /* «AAAA-MM-DD» */
{
    int v[3] = { 0, 0, 0 }, k = 0, n = 0;
    for (; *s && k < 3; s++) {
        if (*s >= '0' && *s <= '9') { v[k] = v[k] * 10 + (*s - '0'); n++; }
        else if (*s == '-' || *s == '/') { k++; n = 0; }
        else if (*s != ' ') return false;
    }
    if (k != 2 || v[1] < 1 || v[1] > 12 || v[2] < 1 || v[2] > 31 || v[0] < 1900) return false;
    *dias = dias_de_fecha(v[0], v[1], v[2]);
    return true;
}

#define GANTT_PX 14           /* píxeles del mundo por día */
#define GANTT_COL 176         /* ancho de la columna de nombres */
#define GANTT_FILA 36

/* Gantt sencillo: una fila por tarea (nombre a la izquierda), una cabecera con las semanas y una barra por tarea de ancho proporcional a sus días. */
static int gantt_generar(pag_t *p, const char *const *nombre, const int *ini, const int *fin, int n)
{
    if (n < 1) return 0;
    int d0 = ini[0], d1 = fin[0];
    for (int i = 1; i < n; i++) { if (ini[i] < d0) d0 = ini[i]; if (fin[i] > d1) d1 = fin[i]; }
    int x0 = 40, y0 = 40, ancho_total = (d1 - d0 + 1) * GANTT_PX;
    if (ancho_total > 3800) return 0;
    for (int d = d0; d <= d1; d += 7) {                                 /* cabecera: una celda por semana */
        int y, m, dd;
        fecha_de_dias(d, &y, &m, &dd);
        char t[24];
        formatar_texto(t, sizeof t, "%02d/%02d", dd, m);
        int w = 7 * GANTT_PX;                                           /* siempre una semana entera: cabe «dd/mm» */
        int id = pl_fig(p, T_RECT, x0 + GANTT_COL + (d - d0) * GANTT_PX, y0, w < 8 ? 8 : w, 24, t);
        fig_t *f = pl_f(p, id);
        if (f) { f->relleno = 0xFFE4EBF2; f->linea = 0xFF9AA8B8; f->grosor = 1; }
    }
    for (int i = 0; i < n; i++) {
        int y = y0 + 32 + i * GANTT_FILA;
        int id = pl_fig(p, T_TEXTO, x0, y, GANTT_COL - 8, 28, nombre[i]);
        fig_t *f = pl_f(p, id);
        if (f) f->relleno = 0;
        int w = (fin[i] - ini[i] + 1) * GANTT_PX;
        id = pl_fig(p, T_REDOND, x0 + GANTT_COL + (ini[i] - d0) * GANTT_PX, y, w < 8 ? 8 : w, 28, "");
        f = pl_f(p, id);
        if (f) {
            f->relleno = i % 2 ? 0xFFBFD9F2 : 0xFFC9E8C9; f->linea = i % 2 ? 0xFF2F5F8F : 0xFF3F7F3F;
            int y1, m1, e1, y2, m2, e2;
            fecha_de_dias(ini[i], &y1, &m1, &e1); fecha_de_dias(fin[i], &y2, &m2, &e2);
            char largo[24], medio[24], corto[12];                                    /* el más largo que quepa en una sola línea */
            formatar_texto(largo, sizeof largo, "%02d/%02d - %02d/%02d", e1, m1, e2, m2);
            formatar_texto(medio, sizeof medio, "%02d/%02d-%02d/%02d", e1, m1, e2, m2);
            formatar_texto(corto, sizeof corto, "%dd", fin[i] - ini[i] + 1);
            int util = w - 8;
            if ((int)tam_texto(largo) * 8 <= util) copia_texto(f->texto, largo, sizeof f->texto);
            else if ((int)tam_texto(medio) * 8 <= util) copia_texto(f->texto, medio, sizeof f->texto);
            else if ((int)tam_texto(corto) * 8 <= util) copia_texto(f->texto, corto, sizeof f->texto);
        }
    }
    return n;
}

/* «Nombre;AAAA-MM-DD;AAAA-MM-DD|Nombre;...» -> tareas. Devuelve cuántas. */
static int gantt_leer(const char *s, char nombres[][48], int *ini, int *fin, int max)
{
    int n = 0;
    while (*s && n < max) {
        char campo[3][48];
        for (int k = 0; k < 3; k++) {
            int j = 0;
            while (*s && *s != ';' && *s != '|' && j < 47) campo[k][j++] = *s++;
            campo[k][j] = 0;
            if (*s == ';') s++;
        }
        while (*s && *s != '|') s++;
        if (*s == '|') s++;
        int a, b;
        if (campo[0][0] && fecha_leer(campo[1], &a) && fecha_leer(campo[2], &b) && b >= a) {
            copia_texto(nombres[n], campo[0], 48);
            ini[n] = a; fin[n] = b; n++;
        }
    }
    return n;
}

/* Rellena la página con una plantilla (la vacía antes). */
static bool plantilla_aplicar(pag_t *p, int cual)
{
    p->nfig = p->ncon = 0; p->ngru = 0;
    p->sig_id = 1;
    p->ncapa = 1; p->capa_act = 0;
    copia_texto(p->capa[0].nombre, _("Capa 1"), sizeof p->capa[0].nombre);
    p->capa[0].vis = true; p->capa[0].bloq = false;
    switch (cual) {
    case PL_FLUJO: {
        int ini = pl_fig(p, T_INICIO, 0, 0, 0, 0, _("Inicio"));
        int sol = pl_fig(p, T_ES, 0, 0, 0, 0, _("Recibir la solicitud"));
        int dec = pl_fig(p, T_DECISION, 0, 0, 0, 0, _("¿Está completa?"));
        int pro = pl_fig(p, T_PROCESO, 0, 0, 0, 0, _("Tramitar"));
        int err = pl_fig(p, T_DOCUMENTO, 0, 0, 0, 0, _("Pedir datos"));
        int fin = pl_fig(p, T_INICIO, 0, 0, 0, 0, _("Fin"));
        pl_con(p, ini, 2, sol, 0, C_ANGULO, true, NULL);
        pl_con(p, sol, 2, dec, 0, C_ANGULO, true, NULL);
        pl_con(p, dec, 2, pro, 0, C_ANGULO, true, _("Sí"));
        pl_con(p, dec, 1, err, 3, C_ANGULO, true, _("No"));
        pl_con(p, err, 0, sol, 1, C_ANGULO, true, NULL);
        pl_con(p, pro, 2, fin, 0, C_ANGULO, true, NULL);
        organizar(p, LAY_FLUJO, false);
        break;
    }
    case PL_ORGANIGRAMA: {
        static const char *const nom[] = { N_("Dirección general"), N_("Administración"), N_("Producción"), N_("Comercial"), N_("Contabilidad"), N_("Compras"), N_("Planta 1"), N_("Planta 2"), N_("Ventas"), N_("Atención al cliente") };
        static const int pad[] = { -1, 0, 0, 0, 1, 1, 2, 2, 3, 3 };
        int id[10];
        for (int i = 0; i < 10; i++) id[i] = pl_fig(p, T_PERSONA, 0, 0, 0, 0, _(nom[i]));
        for (int i = 1; i < 10; i++) pl_con(p, id[pad[i]], 2, id[i], 0, C_ANGULO, false, NULL);
        organizar(p, LAY_ARBOL, false);
        break;
    }
    case PL_RED: {
        int net = pl_fig(p, T_NUBE, 0, 0, 0, 0, "Internet");
        int rou = pl_fig(p, T_ROUTER, 0, 0, 0, 0, "Router");
        int srv = pl_fig(p, T_SERVIDOR, 0, 0, 0, 0, _("Servidor"));
        int pc1 = pl_fig(p, T_PC, 0, 0, 0, 0, "PC 1");
        int pc2 = pl_fig(p, T_PC, 0, 0, 0, 0, "PC 2");
        int pc3 = pl_fig(p, T_PC, 0, 0, 0, 0, "PC 3");
        int imp = pl_fig(p, T_IMPRESORA, 0, 0, 0, 0, _("Impresora"));
        pl_con(p, net, 2, rou, 0, C_RECTO, false, NULL);
        pl_con(p, rou, 2, srv, 0, C_ANGULO, false, NULL);
        pl_con(p, rou, 2, pc1, 0, C_ANGULO, false, NULL);
        pl_con(p, rou, 2, pc2, 0, C_ANGULO, false, NULL);
        pl_con(p, rou, 2, pc3, 0, C_ANGULO, false, NULL);
        pl_con(p, rou, 2, imp, 0, C_ANGULO, false, NULL);
        organizar(p, LAY_ARBOL, false);
        break;
    }
    case PL_PLANO: {
        int cm = capa_nueva(p, _("Mobiliario"));
        copia_texto(p->capa[0].nombre, _("Paredes"), sizeof p->capa[0].nombre);
        struct { int x, y, l, a; const char *t; } sala[] = {
            { 0, 0, 320, 224, N_("Sala de reuniones") }, { 320, 0, 192, 224, N_("Dirección") }, { 512, 0, 192, 112, N_("Despacho 1") }, { 512, 112, 192, 112, N_("Despacho 2") },
            { 0, 224, 224, 192, N_("Recepción") }, { 224, 224, 288, 192, N_("Zona de trabajo") }, { 512, 224, 192, 192, N_("Aseos") } };
        for (unsigned i = 0; i < sizeof sala / sizeof sala[0]; i++) {
            int id = pl_fig(p, T_RECT, 40 + sala[i].x, 40 + sala[i].y, sala[i].l, sala[i].a, "");
            fig_t *f = pl_f(p, id);
            if (f) { f->relleno = 0xFFF7F4EC; f->linea = 0xFF5A5A5A; f->grosor = 4; }
            id = pl_fig(p, T_TEXTO, 40 + sala[i].x + 8, 40 + sala[i].y + 6, sala[i].l - 16, 24, _(sala[i].t));
            f = pl_f(p, id);
            if (f) { f->relleno = 0; f->linea = 0; }
        }
        struct { int x, y, l, a; int tipo; const char *t; } mob[] = {
            { 100, 100, 160, 64, T_REDOND, N_("Mesa") }, { 370, 90, 96, 48, T_RECT, N_("Escritorio") }, { 550, 50, 96, 40, T_RECT, "" }, { 550, 160, 96, 40, T_RECT, "" },
            { 70, 340, 112, 40, T_RECT, N_("Mostrador") }, { 270, 280, 64, 40, T_RECT, "" }, { 370, 280, 64, 40, T_RECT, "" }, { 270, 350, 64, 40, T_RECT, "" }, { 370, 350, 64, 40, T_RECT, "" },
            { 560, 300, 40, 40, T_ELIPSE, "" }, { 630, 300, 40, 40, T_ELIPSE, "" } };
        for (unsigned i = 0; i < sizeof mob / sizeof mob[0]; i++) {
            int id = pl_fig(p, mob[i].tipo, 40 + mob[i].x, 40 + mob[i].y, mob[i].l, mob[i].a, _(mob[i].t));
            fig_t *f = pl_f(p, id);
            if (f) { f->capa = cm; f->relleno = 0xFFDCEBFA; f->linea = 0xFF2F5F8F; f->grosor = 2; }
        }
        break;
    }
    case PL_MAPA: {
        static const char *const rama[] = { N_("Objetivos"), N_("Recursos"), N_("Plazos"), N_("Riesgos"), N_("Equipo") };
        static const int ry[] = { -150, 0, 150, -75, 75 };            /* tres ramas a la derecha y dos a la izquierda */
        int cx = 400, cy = 260;
        int centro = pl_fig(p, T_ELIPSE, cx - 80, cy - 40, 160, 80, _("Idea central"));
        pl_f(p, centro)->relleno = 0xFFFFE9A8;
        for (int i = 0; i < 5; i++) {
            bool der = i < 3;
            int bx = der ? cx + 150 : cx - 150 - 120, by = cy + ry[i] - 22;
            int r = pl_fig(p, T_REDOND, bx, by, 120, 44, _(rama[i]));
            pl_con(p, centro, der ? 1 : 3, r, der ? 3 : 1, C_ANGULO, false, NULL);
            for (int k = 0; k < 2; k++) {
                int hx = der ? bx + 120 + 60 : bx - 60 - 96, hy = by + (k ? 18 : -34);
                char t[24];
                formatar_texto(t, sizeof t, "%s %d", _("Idea"), i * 2 + k + 1);
                int h = pl_fig(p, T_REDOND, hx, hy, 96, 32, t);
                pl_f(p, h)->relleno = 0xFFE3F2E1;
                pl_con(p, r, der ? 1 : 3, h, der ? 3 : 1, C_ANGULO, false, NULL);
            }
        }
        break;
    }
    case PL_CRONOGRAMA: {
        static const char *const hito[] = { N_("Inicio del proyecto"), N_("Diseño aprobado"), N_("Primera entrega"), N_("Pruebas"), N_("Lanzamiento") };
        static const char *const fecha[] = { "01/12", "15/12", "12/01", "02/02", "01/03" };
        int linea = pl_fig(p, T_RECT, 40, 220, 760, 8, "");
        fig_t *fl = pl_f(p, linea);
        fl->relleno = 0xFF2F5F8F; fl->linea = 0xFF2F5F8F; fl->grosor = 1;
        for (int i = 0; i < 5; i++) {
            int x = 70 + i * 160, arriba = i % 2 == 0;
            int dot = pl_fig(p, T_ELIPSE, x, 212, 24, 24, "");
            pl_f(p, dot)->relleno = 0xFFFFF2B8;
            int caja = pl_fig(p, T_REDOND, x - 48, arriba ? 90 : 290, 120, 56, _(hito[i]));
            int fch = pl_fig(p, T_TEXTO, x - 24, arriba ? 60 : 350, 72, 24, fecha[i]);
            pl_f(p, fch)->relleno = 0;
            pl_con(p, dot, arriba ? 0 : 2, caja, arriba ? 2 : 0, C_RECTO, false, NULL);
        }
        break;
    }
    default: {
        static const char *const tarea[] = { N_("Análisis"), N_("Diseño"), N_("Desarrollo"), N_("Pruebas"), N_("Despliegue") };
        static const int off[] = { 0, 4, 9, 20, 28 }, dur[] = { 5, 8, 14, 9, 4 };
        int base = dias_de_fecha(2026, 12, 1);
        const char *nom[5];
        int ini[5], fin[5];
        for (int i = 0; i < 5; i++) { nom[i] = _(tarea[i]); ini[i] = base + off[i]; fin[i] = base + off[i] + dur[i] - 1; }
        gantt_generar(p, nom, ini, fin, 5);
        break;
    }
    }
    copia_texto(p->nombre, _(PL_NOMBRES[cual]), sizeof p->nombre);
    return true;
}

#endif
