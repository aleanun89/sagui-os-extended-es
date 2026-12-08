// SPDX-License-Identifier: GPL-2.0-or-later
/* glcompat.c - OpenGL 1.x de escritorio (modo inmediato, listas, doble precisión, GLU) sobre
 * OpenGL ES 1.1 / SaguiGL (D543). Código propio; la cabecera, con sus límites, es GL/gl.h.
 *
 * El modo inmediato acumula los vértices (posición, textura y color) y en glEnd() los dibuja
 * con glDrawArrays, guardando y devolviendo el estado de las matrices de arrays del programa
 * (en OpenGL de escritorio glBegin ignora los glXxxPointer: aquí se envuelven para saberlos). */
#define GLCOMPAT_IMPL 1
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <GL/gl.h>
#include <GL/glu.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

typedef struct { float x, y, z, u, v; unsigned char r, g, b, a; } vert_t;   /* 24 bytes */

/* ---- estado del modo inmediato ---- */
static float cor[4] = { 1, 1, 1, 1 };
static float tex[2];
static GLenum modo_atual;
static int dentro;
static vert_t *vs; static int nv, cap_v;
static GLenum modo_poligono = GL_FILL;

/* ---- espejo de los arrays del programa ---- */
typedef struct { int ativo, n, tipo, passo; const void *p; } arr_t;
static arr_t a_pos, a_cor, a_tex;

/* ---- listas ---- */
typedef struct { GLenum modo; int n; vert_t *v; } lote_t;
typedef struct { lote_t *lotes; int n, cap; } lista_t;
static lista_t **listas; static int nlistas;
static lista_t *gravando; static GLuint id_gravando; static GLenum modo_lista;
static GLuint prox_lista = 1;

static void reservar(int mais)
{
    if (nv + mais <= cap_v) return;
    int nc = cap_v ? cap_v * 2 : 1024;
    while (nc < nv + mais) nc *= 2;
    vs = (vert_t *)realloc(vs, (size_t)nc * sizeof(vert_t));
    cap_v = nc;
}

static unsigned char b8(float f) { return (unsigned char)(f <= 0 ? 0 : f >= 1 ? 255 : f * 255.0f + 0.5f); }

static void vertice(float x, float y, float z)
{
    if (!dentro) return;
    reservar(1);
    vert_t *p = &vs[nv++];
    p->x = x; p->y = y; p->z = z; p->u = tex[0]; p->v = tex[1];
    p->r = b8(cor[0]); p->g = b8(cor[1]); p->b = b8(cor[2]); p->a = b8(cor[3]);
}

void glVertex2i(GLint x, GLint y) { vertice((float)x, (float)y, 0); }
void glVertex2f(GLfloat x, GLfloat y) { vertice(x, y, 0); }
void glVertex2d(GLdouble x, GLdouble y) { vertice((float)x, (float)y, 0); }
void glVertex3f(GLfloat x, GLfloat y, GLfloat z) { vertice(x, y, z); }
void glVertex3d(GLdouble x, GLdouble y, GLdouble z) { vertice((float)x, (float)y, (float)z); }
void glVertex3fv(const GLfloat *v) { vertice(v[0], v[1], v[2]); }
void glTexCoord2f(GLfloat s, GLfloat t) { tex[0] = s; tex[1] = t; }
void glTexCoord2d(GLdouble s, GLdouble t) { tex[0] = (float)s; tex[1] = (float)t; }
void glNormal3f(GLfloat x, GLfloat y, GLfloat z) { (void)x; (void)y; (void)z; }

void glcompat_Color4f(GLfloat r, GLfloat g, GLfloat b, GLfloat a)
{
    cor[0] = r; cor[1] = g; cor[2] = b; cor[3] = a;
    glColor4f(r, g, b, a);
}
void glcompat_Color4ub(GLubyte r, GLubyte g, GLubyte b, GLubyte a)
{
    cor[0] = r / 255.0f; cor[1] = g / 255.0f; cor[2] = b / 255.0f; cor[3] = a / 255.0f;
    glColor4ub(r, g, b, a);
}
void glColor3f(GLfloat r, GLfloat g, GLfloat b) { glcompat_Color4f(r, g, b, 1); }
void glColor3d(GLdouble r, GLdouble g, GLdouble b) { glcompat_Color4f((float)r, (float)g, (float)b, 1); }
void glColor3fv(const GLfloat *v) { glcompat_Color4f(v[0], v[1], v[2], 1); }
void glColor3ub(GLubyte r, GLubyte g, GLubyte b) { glcompat_Color4ub(r, g, b, 255); }

/* ---- envoltorios de los arrays ---- */
void glcompat_VertexPointer(GLint n, GLenum t, GLsizei s, const void *p) { a_pos.n = n; a_pos.tipo = t; a_pos.passo = s; a_pos.p = p; glVertexPointer(n, t, s, p); }
void glcompat_ColorPointer(GLint n, GLenum t, GLsizei s, const void *p) { a_cor.n = n; a_cor.tipo = t; a_cor.passo = s; a_cor.p = p; glColorPointer(n, t, s, p); }
void glcompat_TexCoordPointer(GLint n, GLenum t, GLsizei s, const void *p) { a_tex.n = n; a_tex.tipo = t; a_tex.passo = s; a_tex.p = p; glTexCoordPointer(n, t, s, p); }
void glcompat_EnableClientState(GLenum a)
{
    if (a == GL_VERTEX_ARRAY) a_pos.ativo = 1; else if (a == GL_COLOR_ARRAY) a_cor.ativo = 1; else if (a == GL_TEXTURE_COORD_ARRAY) a_tex.ativo = 1;
    glEnableClientState(a);
}
void glcompat_DisableClientState(GLenum a)
{
    if (a == GL_VERTEX_ARRAY) a_pos.ativo = 0; else if (a == GL_COLOR_ARRAY) a_cor.ativo = 0; else if (a == GL_TEXTURE_COORD_ARRAY) a_tex.ativo = 0;
    glDisableClientState(a);
}

/* ---- dibujo de un lote ---- */
static void desenhar(GLenum modo, const vert_t *v, int n)
{
    if (n <= 0) return;
    /* los arrays del lote */
    glVertexPointer(3, GL_FLOAT, sizeof(vert_t), &v[0].x);
    glTexCoordPointer(2, GL_FLOAT, sizeof(vert_t), &v[0].u);
    glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(vert_t), &v[0].r);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    int linhas = modo_poligono != GL_FILL;
    switch (modo) {
    case GL_QUADS: {
        /* cuadrilátero v0 v1 v2 v3 -> (0 1 2) (0 2 3); en líneas, el contorno */
        for (int i = 0; i + 3 < n; i += 4) {
            if (linhas) glDrawArrays(GL_LINE_LOOP, i, 4);
            else { glDrawArrays(GL_TRIANGLE_FAN, i, 4); }
        }
        break;
    }
    case GL_POLYGON: glDrawArrays(linhas ? GL_LINE_LOOP : GL_TRIANGLE_FAN, 0, n); break;
    case GL_QUAD_STRIP: glDrawArrays(linhas ? GL_LINE_STRIP : GL_TRIANGLE_STRIP, 0, n); break;
    default: glDrawArrays(modo, 0, n); break;
    }
    /* devolver los arrays del programa */
    if (a_pos.p) glVertexPointer(a_pos.n, a_pos.tipo, a_pos.passo, a_pos.p);
    if (a_tex.p) glTexCoordPointer(a_tex.n, a_tex.tipo, a_tex.passo, a_tex.p);
    if (a_cor.p) glColorPointer(a_cor.n, a_cor.tipo, a_cor.passo, a_cor.p);
    if (!a_pos.ativo) glDisableClientState(GL_VERTEX_ARRAY);
    if (!a_tex.ativo) glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    if (!a_cor.ativo) glDisableClientState(GL_COLOR_ARRAY);
}

void glBegin(GLenum modo) { modo_atual = modo; dentro = 1; nv = 0; }

void glEnd(void)
{
    if (!dentro) return;
    dentro = 0;
    if (gravando) {
        if (gravando->n == gravando->cap) {
            gravando->cap = gravando->cap ? gravando->cap * 2 : 8;
            gravando->lotes = (lote_t *)realloc(gravando->lotes, (size_t)gravando->cap * sizeof(lote_t));
        }
        lote_t *l = &gravando->lotes[gravando->n++];
        l->modo = modo_atual; l->n = nv;
        l->v = (vert_t *)malloc((size_t)(nv ? nv : 1) * sizeof(vert_t));
        memcpy(l->v, vs, (size_t)nv * sizeof(vert_t));
        if (modo_lista == GL_COMPILE) { nv = 0; return; }
    }
    desenhar(modo_atual, vs, nv);
    nv = 0;
    glColor4f(cor[0], cor[1], cor[2], cor[3]);   /* el color actual no cambia con los arrays */
}

void glPolygonMode(GLenum cara, GLenum modo) { (void)cara; modo_poligono = modo; }

/* ---- listas ---- */
GLuint glGenLists(GLsizei n) { GLuint r = prox_lista; prox_lista += (GLuint)n; return r; }

void glNewList(GLuint id, GLenum modo)
{
    if ((int)id >= nlistas) {
        int nn = nlistas ? nlistas : 64;
        while ((int)id >= nn) nn *= 2;
        listas = (lista_t **)realloc(listas, (size_t)nn * sizeof(lista_t *));
        for (int i = nlistas; i < nn; i++) listas[i] = NULL;
        nlistas = nn;
    }
    if (listas[id]) {
        for (int i = 0; i < listas[id]->n; i++) free(listas[id]->lotes[i].v);
        free(listas[id]->lotes); free(listas[id]); 
    }
    listas[id] = (lista_t *)calloc(1, sizeof(lista_t));
    gravando = listas[id]; id_gravando = id; modo_lista = modo;
}

void glEndList(void) { gravando = NULL; (void)id_gravando; }

void glCallList(GLuint id)
{
    if ((int)id >= nlistas || !listas[id]) return;
    lista_t *l = listas[id];
    for (int i = 0; i < l->n; i++) desenhar(l->lotes[i].modo, l->lotes[i].v, l->lotes[i].n);
    glColor4f(cor[0], cor[1], cor[2], cor[3]);
}

void glDeleteLists(GLuint id, GLsizei n)
{
    for (GLuint i = id; i < id + (GLuint)n; i++) {
        if ((int)i >= nlistas || !listas[i]) continue;
        for (int k = 0; k < listas[i]->n; k++) free(listas[i]->lotes[k].v);
        free(listas[i]->lotes); free(listas[i]); listas[i] = NULL;
    }
}

/* ---- doble precisión y matrices ---- */
void glOrtho(GLdouble l, GLdouble r, GLdouble b, GLdouble t, GLdouble n, GLdouble f) { glOrthof((float)l, (float)r, (float)b, (float)t, (float)n, (float)f); }
void glRotated(GLdouble a, GLdouble x, GLdouble y, GLdouble z) { glRotatef((float)a, (float)x, (float)y, (float)z); }
void glTranslated(GLdouble x, GLdouble y, GLdouble z) { glTranslatef((float)x, (float)y, (float)z); }
void glScaled(GLdouble x, GLdouble y, GLdouble z) { glScalef((float)x, (float)y, (float)z); }
void glLoadMatrixd(const GLdouble *m) { float f[16]; for (int i = 0; i < 16; i++) f[i] = (float)m[i]; glLoadMatrixf(f); }
void glGetDoublev(GLenum pname, GLdouble *p)
{
    float f[16];
    int n = (pname == GL_MODELVIEW_MATRIX || pname == GL_PROJECTION_MATRIX) ? 16 : 4;
    memset(f, 0, sizeof f);
    glGetFloatv(pname, f);
    for (int i = 0; i < n; i++) p[i] = f[i];
}
void glClearDepth(GLclampd d) { glClearDepthf((float)d); }
void glDepthRange(GLclampd n, GLclampd f) { glDepthRangef((float)n, (float)f); }
void glFogi(GLenum pname, GLint v) { glFogf(pname, (float)v); }

/* ---- envoltorios con otras reglas ---- */
void glcompat_ReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum formato, GLenum tipo, void *datos)
{
    if (formato == GL_DEPTH_COMPONENT) {   /* ES 1.1 no lee la profundidad: el fondo */
        if (tipo == GL_FLOAT) { float *p = (float *)datos; for (int i = 0; i < w * h; i++) p[i] = 1.0f; }
        else memset(datos, 0xFF, (size_t)w * h * 4);
        return;
    }
    if (formato == GL_RGB && tipo == GL_UNSIGNED_BYTE) {   /* ES 1.1 solo lee RGBA: se lee y se recorta */
        unsigned char *t = (unsigned char *)malloc((size_t)w * h * 4);
        if (!t) return;
        glReadPixels(x, y, w, h, GL_RGBA, GL_UNSIGNED_BYTE, t);
        unsigned char *d = (unsigned char *)datos;
        /* GL_PACK_ALIGNMENT de 4 por defecto: el programa suele pedir 1 con filas multiplo de 4; se empaqueta sin relleno */
        for (int i = 0; i < w * h; i++) { d[i * 3] = t[i * 4]; d[i * 3 + 1] = t[i * 4 + 1]; d[i * 3 + 2] = t[i * 4 + 2]; }
        free(t);
        return;
    }
    glReadPixels(x, y, w, h, formato, tipo, datos);
}

const GLubyte *glcompat_GetString(GLenum nombre)
{
    static char ext[2048];
    if (nombre == GL_EXTENSIONS) {
        const char *e = (const char *)glGetString(GL_EXTENSIONS);
        /* en ES 1.1 COMBINE, el escalado de RGB y la multitextura son del núcleo: se anuncian con los nombres antiguos */
        strncpy(ext, e ? e : "", sizeof ext - 64);
        ext[sizeof ext - 64] = 0;
        strcat(ext, " GL_EXT_texture_env_combine GL_ARB_texture_env_combine GL_ARB_multitexture");
        return (const GLubyte *)ext;
    }
    return glGetString(nombre);
}

/* ---- GLU ---- */
struct GLUquadric { GLenum estilo, orient; GLboolean tex; };

void gluPerspective(GLdouble fovy, GLdouble asp, GLdouble zn, GLdouble zf)
{
    double t = zn * tan(fovy * M_PI / 360.0), r = t * asp;
    glFrustumf((float)-r, (float)r, (float)-t, (float)t, (float)zn, (float)zf);
}
void gluOrtho2D(GLdouble l, GLdouble r, GLdouble b, GLdouble t) { glOrthof((float)l, (float)r, (float)b, (float)t, -1, 1); }

void gluLookAt(GLdouble ox, GLdouble oy, GLdouble oz, GLdouble cx, GLdouble cy, GLdouble cz, GLdouble ux, GLdouble uy, GLdouble uz)
{
    double f[3] = { cx - ox, cy - oy, cz - oz }, u[3] = { ux, uy, uz };
    double lf = sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    if (lf == 0) return;
    for (int i = 0; i < 3; i++) f[i] /= lf;
    double s[3] = { f[1] * u[2] - f[2] * u[1], f[2] * u[0] - f[0] * u[2], f[0] * u[1] - f[1] * u[0] };
    double ls = sqrt(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
    if (ls == 0) return;
    for (int i = 0; i < 3; i++) s[i] /= ls;
    double w[3] = { s[1] * f[2] - s[2] * f[1], s[2] * f[0] - s[0] * f[2], s[0] * f[1] - s[1] * f[0] };
    float m[16] = { (float)s[0], (float)w[0], (float)-f[0], 0, (float)s[1], (float)w[1], (float)-f[1], 0,
                    (float)s[2], (float)w[2], (float)-f[2], 0, 0, 0, 0, 1 };
    glMultMatrixf(m);
    glTranslatef((float)-ox, (float)-oy, (float)-oz);
}

/* inversa de una matriz 4x4 (columnas), por eliminación de Gauss-Jordan */
static int inversa(const double *m, double *inv)
{
    double a[4][8];
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { a[i][j] = m[j * 4 + i]; a[i][4 + j] = i == j; }
    for (int c = 0; c < 4; c++) {
        int p = c;
        for (int i = c + 1; i < 4; i++) if (fabs(a[i][c]) > fabs(a[p][c])) p = i;
        if (fabs(a[p][c]) < 1e-12) return 0;
        if (p != c) for (int j = 0; j < 8; j++) { double t = a[c][j]; a[c][j] = a[p][j]; a[p][j] = t; }
        double d = a[c][c];
        for (int j = 0; j < 8; j++) a[c][j] /= d;
        for (int i = 0; i < 4; i++) if (i != c) { double f = a[i][c]; for (int j = 0; j < 8; j++) a[i][j] -= f * a[c][j]; }
    }
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) inv[j * 4 + i] = a[i][4 + j];
    return 1;
}

GLint gluUnProject(GLdouble wx, GLdouble wy, GLdouble wz, const GLdouble *mod, const GLdouble *proj,
                   const GLint *vp, GLdouble *ox, GLdouble *oy, GLdouble *oz)
{
    double pm[16], inv[16];
    for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) {
        double s = 0;
        for (int k = 0; k < 4; k++) s += proj[k * 4 + r] * mod[c * 4 + k];
        pm[c * 4 + r] = s;
    }
    if (!inversa(pm, inv)) return 0;
    double in[4] = { (wx - vp[0]) / vp[2] * 2 - 1, (wy - vp[1]) / vp[3] * 2 - 1, wz * 2 - 1, 1 }, o[4];
    for (int r = 0; r < 4; r++) o[r] = inv[0 * 4 + r] * in[0] + inv[1 * 4 + r] * in[1] + inv[2 * 4 + r] * in[2] + inv[3 * 4 + r] * in[3];
    if (o[3] == 0) return 0;
    *ox = o[0] / o[3]; *oy = o[1] / o[3]; *oz = o[2] / o[3];
    return 1;
}

GLUquadric *gluNewQuadric(void) { GLUquadric *q = (GLUquadric *)calloc(1, sizeof *q); if (q) { q->estilo = GLU_FILL; q->orient = GLU_OUTSIDE; } return q; }
void gluDeleteQuadric(GLUquadric *q) { free(q); }
void gluQuadricDrawStyle(GLUquadric *q, GLenum e) { q->estilo = e; }
void gluQuadricOrientation(GLUquadric *q, GLenum o) { q->orient = o; }
void gluQuadricTexture(GLUquadric *q, GLboolean t) { q->tex = t; }
void gluQuadricNormals(GLUquadric *q, GLenum n) { (void)q; (void)n; }

void gluSphere(GLUquadric *q, GLdouble radio, GLint cortes, GLint pilas)
{
    double drho = M_PI / pilas, dtheta = 2 * M_PI / cortes;
    GLenum ant = modo_poligono;
    if (q->estilo == GLU_LINE || q->estilo == GLU_SILHOUETTE) modo_poligono = GL_LINE;
    for (int i = 0; i < pilas; i++) {
        double rho = i * drho;
        glBegin(GL_QUAD_STRIP);
        for (int j = 0; j <= cortes; j++) {
            double th = (j == cortes) ? 0.0 : j * dtheta;
            double x = -sin(th) * sin(rho), y = cos(th) * sin(rho), z = cos(rho);
            if (q->tex) glTexCoord2f((float)(1 - (double)j / cortes), (float)(1 - (double)i / pilas));
            glVertex3f((float)(x * radio), (float)(y * radio), (float)(z * radio));
            x = -sin(th) * sin(rho + drho); y = cos(th) * sin(rho + drho); z = cos(rho + drho);
            if (q->tex) glTexCoord2f((float)(1 - (double)j / cortes), (float)(1 - (double)(i + 1) / pilas));
            glVertex3f((float)(x * radio), (float)(y * radio), (float)(z * radio));
        }
        glEnd();
    }
    modo_poligono = ant;
}

static int bytes_pixel(GLenum f)
{
    switch (f) { case GL_RGB: return 3; case GL_RGBA: return 4; case GL_LUMINANCE_ALPHA: return 2; default: return 1; }
}

/* reduce a la mitad (caja) una imagen de 8 bits por canal */
static void mitad(const unsigned char *s, int w, int h, int bpp, unsigned char *d, int w2, int h2)
{
    for (int y = 0; y < h2; y++) for (int x = 0; x < w2; x++) {
        int x0 = x * 2 < w ? x * 2 : w - 1, x1 = x * 2 + 1 < w ? x * 2 + 1 : w - 1;
        int y0 = y * 2 < h ? y * 2 : h - 1, y1 = y * 2 + 1 < h ? y * 2 + 1 : h - 1;
        for (int c = 0; c < bpp; c++)
            d[(y * w2 + x) * bpp + c] = (unsigned char)((s[(y0 * w + x0) * bpp + c] + s[(y0 * w + x1) * bpp + c] +
                                                          s[(y1 * w + x0) * bpp + c] + s[(y1 * w + x1) * bpp + c] + 2) >> 2);
    }
}

GLint gluBuild2DMipmaps(GLenum destino, GLint interno, GLsizei w, GLsizei h, GLenum formato, GLenum tipo, const void *datos)
{
    (void)interno;
    if (tipo != GL_UNSIGNED_BYTE) return 1;
    int bpp = bytes_pixel(formato);
    unsigned char *a = (unsigned char *)malloc((size_t)w * h * bpp), *b = NULL;
    if (!a) return 1;
    memcpy(a, datos, (size_t)w * h * bpp);
    int nivel = 0;
    for (;;) {
        glTexImage2D(destino, nivel, (GLint)formato, w, h, 0, formato, GL_UNSIGNED_BYTE, a);
        if (w == 1 && h == 1) break;
        int w2 = w > 1 ? w / 2 : 1, h2 = h > 1 ? h / 2 : 1;
        b = (unsigned char *)malloc((size_t)w2 * h2 * bpp);
        if (!b) { free(a); return 1; }
        mitad(a, w, h, bpp, b, w2, h2);
        free(a); a = b; w = w2; h = h2; nivel++;
    }
    free(a);
    return 0;
}

GLint gluScaleImage(GLenum formato, GLsizei wi, GLsizei hi, GLenum ti, const void *in, GLsizei wo, GLsizei ho, GLenum to, void *out)
{
    if (ti != GL_UNSIGNED_BYTE || to != GL_UNSIGNED_BYTE) return 1;
    int bpp = bytes_pixel(formato);
    const unsigned char *s = (const unsigned char *)in; unsigned char *d = (unsigned char *)out;
    for (int y = 0; y < ho; y++) for (int x = 0; x < wo; x++) {
        float fx = (x + 0.5f) * wi / wo - 0.5f, fy = (y + 0.5f) * hi / ho - 0.5f;
        int x0 = (int)floorf(fx), y0 = (int)floorf(fy);
        float tx = fx - x0, ty = fy - y0;
        int x1 = x0 + 1, y1 = y0 + 1;
        if (x0 < 0) x0 = 0;
        if (y0 < 0) y0 = 0;
        if (x1 >= wi) x1 = wi - 1;
        if (y1 >= hi) y1 = hi - 1;
        if (x0 >= wi) x0 = wi - 1;
        if (y0 >= hi) y0 = hi - 1;
        for (int c = 0; c < bpp; c++) {
            float v = (s[(y0 * wi + x0) * bpp + c] * (1 - tx) + s[(y0 * wi + x1) * bpp + c] * tx) * (1 - ty) +
                      (s[(y1 * wi + x0) * bpp + c] * (1 - tx) + s[(y1 * wi + x1) * bpp + c] * tx) * ty;
            d[(y * wo + x) * bpp + c] = (unsigned char)(v + 0.5f);
        }
    }
    return 0;
}

const GLubyte *gluErrorString(GLenum e)
{
    switch (e) {
    case GL_NO_ERROR: return (const GLubyte *)"sin error";
    case GL_INVALID_ENUM: return (const GLubyte *)"enumerador no valido";
    case GL_INVALID_VALUE: return (const GLubyte *)"valor no valido";
    case GL_INVALID_OPERATION: return (const GLubyte *)"operacion no valida";
    case GL_OUT_OF_MEMORY: return (const GLubyte *)"sin memoria";
    default: return (const GLubyte *)"error de OpenGL";
    }
}
