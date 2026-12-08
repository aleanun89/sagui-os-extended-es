// SPDX-License-Identifier: GPL-3.0-or-later
// PlanoMini, © 2026 Alejandro Anuncibay: prototipo original (C++/SDL) del mantenedor; versión nativa de SaguiOS.
/* pm_cmd2.inc - órdenes nuevas de PlanoMini (D570). Se incluye en pm_cmd.c (comparte su estado y sus ayudantes) justo
 * antes de la tabla de órdenes: elipse, spline, texto de varias líneas, directriz, cotas continuas, en línea base y de
 * coordenadas, nube de revisión, arandela, rectas infinitas, bloques, estirar, partir, unir, alargar por longitud, alinear,
 * dividir, graduar, invertir, ordenar, selección rápida, aislar, consultas (área, id, medir), vistas, grosor, unidades. */

#define NUM_PT(txt) do { pide(ESP_NUM, txt, ""); num_pt = true; } while (0)

/* ============================================================ elipse */
static void h_elipse(int ev, double x, double y, int k, const char *t)
{
    (void)t;
    char b[96];
    switch (c.paso) {
    case 0:
        if (ev == V_INIT) { pide(ESP_PUNTO, "Centro de la elipse", "Eje,Axis;Arco,Arc"); return; }
        if (ev == V_PT) { c.pt[0][0] = x; c.pt[0][1] = y; sig_pt(x, y); c.paso = 1; pide(ESP_PUNTO, "Extremo del eje mayor", ""); }
        else if (ev == V_OPC) {
            if (k == 0) { c.f[0] = 1; c.paso = 10; pide(ESP_PUNTO, "Primer extremo del eje", ""); }
            else { c.f[1] = 1; msg("Arco elíptico: se pedirán los ángulos al final"); pide(ESP_PUNTO, "Centro de la elipse", "Eje,Axis"); }
        } else if (ev == V_ENT) fin();
        return;
    case 10:
        if (ev == V_PT) { c.pt[2][0] = x; c.pt[2][1] = y; sig_pt(x, y); c.paso = 11; pide(ESP_PUNTO, "Segundo extremo del eje", ""); }
        else if (ev == V_ENT) fin();
        return;
    case 11:
        if (ev == V_PT) {
            c.pt[0][0] = (c.pt[2][0] + x) / 2; c.pt[0][1] = (c.pt[2][1] + y) / 2; c.pt[1][0] = x; c.pt[1][1] = y;
            sig_pt(c.pt[0][0], c.pt[0][1]);
            c.paso = 2; NUM_PT("Distancia al otro semieje (o un punto)");
        } else if (ev == V_ENT) fin();
        return;
    case 1:
        if (ev == V_PT) { c.pt[1][0] = x; c.pt[1][1] = y; c.paso = 2; NUM_PT("Distancia al otro semieje (o un punto)"); }
        else if (ev == V_ENT) fin();
        return;
    case 2:
        if (ev == V_NUM || ev == V_PT) {
            double cx = c.pt[0][0], cy = c.pt[0][1], mx = c.pt[1][0] - cx, my = c.pt[1][1] - cy, m = gm_hypot(mx, my);
            if (m < PM_EPS) { err("El eje mayor no puede ser nulo"); return; }
            double bx, by;
            if (ev == V_NUM) { if (x <= PM_EPS) { err("La distancia debe ser positiva"); return; } bx = cx - my / m * x; by = cy + mx / m * x; }
            else { bx = x; by = y; if (gm_abs((bx - cx) * (-my / m) + (by - cy) * (mx / m)) < 1e-9) { err("Ese punto está sobre el eje mayor"); return; } }
            pm_ent_nueva(&c.tmp, E_ELIPSE);
            pm_el_desde_ejes(&c.tmp, cx, cy, c.pt[1][0], c.pt[1][1], bx, by);
            if (c.f[1]) { c.paso = 3; pide(ESP_NUM, "Ángulo inicial (grados)", ""); num_ang = true; num_pt = true; return; }
            pm_ent_t e = c.tmp;
            nueva(&e);
            msg("Elipse creada");
            fin();
        }
        return;
    case 3:
        if (ev == V_NUM) { c.n[0] = x; c.paso = 4; pide(ESP_NUM, "Ángulo final (grados)", ""); num_ang = true; num_pt = true; }
        return;
    case 4:
        if (ev == V_NUM) {
            double cx = c.tmp.p[0], cy = c.tmp.p[1], a0 = c.n[0] * PM_PI / 180, a1 = x * PM_PI / 180;
            double t0 = pm_angnorm(pm_el_param(&c.tmp, cx + gm_cos(a0), cy + gm_sin(a0))), t1 = pm_angnorm(pm_el_param(&c.tmp, cx + gm_cos(a1), cy + gm_sin(a1)));
            c.tmp.a0 = t0; c.tmp.a1 = t0 + pm_angnorm(t1 - t0);
            if (c.tmp.a1 - c.tmp.a0 < 1e-9) c.tmp.a1 = c.tmp.a0 + 2 * PM_PI;
            pm_ent_t e = c.tmp;
            nueva(&e);
            msg("Arco elíptico creado");
            fin();
        }
        return;
    }
    (void)b;
}

/* ============================================================ spline */
static void pide_spline(void)
{
    pide(ESP_PUNTO, c.tmp.nv ? "Siguiente punto (Intro = terminar)" : "Primer punto", c.tmp.nv >= 3 ? "Control;Ajuste,Fit;Cerrar,Close;Deshacer,Undo" : c.tmp.nv ? "Control;Ajuste,Fit;Deshacer,Undo" : "Control;Ajuste,Fit");
}
static void h_spline(int ev, double x, double y, int k, const char *t)
{
    (void)t;
    if (ev == V_INIT) { pm_ent_nueva(&c.tmp, E_SPLINE); pide_spline(); return; }
    if (ev == V_PT) { pm_poli_vert(&c.tmp, x, y, 0); sig_pt(x, y); pide_spline(); return; }
    if (ev == V_OPC) {
        if (k == 0) { c.tmp.sub = 1; msg("Spline por puntos de control"); }
        else if (k == 1) { c.tmp.sub = 0; msg("Spline por puntos de ajuste"); }
        else if (k == 2 && c.tmp.nv >= 3) { c.tmp.cerrada = 1; ev = V_ENT; }
        else if (c.tmp.nv > 0) { c.tmp.nv--; if (c.tmp.nv) sig_pt(c.tmp.v[c.tmp.nv - 1].x, c.tmp.v[c.tmp.nv - 1].y); }
        if (ev != V_ENT) { pide_spline(); return; }
    }
    if (ev == V_ENT) {
        if (c.tmp.nv >= 2) { pm_ent_t e = c.tmp; c.tmp.v = NULL; c.tmp.nv = 0; nueva(&e); msg("Spline creada"); }
        fin();
    }
}

/* ============================================================ texto de varias líneas */
static double tm_alt = 2.5, tm_ancho = 0;
static int tm_hj, tm_vj;
static void pide_tm(void) { pide(ESP_PUNTO, "Punto de inserción del texto", "Altura,Height;Giro,Rotation;Justificar,Justify;Ancho,Width"); }
static void h_textom(int ev, double x, double y, int k, const char *t)
{
    char b[96];
    switch (c.paso) {
    case 0:
        if (ev == V_INIT) { c.n[1] = 0; pide_tm(); return; }
        if (ev == V_PT) { c.pt[0][0] = x; c.pt[0][1] = y; sig_pt(x, y); c.paso = 1; c.tmp.txt[0] = 0; pide(ESP_TEXTO, "Texto (una línea por Intro; línea vacía = terminar)", ""); }
        else if (ev == V_OPC) {
            if (k == 0) { c.paso = 5; formatar_texto(b, sizeof b, "Altura del texto <%s>", F(tm_alt)); pide(ESP_NUM, b, ""); }
            else if (k == 1) { c.paso = 6; pide(ESP_NUM, "Ángulo de giro", ""); num_ang = true; }
            else if (k == 2) { c.paso = 7; pide(ESP_OPC, "Justificación horizontal", "Izquierda,Left;Centro,Center;Derecha,Right"); }
            else { c.paso = 9; formatar_texto(b, sizeof b, "Ancho de ajuste, 0 = sin ajuste <%s>", F(tm_ancho)); pide(ESP_NUM, b, ""); }
        } else if (ev == V_ENT) fin();
        return;
    case 5: if (ev == V_NUM) { if (x <= 0) { err("La altura debe ser positiva"); return; } tm_alt = x; c.paso = 0; pide_tm(); } else if (ev == V_ENT) { c.paso = 0; pide_tm(); } return;
    case 6: if (ev == V_NUM) { c.n[1] = x; c.paso = 0; pide_tm(); } else if (ev == V_ENT) { c.paso = 0; pide_tm(); } return;
    case 7: if (ev == V_OPC) { tm_hj = k; c.paso = 8; pide(ESP_OPC, "Justificación vertical", "Abajo,Bottom;Medio,Middle;Arriba,Top"); } return;
    case 8: if (ev == V_OPC) { tm_vj = k; c.paso = 0; msg("Justificación fijada"); pide_tm(); } return;
    case 9: if (ev == V_NUM) { tm_ancho = x < 0 ? 0 : x; c.paso = 0; pide_tm(); } else if (ev == V_ENT) { c.paso = 0; pide_tm(); } return;
    case 1:
        if (ev == V_TXT && t && t[0]) {
            int n = (int)tam_texto(c.tmp.txt);
            if (n + (int)tam_texto(t) + 2 >= (int)sizeof c.tmp.txt) { err("El texto es demasiado largo"); return; }
            if (n) c.tmp.txt[n++] = '|';
            copia_texto(c.tmp.txt + n, t, sizeof c.tmp.txt - (size_t)n);
        } else if (ev == V_ENT) {
            if (c.tmp.txt[0]) {
                pm_ent_t e;
                pm_ent_nueva(&e, E_TEXTO);
                e.p[0] = c.pt[0][0]; e.p[1] = c.pt[0][1]; e.alt = tm_alt; e.giro = c.n[1] * PM_PI / 180;
                e.sub = (uint8_t)(tm_hj | (tm_vj << 2) | 16); e.a0 = tm_ancho;
                copia_texto(e.txt, c.tmp.txt, sizeof e.txt);
                nueva(&e);
                msg("Texto de varias líneas creado");
            }
            fin();
        }
        return;
    }
}

/* ============================================================ directriz */
static void pide_dir(void) { pide(ESP_PUNTO, c.tmp.nv ? "Siguiente punto (Intro = terminar)" : "Punta de la flecha", c.tmp.nv ? "Deshacer,Undo" : ""); }
static void h_directriz(int ev, double x, double y, int k, const char *t)
{
    (void)k;
    if (c.paso == 0) {
        if (ev == V_INIT) { pm_ent_nueva(&c.tmp, E_DIRECTRIZ); pide_dir(); return; }
        if (ev == V_PT) { pm_poli_vert(&c.tmp, x, y, 0); sig_pt(x, y); pide_dir(); }
        else if (ev == V_OPC) { if (c.tmp.nv > 0) c.tmp.nv--; pide_dir(); }
        else if (ev == V_ENT) {
            if (c.tmp.nv < 2) { err("Una directriz necesita al menos dos puntos"); fin(); return; }
            c.paso = 1; pide(ESP_TEXTO, "Texto de la anotación (Intro = sin texto)", "");
        }
        return;
    }
    if (ev == V_TXT || ev == V_ENT) {
        pm_ent_t e = c.tmp;
        c.tmp.v = NULL; c.tmp.nv = 0;
        e.alt = pm_cota_alt;
        if (ev == V_TXT && t) copia_texto(e.txt, t, sizeof e.txt);
        nueva(&e);
        msg("Directriz creada");
        fin();
    }
}

/* ============================================================ cotas continuas, en línea base y de coordenadas */
static void cota_ref(const pm_ent_t *e, double *ux, double *uy, double *nx, double *ny)
{
    if (e->sub == C_LIN_H) { *ux = e->p[2] >= e->p[0] ? 1 : -1; *uy = 0; *nx = 0; *ny = 1; }
    else if (e->sub == C_LIN_V) { *ux = 0; *uy = e->p[3] >= e->p[1] ? 1 : -1; *nx = 1; *ny = 0; }
    else {
        double d = gm_hypot(e->p[2] - e->p[0], e->p[3] - e->p[1]);
        if (d < PM_EPS) d = 1;
        *ux = (e->p[2] - e->p[0]) / d; *uy = (e->p[3] - e->p[1]) / d; *nx = -*uy; *ny = *ux;
    }
}
static bool cota_lineal_ok(int i) { return i >= 0 && i < pm_n && pm_ent[i].tipo == E_COTA && pm_ent[i].sub <= C_ALINEADA; }
static void cota_serie(int ev, double x, double y, int k, bool base)
{
    (void)k;
    if (c.paso == 0) {
        if (ev == V_INIT) {
            if (cota_lineal_ok(ult_cota)) { c.i[0] = ult_cota; c.paso = 1; pide(ESP_PUNTO, "Origen de la siguiente línea de referencia (Intro = terminar)", base ? "Seleccionar,Select" : "Seleccionar,Select"); }
            else pide(ESP_OBJ, "Designar la cota lineal de partida", "");
        } else if (ev == V_OBJ) {
            if (!cota_lineal_ok(k)) { err("Hay que designar una cota lineal, horizontal, vertical o alineada"); return; }
            c.i[0] = k; c.paso = 1; pide(ESP_PUNTO, "Origen de la siguiente línea de referencia (Intro = terminar)", "Seleccionar,Select");
        } else if (ev == V_ENT) fin();
        return;
    }
    if (ev == V_OPC) { c.paso = 0; pide(ESP_OBJ, "Designar la cota lineal de partida", ""); return; }
    if (ev == V_ENT) { msg("Serie de cotas terminada"); fin(); return; }
    if (ev != V_PT) return;
    if (!cota_lineal_ok(c.i[0])) { err("La cota de partida ya no existe"); fin(); return; }
    pm_ent_t prev = pm_ent[c.i[0]], e;
    double ux, uy, nx, ny;
    cota_ref(&prev, &ux, &uy, &nx, &ny);
    pm_ent_nueva(&e, E_COTA);
    e.sub = prev.sub; e.alt = prev.alt; e.capa = prev.capa; e.color = prev.color; e.ltipo = prev.ltipo;
    double off = (prev.p[4] - prev.p[0]) * nx + (prev.p[5] - prev.p[1]) * ny;
    if (base) {
        e.p[0] = prev.p[0]; e.p[1] = prev.p[1]; e.p[2] = x; e.p[3] = y;
        double alt = prev.alt > 0 ? prev.alt : pm_cota_alt, paso = 2.4 * alt, noff = off + (off >= 0 ? paso : -paso);
        e.p[4] = prev.p[0] + nx * noff; e.p[5] = prev.p[1] + ny * noff;
    } else {
        e.p[0] = prev.p[2]; e.p[1] = prev.p[3]; e.p[2] = x; e.p[3] = y;
        double offb = (prev.p[4] - prev.p[2]) * nx + (prev.p[5] - prev.p[3]) * ny;
        e.p[4] = x + nx * offb; e.p[5] = y + ny * offb;
    }
    int r = cota_nueva(&e);
    if (r < 0) return;
    ult_cota = r;
    sig_pt(x, y);
    if (!base) c.i[0] = r;                    /* continua: la nueva es la base de la siguiente; en línea base, siempre la primera... avanza el desplazamiento */
    else c.i[0] = r;
    char b[64], v[32];
    pm_fmt(pm_cota_valor(&pm_ent[r]), pm_cota_dec, v, sizeof v);
    formatar_texto(b, sizeof b, "Cota %s", v);
    msg(b);
}
static void h_cotacont(int ev, double x, double y, int k, const char *t) { (void)t; cota_serie(ev, x, y, k, false); }
static void h_cotabase(int ev, double x, double y, int k, const char *t) { (void)t; cota_serie(ev, x, y, k, true); }

static void h_cotacoord(int ev, double x, double y, int k, const char *t)
{
    (void)t;
    switch (c.paso) {
    case 0:
        if (ev == V_INIT) { pide(ESP_PUNTO, "Punto de la característica", ""); return; }
        if (ev == V_PT) { c.pt[0][0] = x; c.pt[0][1] = y; sig_pt(x, y); c.paso = 1; pide(ESP_PUNTO, "Fin de la directriz", "Xdato,Xdatum;Ydato,Ydatum"); }
        else if (ev == V_ENT) fin();
        return;
    case 1:
        if (ev == V_OPC) { c.f[0] = k == 0 ? 1 : 2; msg(k == 0 ? "Coordenada X" : "Coordenada Y"); pide(ESP_PUNTO, "Fin de la directriz", ""); return; }
        if (ev == V_PT) {
            pm_ent_t e;
            pm_ent_nueva(&e, E_COTA);
            e.sub = C_COORD;
            e.p[0] = c.pt[0][0]; e.p[1] = c.pt[0][1]; e.p[2] = x; e.p[3] = y;
            double dx = gm_abs(x - e.p[0]), dy = gm_abs(y - e.p[1]);
            e.a0 = c.f[0] == 1 ? 0 : c.f[0] == 2 ? 1 : (dy >= dx ? 0 : 1);        /* directriz vertical: coordenada X; horizontal: coordenada Y */
            if (cota_nueva(&e) >= 0) { ult_cota = pm_n - 1; msg("Cota de coordenada creada"); }
            c.paso = 0; pide(ESP_PUNTO, "Punto de la característica", "");
        } else if (ev == V_ENT) fin();
        return;
    }
}

/* ============================================================ nube de revisión */
static double nube_l = 0;
static void pide_nube(void) { pide(ESP_PUNTO, c.tmp.nv ? "Siguiente punto del contorno (Intro = cerrar)" : "Primer punto del contorno", c.tmp.nv ? "Longitud,Length;Deshacer,Undo" : "Longitud,Length"); }
static void h_nuberev(int ev, double x, double y, int k, const char *t)
{
    (void)t;
    if (c.paso == 1) { if (ev == V_NUM) { if (x <= 0) { err("La longitud debe ser positiva"); return; } nube_l = x; } c.paso = 0; pide_nube(); return; }
    if (ev == V_INIT) { pm_ent_nueva(&c.tmp, E_POLI); pide_nube(); return; }
    if (ev == V_PT) { pm_poli_vert(&c.tmp, x, y, 0); sig_pt(x, y); pide_nube(); return; }
    if (ev == V_OPC) {
        if (k == 0) { char b[64]; formatar_texto(b, sizeof b, "Longitud de los arcos (0 = automática) <%s>", F(nube_l)); c.paso = 1; pide(ESP_NUM, b, ""); }
        else { if (c.tmp.nv) c.tmp.nv--; pide_nube(); }
        return;
    }
    if (ev == V_ENT) {
        if (c.tmp.nv < 3) { err("La nube necesita al menos tres puntos"); fin(); return; }
        int n = c.tmp.nv;
        double per = 0, area2 = 0;
        for (int i = 0; i < n; i++) {
            int j = (i + 1) % n;
            per += gm_hypot(c.tmp.v[j].x - c.tmp.v[i].x, c.tmp.v[j].y - c.tmp.v[i].y);
            area2 += c.tmp.v[i].x * c.tmp.v[j].y - c.tmp.v[j].x * c.tmp.v[i].y;
        }
        double L = nube_l > 0 ? nube_l : per / (per / (bonito(20.0 / pm_ve)) > 8 ? per / bonito(20.0 / pm_ve) : 8);
        int m = (int)gm_floor(per / L + 0.5);
        if (m < 3) m = 3;
        if (m > PM_VERT_MAX - 2) m = PM_VERT_MAX - 2;
        L = per / m;
        pm_ent_t e;
        pm_ent_nueva(&e, E_POLI);
        int seg = 0;
        double acum = 0;
        for (int q = 0; q < m; q++) {
            double s = q * L;
            while (seg < n) {
                int j = (seg + 1) % n;
                double l = gm_hypot(c.tmp.v[j].x - c.tmp.v[seg].x, c.tmp.v[j].y - c.tmp.v[seg].y);
                if (s <= acum + l + 1e-9 || seg == n - 1) {
                    double u = l < PM_EPS ? 0 : (s - acum) / l;
                    pm_poli_vert(&e, c.tmp.v[seg].x + (c.tmp.v[j].x - c.tmp.v[seg].x) * u, c.tmp.v[seg].y + (c.tmp.v[j].y - c.tmp.v[seg].y) * u, area2 > 0 ? 0.55 : -0.55);
                    break;
                }
                acum += l; seg++;
            }
        }
        e.cerrada = 1;
        nueva(&e);
        msg("Nube de revisión creada");
        fin();
    }
}

/* ============================================================ arandela */
static double ar_di = 0, ar_de = 4;
static void h_arandela(int ev, double x, double y, int k, const char *t)
{
    (void)k; (void)t;
    char b[96];
    switch (c.paso) {
    case 0:
        if (ev == V_INIT) { formatar_texto(b, sizeof b, "Diámetro interior <%s>", F(ar_di)); pide(ESP_NUM, b, ""); return; }
        if (ev == V_NUM) { if (x < 0) { err("El diámetro no puede ser negativo"); return; } ar_di = x; }
        else if (ev != V_ENT) return;
        c.paso = 1; formatar_texto(b, sizeof b, "Diámetro exterior <%s>", F(ar_de)); pide(ESP_NUM, b, "");
        return;
    case 1:
        if (ev == V_NUM) { if (x <= ar_di) { err("El diámetro exterior debe ser mayor que el interior"); return; } ar_de = x; }
        else if (ev != V_ENT) return;
        if (ar_de <= ar_di) { err("El diámetro exterior debe ser mayor que el interior"); return; }
        c.paso = 2; pide(ESP_PUNTO, "Centro de la arandela (Intro = terminar)", "");
        return;
    case 2:
        if (ev == V_PT) {
            pm_ent_t e;
            pm_ent_nueva(&e, E_ARANDELA);
            e.p[0] = x; e.p[1] = y; e.r = ar_de / 2; e.a0 = ar_di / 2;
            nueva(&e);
            sig_pt(x, y);
            pide(ESP_PUNTO, "Centro de la arandela (Intro = terminar)", "");
        } else if (ev == V_ENT) fin();
        return;
    }
}

/* ============================================================ rectas infinitas y rayos */
static void xl_crear(bool rayo, double bx, double by, double dx, double dy)
{
    double l = gm_hypot(dx, dy);
    if (l < PM_EPS) { err("La dirección no puede ser nula"); return; }
    pm_ent_t e;
    pm_ent_nueva(&e, E_XLINEA);
    e.sub = rayo ? 1 : 0;
    e.p[0] = bx; e.p[1] = by; e.p[2] = dx / l; e.p[3] = dy / l;
    nueva(&e);
}
static void xl_generico(int ev, double x, double y, int k, bool rayo)
{
    /* c.f[0]: 0 por dos puntos, 1 horizontal, 2 vertical, 3 ángulo; c.n[0] = ángulo */
    const char *op = rayo ? "" : "Horizontal,Hor;Vertical,Ver;Angulo,Angle";
    switch (c.paso) {
    case 0:
        if (ev == V_INIT) { pide(ESP_PUNTO, rayo ? "Punto de inicio del rayo" : "Punto base", op); return; }
        if (ev == V_OPC) {
            if (k == 2) { c.paso = 5; pide(ESP_NUM, "Ángulo de la recta (grados)", ""); num_ang = true; num_pt = true; }
            else { c.f[0] = k == 0 ? 1 : 2; c.paso = 2; pide(ESP_PUNTO, "Punto de paso (Intro = terminar)", ""); }
        } else if (ev == V_PT) { c.pt[0][0] = x; c.pt[0][1] = y; sig_pt(x, y); c.paso = 1; pide(ESP_PUNTO, "Punto de paso (Intro = terminar)", ""); }
        else if (ev == V_ENT) fin();
        return;
    case 1:
        if (ev == V_PT) { xl_crear(rayo, c.pt[0][0], c.pt[0][1], x - c.pt[0][0], y - c.pt[0][1]); pide(ESP_PUNTO, "Punto de paso (Intro = terminar)", ""); }
        else if (ev == V_ENT) fin();
        return;
    case 2:
        if (ev == V_PT) {
            if (c.f[0] == 1) xl_crear(rayo, x, y, 1, 0); else if (c.f[0] == 2) xl_crear(rayo, x, y, 0, 1);
            else xl_crear(rayo, x, y, gm_cos(c.n[0] * PM_PI / 180), gm_sin(c.n[0] * PM_PI / 180));
            sig_pt(x, y);
            pide(ESP_PUNTO, "Punto de paso (Intro = terminar)", "");
        } else if (ev == V_ENT) fin();
        return;
    case 5:
        if (ev == V_NUM) { c.n[0] = x; c.f[0] = 3; c.paso = 2; pide(ESP_PUNTO, "Punto de paso (Intro = terminar)", ""); }
        else if (ev == V_ENT) fin();
        return;
    }
}
static void h_xlinea(int ev, double x, double y, int k, const char *t) { (void)t; xl_generico(ev, x, y, k, false); }
static void h_rayo(int ev, double x, double y, int k, const char *t) { (void)t; xl_generico(ev, x, y, k, true); }

/* ============================================================ bloques */
static int sel_indices(int *idx, int max)
{
    int n = 0;
    for (int i = 0; i < pm_n && n < max; i++) if (pm_ent[i].sel && pm_ent_editable(&pm_ent[i])) idx[n++] = i;
    return n;
}
static void lista_bloques(void)
{
    if (!pm_nblq) { msg("No hay bloques definidos"); return; }
    char b[160];
    b[0] = 0;
    for (int i = 0; i < pm_nblq; i++) { int n = (int)tam_texto(b); formatar_texto(b + n, sizeof b - (size_t)n, "%s%s (%d)", i ? ", " : "", pm_blq[i].nome, pm_blq[i].n); }
    msg(b);
}
/* «nombre resto»: el nombre es la primera palabra; lo demás se vuelve a alimentar a la orden. */
static void nombre_y_resto(const char *t, char *nom, int max_n, char *resto, int max_r)
{
    const char *p = sin_espacios(t);
    int n = 0;
    while (*p && *p != ' ' && n < max_n - 1) nom[n++] = *p++;
    nom[n] = 0;
    while (*p && *p != ' ') p++;
    copia_texto(resto, sin_espacios(p), (size_t)max_r);
}
static void h_bloque(int ev, double x, double y, int k, const char *t)
{
    (void)k;
    switch (c.paso) {
    case 0:
        if (ev == V_INIT) { pide(ESP_TEXTO, "Nombre del bloque", ""); return; }
        if (ev == V_TXT && t && t[0]) {
            char nom[32], resto[200];
            nombre_y_resto(t, nom, sizeof nom, resto, sizeof resto);
            copia_texto(c.args, nom, sizeof c.args);
            c.i[1] = pm_blq_buscar(nom) >= 0;
            c.paso = 1;
            pide(ESP_PUNTO, c.i[1] ? "El bloque existe y se redefinirá. Punto base" : "Punto base", "");
            if (resto[0]) pm_orden(resto);
        } else if (ev == V_ENT) fin();
        return;
    case 1:
        if (ev == V_PT) { c.pt[0][0] = x; c.pt[0][1] = y; sig_pt(x, y); c.paso = 2; pide(ESP_SEL, "Designar los objetos del bloque", ""); }
        else if (ev == V_ENT) fin();
        return;
    case 2:
        if (ev == V_SEL) {
            int idx[PM_BLQ_ENT + 1];
            int n = sel_indices(idx, PM_BLQ_ENT);
            if (n < 1) { err("No hay objetos designados"); return; }
            int b = pm_blq_definir(c.args, c.pt[0][0], c.pt[0][1], idx, n, true);
            if (b < 0) { err(pm_erro); fin(); return; }
            pm_ent_t ins;
            pm_ent_nueva(&ins, E_INSERT);
            copia_texto(ins.txt, pm_blq[b].nome, sizeof ins.txt);
            ins.p[0] = c.pt[0][0]; ins.p[1] = c.pt[0][1]; ins.r = 1;
            nueva(&ins);
            char m[96];
            formatar_texto(m, sizeof m, "Bloque %s %s con %d objetos", pm_blq[b].nome, c.i[1] ? "redefinido" : "creado", pm_blq[b].n);
            msg(m);
            fin();
        } else if (ev == V_ENT) fin();
        return;
    }
    (void)y;
}

static double ins_esc = 1, ins_giro = 0;
static int ins_ref = 0;
static void pide_inserta(void)
{
    char b[96];
    formatar_texto(b, sizeof b, "Punto de inserción de %s (escala %s, giro %s)", c.args, F(ins_esc), F(ins_giro));
    pide(ESP_PUNTO, b, "Escala,Scale;Giro,Rotation;Reflejo,Mirror");
}
static void h_inserta(int ev, double x, double y, int k, const char *t)
{
    switch (c.paso) {
    case 0:
        if (ev == V_INIT) { ins_esc = 1; ins_giro = 0; ins_ref = 0; lista_bloques(); pide(ESP_TEXTO, "Nombre del bloque", ""); return; }
        if (ev == V_TXT && t && t[0]) {
            char nom[32], resto[200];
            nombre_y_resto(t, nom, sizeof nom, resto, sizeof resto);
            int b = pm_blq_buscar(nom);
            if (b < 0) { err("Ese bloque no existe (BLOQUES para ver la lista)"); return; }
            copia_texto(c.args, pm_blq[b].nome, sizeof c.args);
            c.paso = 1; pide_inserta();
            if (resto[0]) pm_orden(resto);
        } else if (ev == V_ENT) fin();
        return;
    case 1:
        if (ev == V_PT) {
            pm_ent_t e;
            pm_ent_nueva(&e, E_INSERT);
            copia_texto(e.txt, c.args, sizeof e.txt);
            e.p[0] = x; e.p[1] = y; e.r = ins_esc; e.giro = ins_giro * PM_PI / 180; e.sub = (uint8_t)(ins_ref & 1);
            nueva(&e);
            sig_pt(x, y);
            msg("Bloque insertado");
            fin();
        } else if (ev == V_OPC) {
            if (k == 0) { c.paso = 2; pide(ESP_NUM, "Factor de escala", ""); }
            else if (k == 1) { c.paso = 3; pide(ESP_NUM, "Ángulo de giro (grados)", ""); num_ang = true; }
            else { ins_ref = !ins_ref; msg(ins_ref ? "Reflejo activado" : "Reflejo desactivado"); pide_inserta(); }
        } else if (ev == V_ENT) fin();
        return;
    case 2: if (ev == V_NUM && x > 0) { ins_esc = x; c.paso = 1; pide_inserta(); } else if (ev == V_ENT) { c.paso = 1; pide_inserta(); } else if (ev == V_NUM) err("La escala debe ser positiva"); return;
    case 3: if (ev == V_NUM) { ins_giro = x; c.paso = 1; pide_inserta(); } else if (ev == V_ENT) { c.paso = 1; pide_inserta(); } return;
    }
    (void)y;
}

static void h_bloqueedit(int ev, double x, double y, int k, const char *t)
{
    (void)x; (void)y; (void)k;
    if (ev == V_INIT) { lista_bloques(); pide(ESP_TEXTO, "Bloque que se quiere editar", ""); return; }
    if (ev == V_TXT && t && t[0]) {
        char nom[32];
        copia_texto(nom, t, sizeof nom);
        for (int i = (int)tam_texto(nom) - 1; i >= 0 && nom[i] == ' '; i--) nom[i] = 0;
        int b = pm_blq_buscar(nom);
        if (b < 0) { err("Ese bloque no existe"); return; }
        pm_sel_todo(false);
        for (int i = 0; i < pm_blq[b].n; i++) { int r = pm_anadir(&pm_blq[b].e[i]); if (r >= 0) pm_ent[r].sel = 1; }
        char m[160];
        formatar_texto(m, sizeof m, "Copia del bloque %s en el dibujo (punto base %s,%s). Edítala y redefine con BLOQUE %s", pm_blq[b].nome, F(pm_blq[b].bx), F(pm_blq[b].by), pm_blq[b].nome);
        msg(m);
        mantener_sel = true;
        fin();
    } else if (ev == V_ENT) fin();
}
static void h_bloques(int ev, double x, double y, int k, const char *t)
{
    (void)x; (void)y; (void)k; (void)t;
    if (ev == V_INIT) {
        const char *p = c.args;
        char sub[16];
        if (tok(&p, sub, sizeof sub) && (prefijo(sub, "BORRAR") || prefijo(sub, "DELETE") || prefijo(sub, "PURGA"))) {
            p = sin_espacios(p);
            int b = pm_blq_buscar(p);
            if (b < 0) err("Ese bloque no existe");
            else {
                bool uso = false;
                for (int i = 0; i < pm_n; i++) if (pm_ent[i].tipo == E_INSERT && pm_blq_buscar(pm_ent[i].txt) == b) uso = true;
                if (uso) err("El bloque tiene inserciones en el dibujo: explótalas o bórralas antes");
                else { pm_blq_borrar(b); msg("Bloque borrado"); }
            }
        } else lista_bloques();
    }
    fin();
}

/* ============================================================ estirar */
static bool vent_ok;
static double vent[4];
static void h_estirar(int ev, double x, double y, int k, const char *t)
{
    (void)k; (void)t;
    switch (c.paso) {
    case 0:
        if (ev == V_INIT) { vent_ok = false; pide(ESP_SEL, "Designar con una captura (de derecha a izquierda) lo que se quiere estirar", ""); return; }
        if (ev == V_SEL) { if (!pm_sel_contar()) { err("No hay objetos designados"); return; } c.paso = 1; pide(ESP_PUNTO, "Punto base o desplazamiento", ""); }
        return;
    case 1: if (ev == V_PT) { c.pt[0][0] = x; c.pt[0][1] = y; sig_pt(x, y); c.paso = 2; pide(ESP_PUNTO, "Segundo punto del desplazamiento (Intro = el primero es el desplazamiento)", ""); } return;
    case 2:
        if (ev == V_PT || ev == V_ENT) {
            double dx = ev == V_PT ? x - c.pt[0][0] : c.pt[0][0], dy = ev == V_PT ? y - c.pt[0][1] : c.pt[0][1];
            double w[4] = { -1e15, -1e15, 1e15, 1e15 };
            if (vent_ok) { for (int i = 0; i < 4; i++) w[i] = vent[i]; }
            int r = pm_estirar(w[0], w[1], w[2], w[3], dx, dy);
            if (r < 0) err(pm_erro); else { char b[64]; formatar_texto(b, sizeof b, "%d objetos estirados", r); msg(b); }
            fin();
        }
        return;
    }
}

/* ============================================================ partir y unir */
static void h_parte(int ev, double x, double y, int k, const char *t)
{
    (void)t;
    switch (c.paso) {
    case 0:
        if (ev == V_INIT) { pide(ESP_OBJ, "Designar objeto (el punto designado es el primero de la rotura)", ""); return; }
        if (ev == V_OBJ) { c.i[0] = k; c.pt[0][0] = x; c.pt[0][1] = y; sig_pt(x, y); c.paso = 1; pide(ESP_PUNTO, "Segundo punto de rotura (@ = en un solo punto)", "Primero,First"); }
        else if (ev == V_ENT) fin();
        return;
    case 1:
        if (ev == V_OPC) { c.paso = 2; pide(ESP_PUNTO, "Primer punto de rotura", ""); return; }
        if (ev == V_PT) {
            bool uno = gm_hypot(x - c.pt[0][0], y - c.pt[0][1]) < 1e-9;
            if (pm_partir(c.i[0], c.pt[0][0], c.pt[0][1], x, y, uno) < 0) err(pm_erro); else msg(uno ? "Objeto partido en un punto" : "Objeto partido");
            fin();
        } else if (ev == V_ENT) fin();
        return;
    case 2:
        if (ev == V_PT) { c.pt[0][0] = x; c.pt[0][1] = y; c.paso = 1; pide(ESP_PUNTO, "Segundo punto de rotura (@ = en un solo punto)", ""); }
        return;
    }
}
static void h_partep(int ev, double x, double y, int k, const char *t)
{
    (void)t;
    if (c.paso == 0) {
        if (ev == V_INIT) { pide(ESP_OBJ, "Designar objeto que se parte", ""); return; }
        if (ev == V_OBJ) { c.i[0] = k; c.paso = 1; pide(ESP_PUNTO, "Punto de rotura", ""); }
        else if (ev == V_ENT) fin();
        return;
    }
    if (ev == V_PT) { if (pm_partir(c.i[0], x, y, x, y, true) < 0) err(pm_erro); else msg("Objeto partido en un punto"); fin(); }
    else if (ev == V_ENT) fin();
}
static void h_unir(int ev, double x, double y, int k, const char *t)
{
    (void)x; (void)y; (void)k; (void)t;
    if (ev == V_INIT) { pide(ESP_SEL, "Designar objetos que se unen", ""); return; }
    if (ev != V_SEL) return;
    int idx[64];
    int n = sel_indices(idx, 64);
    int r = pm_unir(idx, n);
    if (r < 0) err(pm_erro); else msg("Objetos unidos");
    fin();
}

/* ============================================================ alargar por longitud */
static int lg_modo;
static double lg_val = 0;
static void pide_lg(void) { pide(ESP_OBJ, "Designar objeto", "Incremento,Delta;Porcentaje,Percent;Total;Dinamico,Dynamic"); }
static void h_longitud(int ev, double x, double y, int k, const char *t)
{
    (void)t;
    char b[96];
    switch (c.paso) {
    case 0:
        if (ev == V_INIT) {
            if (pm_sel_contar() == 0 || true) { lg_modo = 0; }
            pide_lg(); return;
        }
        if (ev == V_OPC) {
            lg_modo = k;
            if (k == 3) { msg("Modo dinámico: designa el objeto y luego el nuevo extremo"); pide_lg(); return; }
            c.paso = 1;
            formatar_texto(b, sizeof b, k == 0 ? "Incremento de longitud <%s>" : k == 1 ? "Porcentaje de la longitud <%s>" : "Longitud total <%s>", F(lg_val));
            pide(ESP_NUM, b, "");
        } else if (ev == V_OBJ) {
            if (lg_modo == 3) { c.i[0] = k; c.pt[0][0] = x; c.pt[0][1] = y; c.paso = 2; pide(ESP_PUNTO, "Nuevo extremo", ""); return; }
            if (pm_longitud(k, x, y, lg_modo, lg_val) < 0) err(pm_erro); else msg("Objeto alargado");
            pide_lg();
        } else if (ev == V_ENT) fin();
        return;
    case 1:
        if (ev == V_NUM) { lg_val = x; c.paso = 0; pide_lg(); }
        else if (ev == V_ENT) { c.paso = 0; pide_lg(); }
        return;
    case 2:
        if (ev == V_PT) { if (pm_longitud_dinamica(c.i[0], c.pt[0][0], c.pt[0][1], x, y) < 0) err(pm_erro); else msg("Objeto alargado"); c.paso = 0; pide_lg(); }
        else if (ev == V_ENT) { c.paso = 0; pide_lg(); }
        return;
    }
    (void)y;
}

/* ============================================================ alinear, invertir, ordenar */
static void h_alinear(int ev, double x, double y, int k, const char *t)
{
    (void)t; (void)k;
    switch (c.paso) {
    case 0:
        if (ev == V_INIT) { pide(ESP_SEL, "Designar objetos", ""); return; }
        if (ev == V_SEL) { c.paso = 1; pide(ESP_PUNTO, "Primer punto de origen", ""); }
        return;
    case 1: if (ev == V_PT) { c.pt[0][0] = x; c.pt[0][1] = y; sig_pt(x, y); c.paso = 2; pide(ESP_PUNTO, "Primer punto de destino", ""); } return;
    case 2: if (ev == V_PT) { c.pt[1][0] = x; c.pt[1][1] = y; sig_pt(x, y); c.paso = 3; pide(ESP_PUNTO, "Segundo punto de origen (Intro = solo desplazar)", ""); } return;
    case 3:
        if (ev == V_PT) { c.pt[2][0] = x; c.pt[2][1] = y; c.paso = 4; pide(ESP_PUNTO, "Segundo punto de destino", ""); }
        else if (ev == V_ENT) { int r = pm_alinear(c.pt[0][0], c.pt[0][1], c.pt[1][0], c.pt[1][1], false, 0, 0, 0, 0, false); if (r < 0) err(pm_erro); else msg("Objetos alineados"); fin(); }
        return;
    case 4: if (ev == V_PT) { c.pt[3][0] = x; c.pt[3][1] = y; c.paso = 5; pide(ESP_OPC, "¿Escalar los objetos según los puntos de alineación?", "Si,Yes;No"); } return;
    case 5:
        if (ev == V_OPC || ev == V_ENT) {
            int r = pm_alinear(c.pt[0][0], c.pt[0][1], c.pt[1][0], c.pt[1][1], true, c.pt[2][0], c.pt[2][1], c.pt[3][0], c.pt[3][1], ev == V_OPC && k == 0);
            if (r < 0) err(pm_erro); else msg("Objetos alineados");
            fin();
        }
        return;
    }
}
static void h_invertir(int ev, double x, double y, int k, const char *t)
{
    (void)x; (void)y; (void)k; (void)t;
    if (ev == V_INIT) { pide(ESP_SEL, "Designar objetos", ""); return; }
    if (ev != V_SEL) return;
    int n = 0;
    for (int i = 0; i < pm_n; i++) if (pm_ent[i].sel && pm_invertir(i) >= 0) n++;
    char b[48];
    formatar_texto(b, sizeof b, "%d objetos invertidos", n);
    msg(b);
    fin();
}
static void h_ordenar(int ev, double x, double y, int k, const char *t)
{
    (void)x; (void)y; (void)t;
    if (ev == V_INIT) { pide(ESP_SEL, "Designar objetos", ""); return; }
    if (c.paso == 0 && ev == V_SEL) { if (!pm_sel_contar()) { err("No hay objetos designados"); return; } c.paso = 1; pide(ESP_OPC, "Orden de dibujo", "Delante,Front;Detras,Back"); return; }
    if (c.paso == 1 && ev == V_OPC) {
        int n = pm_orden_dibujo(k == 0);
        char b[64];
        formatar_texto(b, sizeof b, "%d objetos llevados %s", n, k == 0 ? "delante" : "detrás");
        msg(b);
        fin();
    }
}

/* ============================================================ dividir y graduar */
static void h_dividir_gen(int ev, double x, double y, int k, const char *t, bool graduar)
{
    (void)x; (void)y;
    char b[96];
    switch (c.paso) {
    case 0:
        if (ev == V_INIT) { c.i[1] = -1; pide(ESP_OBJ, graduar ? "Designar el objeto que se gradúa" : "Designar el objeto que se divide", ""); return; }
        if (ev == V_OBJ) { c.i[0] = k; c.paso = 1; pide(ESP_NUM, graduar ? "Longitud del segmento" : "Número de segmentos", "Bloque,Block"); }
        else if (ev == V_ENT) fin();
        return;
    case 1:
        if (ev == V_OPC) { c.paso = 2; lista_bloques(); pide(ESP_TEXTO, "Nombre del bloque", ""); return; }
        if (ev == V_NUM) {
            int r = graduar ? pm_divide(c.i[0], 0, x, c.i[1], c.f[1]) : pm_divide(c.i[0], (int)x, 0, c.i[1], c.f[1]);
            if (r < 0) err(pm_erro); else { formatar_texto(b, sizeof b, "%d %s creados", r, c.i[1] >= 0 ? "bloques" : "puntos"); msg(b); }
            fin();
        } else if (ev == V_ENT) fin();
        return;
    case 2:
        if (ev == V_TXT && t && t[0]) {
            int bq = pm_blq_buscar(t);
            if (bq < 0) { err("Ese bloque no existe"); return; }
            c.i[1] = bq; c.paso = 3; pide(ESP_OPC, "¿Alinear los bloques con el objeto?", "Si,Yes;No");
        } else if (ev == V_ENT) fin();
        return;
    case 3:
        if (ev == V_OPC || ev == V_ENT) { c.f[1] = (ev == V_OPC && k == 0) ? 1 : 0; c.paso = 1; pide(ESP_NUM, graduar ? "Longitud del segmento" : "Número de segmentos", ""); }
        return;
    }
}
static void h_divide(int ev, double x, double y, int k, const char *t) { h_dividir_gen(ev, x, y, k, t, false); }
static void h_gradua(int ev, double x, double y, int k, const char *t) { h_dividir_gen(ev, x, y, k, t, true); }

/* ============================================================ selección rápida y aislar */
static int tipo_de_nombre(const char *s)
{
    static const struct { const char *n; int t; } T[] = {
        { "PUNTO", E_PUNTO }, { "POINT", E_PUNTO }, { "LINEA", E_LINEA }, { "LINE", E_LINEA }, { "CIRCULO", E_CIRCULO }, { "CIRCLE", E_CIRCULO },
        { "ARCO", E_ARCO }, { "ARC", E_ARCO }, { "POLILINEA", E_POLI }, { "PLINEA", E_POLI }, { "POLYLINE", E_POLI }, { "PLINE", E_POLI }, { "TEXTO", E_TEXTO }, { "TEXT", E_TEXTO },
        { "COTA", E_COTA }, { "DIMENSION", E_COTA }, { "SOMBREADO", E_SOMBRA }, { "HATCH", E_SOMBRA }, { "ELIPSE", E_ELIPSE }, { "ELLIPSE", E_ELIPSE },
        { "SPLINE", E_SPLINE }, { "BLOQUE", E_INSERT }, { "INSERCION", E_INSERT }, { "INSERT", E_INSERT }, { "XLINEA", E_XLINEA }, { "XLINE", E_XLINEA }, { "RAYO", E_XLINEA }, { "RAY", E_XLINEA },
        { "DIRECTRIZ", E_DIRECTRIZ }, { "LEADER", E_DIRECTRIZ }, { "ARANDELA", E_ARANDELA }, { "DONUT", E_ARANDELA },
    };
    for (unsigned i = 0; i < sizeof T / sizeof T[0]; i++) if (prefijo(s, T[i].n)) return T[i].t;
    return -1;
}
static int color_de_nombre(const char *s, int32_t *rgb)
{
    static const struct { const char *n, *e; int a; } C[] = { { "ROJO", "RED", 1 }, { "AMARILLO", "YELLOW", 2 }, { "VERDE", "GREEN", 3 }, { "CIAN", "CYAN", 4 }, { "AZUL", "BLUE", 5 }, { "MAGENTA", "MAGENTA", 6 }, { "BLANCO", "WHITE", 7 } };
    if (s[0] >= '0' && s[0] <= '9') { int a = (int)pm_atof(s, NULL); if (a >= 1 && a <= 255) { *rgb = (int32_t)pm_aci_color(a); return 1; } return 0; }
    for (unsigned i = 0; i < sizeof C / sizeof C[0]; i++) if (prefijo(s, C[i].n) || prefijo(s, C[i].e)) { *rgb = (int32_t)pm_aci_color(C[i].a); return 1; }
    return 0;
}

static int sq_tipo = -1, sq_capa = -1, sq_color_on;
static int32_t sq_color;
static void pide_sq(void) { pide(ESP_OPC, "Criterio (Intro = seleccionar)", "Tipo,Type;Capa,Layer;Color;Todo,All"); }
static void h_selecrapida(int ev, double x, double y, int k, const char *t)
{
    (void)x; (void)y;
    switch (c.paso) {
    case 0:
        if (ev == V_INIT) { sq_tipo = -1; sq_capa = -1; sq_color_on = 0; pide_sq(); return; }
        if (ev == V_OPC) {
            if (k == 3) { sq_tipo = -1; sq_capa = -1; sq_color_on = 0; msg("Sin criterios: se designan todos los objetos"); pide_sq(); return; }
            c.i[0] = k; c.paso = 1; pide(ESP_TEXTO, k == 0 ? "Tipo de objeto (LINEA, CIRCULO, ARCO, POLILINEA, TEXTO, COTA, ELIPSE...)" : k == 1 ? "Nombre de la capa" : "Color (1-255 o nombre)", "");
        } else if (ev == V_ENT) {
            int n = pm_selec_rapida(sq_tipo, sq_capa, sq_color_on, sq_color, false);
            char b[64];
            formatar_texto(b, sizeof b, "%d objetos designados", n);
            msg(b);
            mantener_sel = true;
            fin();
        }
        return;
    case 1:
        if (ev == V_TXT && t && t[0]) {
            if (c.i[0] == 0) { int tp = tipo_de_nombre(t); if (tp < 0) { err("Tipo desconocido"); return; } sq_tipo = tp; }
            else if (c.i[0] == 1) { int cp = pm_capa_buscar(t); if (cp < 0) { err("Esa capa no existe"); return; } sq_capa = cp; }
            else { int32_t rgb; if (!color_de_nombre(t, &rgb)) { err("Color no válido"); return; } sq_color = rgb; sq_color_on = 1; }
            c.paso = 0; pide_sq();
        } else if (ev == V_ENT) { c.paso = 0; pide_sq(); }
        return;
    }
}
static void h_seleccionar(int ev, double x, double y, int k, const char *t)
{
    (void)x; (void)y; (void)k; (void)t;
    if (ev == V_INIT) { pide(ESP_SEL, "Designar objetos", ""); return; }
    if (ev == V_SEL) { char b[48]; formatar_texto(b, sizeof b, "%d objetos designados", pm_sel_contar()); msg(b); mantener_sel = true; fin(); }
}
static void h_aislar(int ev, double x, double y, int k, const char *t)
{
    (void)x; (void)y; (void)k; (void)t;
    if (ev == V_INIT) { pide(ESP_SEL, "Designar objetos cuyas capas se aíslan", ""); return; }
    if (ev != V_SEL) return;
    int r = pm_aislar(true);
    if (r < 0) err(pm_erro); else { char b[64]; formatar_texto(b, sizeof b, "%d capas ocultas (FINAISLAR las restaura)", r); msg(b); }
    fin();
}
static void h_finaislar(int ev, double x, double y, int k, const char *t)
{
    (void)x; (void)y; (void)k; (void)t;
    if (ev == V_INIT) { if (pm_aislar(false)) msg("Capas restauradas"); else err("No hay capas aisladas"); }
    fin();
}

/* ============================================================ consulta: área, id, medir */
static void fmt_u(double v, char *s, int max) { if (pm_uni_fmt) pm_fmt_u(v, s, max); else pm_fmt(v, 4, s, max); }
static void h_area(int ev, double x, double y, int k, const char *t)
{
    (void)t;
    char b[160], a[32], p[32], tt[32];
    /* c.i[0] modo: 0 puntos, 1 objeto, 2 sumar (puntos), 3 restar (puntos), 4 sumar objeto, 5 restar objeto; c.n[0] = total */
    switch (c.paso) {
    case 0:
        if (ev == V_INIT) { pm_ent_nueva(&c.tmp, E_POLI); pide(ESP_PUNTO, "Primer punto", "Objeto,Object;Sumar,Add;Restar,Subtract"); return; }
        if (ev == V_OPC) {
            if (k == 0) { c.i[0] = 1; c.paso = 2; pide(ESP_OBJ, "Designar objeto", "Sumar,Add;Restar,Subtract"); }
            else { c.i[0] = k == 1 ? 2 : 3; c.paso = 1; c.f[0] = k == 1 ? 1 : -1; pide(ESP_PUNTO, "Primer punto", "Objeto,Object"); }
        } else if (ev == V_PT) { pm_poli_vert(&c.tmp, x, y, 0); sig_pt(x, y); c.paso = 1; pide(ESP_PUNTO, "Siguiente punto (Intro = calcular)", ""); }
        else if (ev == V_ENT) fin();
        return;
    case 1:
        if (ev == V_PT) { pm_poli_vert(&c.tmp, x, y, 0); sig_pt(x, y); pide(ESP_PUNTO, "Siguiente punto (Intro = calcular)", ""); }
        else if (ev == V_OPC) { c.paso = 2; pide(ESP_OBJ, "Designar objeto", "Sumar,Add;Restar,Subtract"); }
        else if (ev == V_ENT) {
            int n = c.tmp.nv;
            if (n < 3) { err("Hacen falta al menos tres puntos"); fin(); return; }
            double xs[PM_VERT_MAX], ys[PM_VERT_MAX], per = 0;
            for (int i = 0; i < n; i++) { xs[i] = c.tmp.v[i].x; ys[i] = c.tmp.v[i].y; per += gm_hypot(c.tmp.v[(i + 1) % n].x - xs[i], c.tmp.v[(i + 1) % n].y - ys[i]); }
            double ar = pm_poli_area(xs, ys, n);
            pm_fmt_area(ar, a, sizeof a); fmt_u(per, p, sizeof p);
            if (c.f[0] != 0) {
                c.n[0] += c.f[0] * ar;
                pm_fmt_area(c.n[0], tt, sizeof tt);
                formatar_texto(b, sizeof b, "Área = %s, perímetro = %s. Área total = %s", a, p, tt);
                msg(b);
                c.tmp.nv = 0;
                c.paso = 0; pide(ESP_PUNTO, c.f[0] > 0 ? "Primer punto (modo sumar)" : "Primer punto (modo restar)", "Objeto,Object;Sumar,Add;Restar,Subtract");
                return;
            }
            formatar_texto(b, sizeof b, "Área = %s, perímetro = %s", a, p);
            msg(b);
            fin();
        }
        return;
    case 2:
        if (ev == V_OPC) { c.f[0] = k == 0 ? 1 : -1; msg(k == 0 ? "Modo sumar" : "Modo restar"); pide(ESP_OBJ, "Designar objeto", "Sumar,Add;Restar,Subtract"); return; }
        if (ev == V_OBJ) {
            double ar = pm_ent_area(k), per = pm_ent_largo(k);
            if (ar < 0) { err("Ese objeto no tiene área (usa un contorno cerrado)"); return; }
            pm_fmt_area(ar, a, sizeof a); fmt_u(per, p, sizeof p);
            if (c.f[0] != 0) {
                c.n[0] += c.f[0] * ar;
                pm_fmt_area(c.n[0], tt, sizeof tt);
                formatar_texto(b, sizeof b, "Área = %s, perímetro = %s. Área total = %s", a, p, tt);
                msg(b);
                pide(ESP_OBJ, "Designar objeto (Intro = terminar)", "Sumar,Add;Restar,Subtract");
                return;
            }
            formatar_texto(b, sizeof b, "Área = %s, perímetro = %s", a, p);
            msg(b);
            fin();
        } else if (ev == V_ENT) fin();
        return;
    }
}
static void h_id(int ev, double x, double y, int k, const char *t)
{
    (void)k; (void)t;
    if (ev == V_INIT) { pide(ESP_PUNTO, "Punto", ""); return; }
    if (ev == V_PT) {
        char b[96], fx[32], fy[32];
        fmt_u(x, fx, sizeof fx); fmt_u(y, fy, sizeof fy);
        formatar_texto(b, sizeof b, "X = %s, Y = %s", fx, fy);
        msg(b);
        sig_pt(x, y);
        fin();
    } else if (ev == V_ENT) fin();
}
static void h_radiogeo(int ev, double x, double y, int k, const char *t)
{
    (void)x; (void)y; (void)t;
    if (ev == V_INIT) { pide(ESP_OBJ, "Designar un arco, círculo o arandela", ""); return; }
    if (ev == V_OBJ) {
        const pm_ent_t *e = &pm_ent[k];
        char b[96], r[32], d[32];
        if (e->tipo != E_CIRCULO && e->tipo != E_ARCO && e->tipo != E_ARANDELA) { err("Hace falta un arco, un círculo o una arandela"); return; }
        fmt_u(e->r, r, sizeof r); fmt_u(2 * e->r, d, sizeof d);
        formatar_texto(b, sizeof b, "Radio = %s, diámetro = %s", r, d);
        msg(b);
        fin();
    } else if (ev == V_ENT) fin();
}
static void h_angulogeo(int ev, double x, double y, int k, const char *t)
{
    (void)t;
    if (c.paso == 0) {
        if (ev == V_INIT) { pide(ESP_OBJ, "Designar la primera línea", ""); return; }
        if (ev == V_OBJ) { if (pm_ent[k].tipo != E_LINEA) { err("Hace falta una línea"); return; } c.i[0] = k; c.paso = 1; pide(ESP_OBJ, "Designar la segunda línea", ""); }
        else if (ev == V_ENT) fin();
        return;
    }
    if (ev == V_OBJ) {
        if (pm_ent[k].tipo != E_LINEA) { err("Hace falta una línea"); return; }
        const pm_ent_t *a = &pm_ent[c.i[0]], *b2 = &pm_ent[k];
        double a1 = pm_ang(a->p[2] - a->p[0], a->p[3] - a->p[1]), a2 = pm_ang(b2->p[2] - b2->p[0], b2->p[3] - b2->p[1]);
        double d = pm_angnorm(a2 - a1);
        if (d > PM_PI) d = 2 * PM_PI - d;
        char b[96], s[40];
        pm_fmt_ang(d, s, sizeof s);
        formatar_texto(b, sizeof b, "Ángulo = %s", s);
        msg(b);
        fin();
    } else if (ev == V_ENT) fin();
    (void)x; (void)y;
}
static void h_medirgeom(int ev, double x, double y, int k, const char *t)
{
    (void)x; (void)y; (void)t;
    if (ev == V_INIT) { pide(ESP_OPC, "Medir", "Distancia,Distance;Radio,Radius;Angulo,Angle;Area"); return; }
    if (ev == V_OPC) {
        const char *n = k == 0 ? "DIST" : k == 1 ? "RADIOGEO" : k == 2 ? "ANGULOGEO" : "AREA";
        pm_iniciar_orden(n);
    } else if (ev == V_ENT) fin();
}

/* ============================================================ vistas, grosor, escala de tipo de línea, unidades, rastreo */
static void h_vista(int ev, double x, double y, int k, const char *t)
{
    (void)x; (void)y; (void)k; (void)t;
    if (ev == V_INIT) {
        const char *p = c.args;
        char sub[16], nom[32];
        tok(&p, sub, sizeof sub);
        p = sin_espacios(p);
        copia_texto(nom, p, sizeof nom);
        for (int i = (int)tam_texto(nom) - 1; i >= 0 && nom[i] == ' '; i--) nom[i] = 0;
        int b = -1;
        for (int i = 0; i < pm_nvistas; i++) if (compara_texto(pm_vistas[i].nome, nom) == 0) b = i;
        if (!sub[0] || prefijo(sub, "LISTA") || prefijo(sub, "LIST")) {
            if (!pm_nvistas) msg("No hay vistas con nombre");
            else { char l[160]; l[0] = 0; for (int i = 0; i < pm_nvistas; i++) { int n = (int)tam_texto(l); formatar_texto(l + n, sizeof l - (size_t)n, "%s%s", i ? ", " : "", pm_vistas[i].nome); } msg(l); }
        } else if (!nom[0]) err("VISTA GUARDAR|RESTAURAR|BORRAR nombre");
        else if (prefijo(sub, "GUARDAR") || prefijo(sub, "SAVE") || prefijo(sub, "NUEVA") || prefijo(sub, "NEW")) {
            if (b < 0) { if (pm_nvistas >= PM_VISTAS_MAX) { err("Demasiadas vistas"); fin(); return; } b = pm_nvistas++; copia_texto(pm_vistas[b].nome, nom, sizeof pm_vistas[b].nome); }
            pm_vistas[b].cx = pm_vcx; pm_vistas[b].cy = pm_vcy; pm_vistas[b].e = pm_ve;
            msg("Vista guardada");
        } else if (prefijo(sub, "RESTAURAR") || prefijo(sub, "RESTORE")) {
            if (b < 0) err("Esa vista no existe"); else { pm_vista_guardar(); pm_vcx = pm_vistas[b].cx; pm_vcy = pm_vistas[b].cy; pm_ve = pm_vistas[b].e; msg("Vista restaurada"); }
        } else if (prefijo(sub, "BORRAR") || prefijo(sub, "DELETE")) {
            if (b < 0) err("Esa vista no existe"); else { memmove(&pm_vistas[b], &pm_vistas[b + 1], (size_t)(pm_nvistas - b - 1) * sizeof pm_vistas[0]); pm_nvistas--; msg("Vista borrada"); }
        } else err("VISTA GUARDAR|RESTAURAR|BORRAR|LISTA nombre");
    }
    fin();
}
static void h_grosor(int ev, double x, double y, int k, const char *t)
{
    (void)x; (void)y; (void)k; (void)t;
    if (ev == V_INIT) {
        const char *p = sin_espacios(c.args);
        char b[96];
        if (!*p) { pm_ver_grosor = !pm_ver_grosor; msg(pm_ver_grosor ? "Grosor de línea visible" : "Grosor de línea oculto"); }
        else if (prefijo(p, "MOSTRAR") || prefijo(p, "ON") || prefijo(p, "SHOW")) { pm_ver_grosor = 1; msg("Grosor de línea visible"); }
        else if (prefijo(p, "OCULTAR") || prefijo(p, "OFF") || prefijo(p, "HIDE")) { pm_ver_grosor = 0; msg("Grosor de línea oculto"); }
        else if (prefijo(p, "PORCAPA") || prefijo(p, "BYLAYER")) { pm_lw_act = 0; msg("Grosor actual: PorCapa"); }
        else {
            double v = pm_atof(p, NULL);
            int sel = -1;
            for (int i = 1; i < PM_LW_N; i++) if (gm_abs(pm_lw_tab[i] / 100.0 - v) < 0.006) sel = i;
            if (sel < 0) { err("Grosores: 0.05 0.09 0.13 0.18 0.25 0.35 0.50 0.70 1.00 1.40 2.00 mm, o PorCapa"); }
            else { pm_lw_act = (uint8_t)sel; formatar_texto(b, sizeof b, "Grosor actual: %s mm", F(pm_lw_tab[sel] / 100.0)); msg(b); }
        }
    }
    fin();
}
static void h_ltescala(int ev, double x, double y, int k, const char *t)
{
    (void)x; (void)y; (void)k; (void)t;
    if (ev == V_INIT) {
        const char *p = sin_espacios(c.args);
        if (!*p) { char b[64]; formatar_texto(b, sizeof b, "Escala global de tipo de línea = %s", F(pm_ltscale)); msg(b); }
        else { double v = pm_atof(p, NULL); if (v <= 0 || v > 1000) err("La escala debe estar entre 0 y 1000"); else { pm_ltscale = v; msg("Escala de tipo de línea cambiada"); } }
    }
    fin();
}
static const char *const UNI_NOM[4] = { "decimal", "ingeniería", "arquitectura", "científico" };
static const char *const ANG_NOM[4] = { "grados decimales", "grados/minutos/segundos", "radianes", "gradianes" };
static void h_unidades(int ev, double x, double y, int k, const char *t)
{
    (void)y; (void)k; (void)t;
    char b[160];
    switch (c.paso) {
    case 0:
        if (ev == V_INIT) {
            formatar_texto(b, sizeof b, "Formato de longitudes: 1 decimal, 2 ingeniería, 3 arquitectura, 4 científico <%d>", pm_uni_fmt + 1);
            pide(ESP_NUM, b, ""); return;
        }
        if (ev == V_NUM) { if (x < 1 || x > 4) { err("Elige de 1 a 4"); return; } pm_uni_fmt = (int)x - 1; }
        else if (ev != V_ENT) return;
        c.paso = 1; formatar_texto(b, sizeof b, "Precisión de las longitudes (decimales, o 0-6 en arquitectura) <%d>", pm_uni_prec); pide(ESP_NUM, b, ""); return;
    case 1:
        if (ev == V_NUM) { if (x < 0 || x > 8) { err("La precisión va de 0 a 8"); return; } pm_uni_prec = (int)x; }
        else if (ev != V_ENT) return;
        c.paso = 2; formatar_texto(b, sizeof b, "Formato de ángulos: 1 grados, 2 grados/min/seg, 3 radianes, 4 gradianes <%d>", pm_ang_fmt + 1); pide(ESP_NUM, b, ""); return;
    case 2:
        if (ev == V_NUM) { if (x < 1 || x > 4) { err("Elige de 1 a 4"); return; } pm_ang_fmt = (int)x - 1; }
        else if (ev != V_ENT) return;
        c.paso = 3; formatar_texto(b, sizeof b, "Precisión de los ángulos <%d>", pm_ang_prec); pide(ESP_NUM, b, ""); return;
    case 3:
        if (ev == V_NUM) { if (x < 0 || x > 8) { err("La precisión va de 0 a 8"); return; } pm_ang_prec = (int)x; }
        else if (ev != V_ENT) return;
        formatar_texto(b, sizeof b, "Unidades: %s, precisión %d; ángulos: %s, precisión %d", UNI_NOM[pm_uni_fmt], pm_uni_prec, ANG_NOM[pm_ang_fmt], pm_ang_prec);
        msg(b);
        fin();
        return;
    }
}
static void h_rastreo(int ev, double x, double y, int k, const char *t) { (void)x; (void)y; (void)k; (void)t; if (ev == V_INIT) alterna(&pm_rastreo, "Rastreo de referencia", c.args); fin(); }
static void h_cotaasoc(int ev, double x, double y, int k, const char *t) { (void)x; (void)y; (void)k; (void)t; if (ev == V_INIT) alterna(&pm_cota_asoc, "Cotas asociadas", c.args); fin(); }
static void h_cotalibre_gen(int ev, int libre)
{
    if (ev == V_INIT) { pide(ESP_SEL, "Designar cotas", ""); return; }
    if (ev != V_SEL) return;
    int n = 0;
    for (int i = 0; i < pm_n; i++) if (pm_ent[i].sel && pm_ent[i].tipo == E_COTA) { pm_ent[i].libre = (uint8_t)libre; n++; }
    char b[64];
    formatar_texto(b, sizeof b, "%d cotas %s", n, libre ? "desasociadas" : "asociadas");
    msg(b);
    fin();
}
static void h_cotalibre(int ev, double x, double y, int k, const char *t) { (void)x; (void)y; (void)k; (void)t; h_cotalibre_gen(ev, 1); }
static void h_cotaliga(int ev, double x, double y, int k, const char *t) { (void)x; (void)y; (void)k; (void)t; h_cotalibre_gen(ev, 0); }
static void h_opciones(int ev, double x, double y, int k, const char *t) { (void)x; (void)y; (void)k; (void)t; if (ev == V_INIT) accion(PMA_OPCIONES, sin_espacios(c.args)); fin(); }
static void h_plantilla(int ev, double x, double y, int k, const char *t) { (void)x; (void)y; (void)k; (void)t; if (ev == V_INIT) accion(PMA_PLANTILLA, sin_espacios(c.args)); fin(); }

/* ============================================================ ayuda por orden: AYUDA orden */
static const struct { const char *n, *t; } AYUDAS[] = {
    { "LINEA", "LINEA: segmentos encadenados. Puntos x,y  @dx,dy  @d<ang. Opciones: Deshacer, Cerrar." },
    { "PLINEA", "PLINEA: polilínea con tramos rectos y arcos tangentes (Arco/Linea), Cerrar, Deshacer." },
    { "CIRCULO", "CIRCULO: centro y radio; opciones Diametro, 2P, 3P." },
    { "ELIPSE", "ELIPSE: centro, extremo del eje mayor y distancia al otro semieje. Eje: por los dos extremos de un eje. Arco: pide ángulos inicial y final." },
    { "SPLINE", "SPLINE: curva por puntos de ajuste (por defecto) o de control (Control); Cerrar; Deshacer; Intro termina." },
    { "TEXTOM", "TEXTOM: texto de varias líneas. Antes del punto: Altura, Giro, Justificar (izquierda/centro/derecha y abajo/medio/arriba) y Ancho de ajuste. Una línea por Intro; línea vacía = terminar." },
    { "DIRECTRIZ", "DIRECTRIZ: flecha, vértices (Intro termina) y anotación de texto opcional." },
    { "NUBEREV", "NUBEREV: nube de revisión alrededor de un contorno de puntos (Intro cierra); Longitud fija el tamaño de los arcos." },
    { "ARANDELA", "ARANDELA: anillo relleno; pide diámetro interior y exterior y los centros (Intro termina)." },
    { "XLINEA", "XLINEA: recta infinita por dos puntos; Horizontal, Vertical o Angulo. Se recorta a la vista." },
    { "RAYO", "RAYO: semirrecta desde un punto base por los puntos que designes." },
    { "BLOQUE", "BLOQUE nombre: pide punto base y objetos. Con un nombre que existe, lo redefine (las inserciones se actualizan)." },
    { "INSERTA", "INSERTA nombre: punto de inserción; antes, Escala, Giro y Reflejo. BLOQUES lista; BLOQUEEDIT copia el contenido para editarlo." },
    { "COTACONT", "COTACONT: sigue la última cota lineal (o la que designes) con una cota que empieza donde acabó la anterior." },
    { "COTABASE", "COTABASE: cotas desde el mismo origen de la primera, cada una más lejos." },
    { "COTACOORD", "COTACOORD: coordenada X o Y de un punto con directriz (Xdato/Ydato; si no, según la dirección)." },
    { "COTALIBRE", "COTALIBRE/COTALIGA: desasocia o asocia las cotas designadas. COTAASOC activa o apaga la asociatividad." },
    { "ESTIRA", "ESTIRA: designa con captura (de derecha a izquierda); lo que cae dentro se mueve y lo que cruza se estira." },
    { "PARTE", "PARTE: designa el objeto en el primer punto y da el segundo (@ = un solo punto). PARTEP parte en un punto." },
    { "UNIR", "UNIR: une líneas, arcos y polilíneas abiertas que se tocan en una polilínea (o línea, arco, círculo si encajan)." },
    { "LONGITUD", "LONGITUD: Incremento, Porcentaje, Total o Dinamico; después designa objetos cerca del extremo que cambia." },
    { "ALINEAR", "ALINEAR: designa objetos y da uno o dos pares de puntos origen/destino; con dos pares puede escalar." },
    { "DIVIDE", "DIVIDE: reparte N segmentos con puntos (o con Bloque, alineado o no)." },
    { "GRADUA", "GRADUA: marca cada L unidades (puntos o Bloque)." },
    { "INVERTIR", "INVERTIR: invierte el sentido de líneas, polilíneas, splines y directrices." },
    { "ORDENAR", "ORDENAR: lleva lo designado Delante o Detras de lo demás." },
    { "SELECRAPIDA", "SELECRAPIDA: elige Tipo, Capa y Color (se combinan) y deja la selección hecha. Al designar objetos también valen Capa, Tipo, Color, Previo, Invertir." },
    { "AISLAR", "AISLAR: oculta las capas que no tienen los objetos designados; FINAISLAR las restaura." },
    { "AREA", "AREA: por puntos (Intro calcula) o por Objeto; Sumar y Restar acumulan un total." },
    { "ID", "ID: da las coordenadas de un punto y lo deja como último punto (@)." },
    { "MEDIRGEOM", "MEDIRGEOM: Distancia, Radio, Angulo o Area." },
    { "ZOOM", "ZOOM: Extension, Todo, Ventana, Previo, Centro, Escala, Objeto, o un factor." },
    { "VISTA", "VISTA GUARDAR|RESTAURAR|BORRAR nombre, VISTA LISTA: vistas con nombre guardadas en el dibujo." },
    { "UNIDADES", "UNIDADES: formato de longitudes (decimal, ingeniería, arquitectura, científico) y de ángulos, con su precisión." },
    { "GROSOR", "GROSOR: sin argumentos muestra u oculta el grosor; GROSOR 0.35 fija el actual; GROSOR PorCapa. Por capa: CAPA GROSOR capa mm." },
    { "LTESCALA", "LTESCALA n: escala global de los tipos de línea (por objeto, en Propiedades)." },
    { "RASTREO", "RASTREO: sigue las alineaciones horizontales y verticales con puntos de referencia por los que has pasado." },
    { "REFENT", "REFENT: fin medio centro interseccion perpendicular tangente cuadrante cercano insercion nodo extension paralelo | todo | ninguno." },
    { "SOMBREADO", "SOMBREADO: Patron (Lineas, Solido, Cruzado, Ladrillo, ANSI31-37, Degradado), Angulo y Espaciado (escala)." },
    { "OPCIONES", "OPCIONES: diálogo de preferencias; OPCIONES AUTO min, CRUZ n, MIRA n, PINZ n, PLANTILLA 0-2." },
    { "PLANTILLA", "PLANTILLA A4|A3: dibujo nuevo con marco, cajetín y capas típicas." },
    { "EMPALME", "EMPALME: Radio, Polilinea; entre dos líneas, o línea con arco o círculo." },
    { "EXPLOTA", "EXPLOTA: descompone polilíneas, cotas, sombreados, inserciones, arandelas y textos de varias líneas." },
};
static bool ayuda_orden(const char *tk)
{
    const cmddef_t *d = buscar_orden(tk);
    if (!d) return false;
    char nom[24];
    int a = 0;
    for (const char *q = d->nombres; *q && *q != ',' && a < 23; q++) nom[a++] = *q;
    nom[a] = 0;
    for (unsigned i = 0; i < sizeof AYUDAS / sizeof AYUDAS[0]; i++) if (compara_texto(AYUDAS[i].n, nom) == 0) { log_(AYUDAS[i].t); return true; }
    char b[160];
    formatar_texto(b, sizeof b, "%s (alias: %s). Sin ayuda detallada: AYUDA muestra la lista.", nom, d->nombres);
    log_(b);
    return true;
}
