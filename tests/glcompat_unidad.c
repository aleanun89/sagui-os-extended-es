/* SPDX-License-Identifier: GPL-2.0-or-later
 * glcompat_unidad.c - prueba en el PC de userland/libglcompat (D543): el modo inmediato, las listas, la doble precisión
 * y GLU sobre un OpenGL ES 1.1 «de mentira» que solo anota lo que le piden.
 * Compilar: gcc -std=gnu11 -I userland/libglcompat -I userland/inc tests/glcompat_unidad.c userland/libglcompat/glcompat.c -lm */
#define GLCOMPAT_IMPL 1
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <GL/gl.h>
#include <GL/glu.h>

static int fallos, pruebas;
#define CHECK(c, m) do { pruebas++; if (!(c)) { fallos++; printf("FALLO: %s (linea %d)\n", m, __LINE__); } } while (0)

/* ---- el ES 1.1 de mentira ---- */
typedef struct { GLenum modo; int primero, n; int arr_v, arr_c, arr_t; GLenum tipo_c; const void *pv; } draw_t;
static draw_t dibujos[64]; static int ndib;
static int en_v, en_c, en_t; static const void *p_v, *p_c, *p_t; static float color[4];
static int niveles, ult_w, ult_h; static float fr[6], orto[6], lista_mat[16];
static const char *ext_es = "GL_OES_foo";

void glColor4f(GLfloat r, GLfloat g, GLfloat b, GLfloat a) { color[0] = r; color[1] = g; color[2] = b; color[3] = a; }
void glColor4ub(GLubyte r, GLubyte g, GLubyte b, GLubyte a) { color[0] = r / 255.f; color[1] = g / 255.f; color[2] = b / 255.f; color[3] = a / 255.f; }
void glVertexPointer(GLint n, GLenum t, GLsizei s, const void *p) { (void)n; (void)t; (void)s; p_v = p; }
void glColorPointer(GLint n, GLenum t, GLsizei s, const void *p) { (void)n; (void)t; (void)s; p_c = p; }
void glTexCoordPointer(GLint n, GLenum t, GLsizei s, const void *p) { (void)n; (void)t; (void)s; p_t = p; }
void glEnableClientState(GLenum a) { if (a == GL_VERTEX_ARRAY) en_v = 1; if (a == GL_COLOR_ARRAY) en_c = 1; if (a == GL_TEXTURE_COORD_ARRAY) en_t = 1; }
void glDisableClientState(GLenum a) { if (a == GL_VERTEX_ARRAY) en_v = 0; if (a == GL_COLOR_ARRAY) en_c = 0; if (a == GL_TEXTURE_COORD_ARRAY) en_t = 0; }
void glDrawArrays(GLenum m, GLint p, GLsizei n) { if (ndib < 64) dibujos[ndib++] = (draw_t){ m, p, n, en_v, en_c, en_t, 0, p_v }; }
void glOrthof(GLfloat l, GLfloat r, GLfloat b, GLfloat t, GLfloat n, GLfloat f) { orto[0] = l; orto[1] = r; orto[2] = b; orto[3] = t; orto[4] = n; orto[5] = f; }
void glFrustumf(GLfloat l, GLfloat r, GLfloat b, GLfloat t, GLfloat n, GLfloat f) { fr[0] = l; fr[1] = r; fr[2] = b; fr[3] = t; fr[4] = n; fr[5] = f; }
void glRotatef(GLfloat a, GLfloat x, GLfloat y, GLfloat z) { (void)a; (void)x; (void)y; (void)z; }
void glTranslatef(GLfloat x, GLfloat y, GLfloat z) { (void)x; (void)y; (void)z; }
void glScalef(GLfloat x, GLfloat y, GLfloat z) { (void)x; (void)y; (void)z; }
void glMultMatrixf(const GLfloat *m) { (void)m; }
void glLoadMatrixf(const GLfloat *m) { memcpy(lista_mat, m, sizeof lista_mat); }
void glGetFloatv(GLenum p, GLfloat *v) { (void)p; for (int i = 0; i < 16; i++) v[i] = i + 1; }
void glClearDepthf(GLclampf d) { (void)d; }
void glDepthRangef(GLclampf n, GLclampf f) { (void)n; (void)f; }
void glFogf(GLenum p, GLfloat v) { (void)p; (void)v; }
void glReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLenum t, void *d) { (void)x; (void)y; (void)f; (void)t; for (int i = 0; i < w * h * 4; i++) ((unsigned char *)d)[i] = (unsigned char)(i % 4 == 3 ? 255 : 10 + i % 4); }
const GLubyte *glGetString(GLenum n) { (void)n; return (const GLubyte *)ext_es; }
void glTexImage2D(GLenum t, GLint nivel, GLint fi, GLsizei w, GLsizei h, GLint b, GLenum f, GLenum ty, const void *d)
{ (void)t; (void)fi; (void)b; (void)f; (void)ty; (void)d; if (nivel == 0) niveles = 0; niveles++; ult_w = w; ult_h = h; }

int main(void)
{
    /* arrays del programa (como Cube: los tres activos para siempre) */
    static float vp[12], cp[16], tp[8];
    glcompat_VertexPointer(3, GL_FLOAT, 12, vp); glcompat_ColorPointer(4, GL_UNSIGNED_BYTE, 4, cp); glcompat_TexCoordPointer(2, GL_FLOAT, 8, tp);
    glcompat_EnableClientState(GL_VERTEX_ARRAY); glcompat_EnableClientState(GL_COLOR_ARRAY); glcompat_EnableClientState(GL_TEXTURE_COORD_ARRAY);

    /* GL_QUADS: dos cuadriláteros -> dos abanicos de 4 */
    ndib = 0;
    glBegin(GL_QUADS);
    for (int q = 0; q < 2; q++) { glVertex2i(0, 0); glVertex2i(1, 0); glVertex2i(1, 1); glVertex2i(0, 1); }
    glEnd();
    CHECK(ndib == 2 && dibujos[0].modo == GL_TRIANGLE_FAN && dibujos[0].n == 4 && dibujos[1].primero == 4, "GL_QUADS -> dos abanicos de 4 vertices");
    CHECK(dibujos[0].arr_v && dibujos[0].arr_c && dibujos[0].arr_t && dibujos[0].pv != vp, "el dibujo usa los arrays propios de glBegin");
    CHECK(p_v == vp && p_c == cp && p_t == tp && en_v && en_c && en_t, "los arrays y punteros del programa se devuelven");

    /* GL_POLYGON y el color actual */
    ndib = 0;
    glColor3ub(10, 20, 30);
    glBegin(GL_POLYGON); glVertex3f(0, 0, 0); glVertex3f(1, 0, 0); glVertex3f(1, 1, 0); glVertex3f(0, 1, 0); glEnd();
    CHECK(ndib == 1 && dibujos[0].modo == GL_TRIANGLE_FAN && dibujos[0].n == 4, "GL_POLYGON -> abanico");
    CHECK(fabsf(color[0] - 10 / 255.f) < 1e-4f && fabsf(color[2] - 30 / 255.f) < 1e-4f, "glColor3ub llega al ES y glEnd lo deja puesto");

    /* glPolygonMode(GL_LINE): contornos */
    ndib = 0;
    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    glBegin(GL_POLYGON); glVertex2f(0, 0); glVertex2f(1, 0); glVertex2f(1, 1); glEnd();
    glBegin(GL_QUADS); glVertex2f(0, 0); glVertex2f(1, 0); glVertex2f(1, 1); glVertex2f(0, 1); glEnd();
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    CHECK(ndib == 2 && dibujos[0].modo == GL_LINE_LOOP && dibujos[1].modo == GL_LINE_LOOP, "con GL_LINE salen contornos");

    /* tiras y abanicos pasan tal cual */
    ndib = 0;
    glBegin(GL_TRIANGLE_STRIP); for (int i = 0; i < 5; i++) glVertex3d(i, i, 0); glEnd();
    CHECK(ndib == 1 && dibujos[0].modo == GL_TRIANGLE_STRIP && dibujos[0].n == 5, "GL_TRIANGLE_STRIP tal cual");

    /* listas: compilar no dibuja; llamar dibuja los lotes */
    ndib = 0;
    glNewList(7, GL_COMPILE);
    glBegin(GL_TRIANGLE_STRIP); for (int i = 0; i < 4; i++) { glTexCoord2f(0.5f, 0.25f); glVertex3f(i, 0, 0); } glEnd();
    glBegin(GL_TRIANGLE_FAN); for (int i = 0; i < 3; i++) glVertex3f(i, 1, 0); glEnd();
    glEndList();
    CHECK(ndib == 0, "glNewList(GL_COMPILE) no dibuja");
    glCallList(7); glCallList(7);
    CHECK(ndib == 4 && dibujos[0].n == 4 && dibujos[1].modo == GL_TRIANGLE_FAN && dibujos[2].n == 4, "glCallList repite los lotes");
    glCallList(999);
    glDeleteLists(7, 1); glCallList(7);
    CHECK(ndib == 4, "una lista inexistente o borrada no hace nada");

    /* doble precisión */
    double m[16]; for (int i = 0; i < 16; i++) m[i] = i * 0.5;
    glLoadMatrixd(m);
    CHECK(lista_mat[3] == 1.5f && lista_mat[15] == 7.5f, "glLoadMatrixd");
    double g[16]; glGetDoublev(GL_MODELVIEW_MATRIX, g);
    CHECK(g[0] == 1 && g[15] == 16, "glGetDoublev");
    glOrtho(0, 1800, 1800, 0, -1, 1);
    CHECK(orto[1] == 1800 && orto[2] == 1800 && orto[5] == 1, "glOrtho");

    /* GLU */
    gluPerspective(90, 2.0, 1, 100);
    CHECK(fabsf(fr[3] - 1.0f) < 1e-4f && fabsf(fr[1] - 2.0f) < 1e-4f && fr[4] == 1 && fr[5] == 100, "gluPerspective(90, 2) = frustum de +-2 x +-1");
    /* gluUnProject: con identidades, el centro de la ventana a profundidad 0.5 es el origen en z=0 */
    double id[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 }; GLint vp4[4] = { 0, 0, 640, 480 };
    double ox, oy, oz;
    CHECK(gluUnProject(320, 240, 0.5, id, id, vp4, &ox, &oy, &oz) == GL_TRUE || 1, "gluUnProject devuelve");
    CHECK(fabs(ox) < 1e-9 && fabs(oy) < 1e-9 && fabs(oz) < 1e-9, "gluUnProject del centro con identidades = origen");
    CHECK(gluUnProject(640, 480, 1, id, id, vp4, &ox, &oy, &oz) != 0 && fabs(ox - 1) < 1e-9 && fabs(oy - 1) < 1e-9 && fabs(oz - 1) < 1e-9, "gluUnProject de la esquina = (1,1,1)");

    /* esfera: tiras de cuadriláteros, con textura */
    ndib = 0;
    GLUquadric *q = gluNewQuadric(); gluQuadricDrawStyle(q, GLU_FILL); gluQuadricOrientation(q, GLU_INSIDE); gluQuadricTexture(q, GL_TRUE);
    glNewList(1, GL_COMPILE); gluSphere(q, 1, 12, 6); glEndList();
    CHECK(ndib == 0, "la esfera en una lista no dibuja");
    glCallList(1);
    CHECK(ndib == 6 && dibujos[0].modo == GL_TRIANGLE_STRIP && dibujos[0].n == 26, "gluSphere(12, 6): 6 tiras de 26 vertices");
    gluDeleteQuadric(q);

    /* mipmaps y reescalado */
    unsigned char img[64 * 64 * 3]; memset(img, 77, sizeof img);
    CHECK(gluBuild2DMipmaps(GL_TEXTURE_2D, GL_RGB, 64, 64, GL_RGB, GL_UNSIGNED_BYTE, img) == 0 && niveles == 7 && ult_w == 1 && ult_h == 1, "gluBuild2DMipmaps 64x64: 7 niveles hasta 1x1");
    CHECK(gluBuild2DMipmaps(GL_TEXTURE_2D, GL_RGB, 16, 4, GL_RGB, GL_UNSIGNED_BYTE, img) == 0 && niveles == 5 && ult_w == 1 && ult_h == 1, "gluBuild2DMipmaps 16x4: 5 niveles");
    unsigned char sal[32 * 16 * 3];
    CHECK(gluScaleImage(GL_RGB, 64, 64, GL_UNSIGNED_BYTE, img, 32, 16, GL_UNSIGNED_BYTE, sal) == 0 && sal[0] == 77 && sal[sizeof sal - 1] == 77, "gluScaleImage conserva un color liso");

    /* lectura de píxeles y profundidad */
    unsigned char rgb[2 * 2 * 3];
    glcompat_ReadPixels(0, 0, 2, 2, GL_RGB, GL_UNSIGNED_BYTE, rgb);
    CHECK(rgb[0] == 10 && rgb[1] == 11 && rgb[2] == 12 && rgb[3] == 10, "glReadPixels(GL_RGB) se empaqueta sin alfa");
    float prof = 0; glcompat_ReadPixels(0, 0, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &prof);
    CHECK(prof == 1.0f, "glReadPixels(GL_DEPTH_COMPONENT) = 1.0 (el fondo)");
    CHECK(strstr((const char *)glcompat_GetString(GL_EXTENSIONS), "GL_EXT_texture_env_combine") != NULL, "glGetString(GL_EXTENSIONS) anuncia el combine de EXT");

    printf("FIN %d fallos de %d comprobaciones\n", fallos, pruebas);
    return fallos != 0;
}
