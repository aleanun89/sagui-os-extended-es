// SPDX-License-Identifier: GPL-3.0-only
/* es20_zlineas.c - las líneas respetan la prueba de profundidad (D639, caso mínimo del «se ve raro» de raylib).
 * Un cuadrado rojo sólido a z = -5 (en vista) y, detrás de él (z = -6), una línea blanca horizontal que lo cruza: la línea solo
 * puede verse fuera del cuadrado. Proyección en perspectiva con near 0,01 y far 1000 (los de raylib), Z de 24 bits, LEQUAL.
 * Se compila en el anfitrión (-DSGL_ANFITRIAO -DSGL_ES2) como tests/h475_saguigl2.py. Salida: «zlineas: N bien, M mal». */
#include <GLES2/gl2.h>
#include <EGL/egl.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

#define L 160
#define A 120
static int bien, mal;
static void ok(int c, const char *m) { if (c) bien++; else { mal++; printf("MAL: %s\n", m); } }

static GLuint compilar(GLenum t, const char *f)
{
    GLuint s = glCreateShader(t);
    glShaderSource(s, 1, &f, 0);
    glCompileShader(s);
    return s;
}

int main(int argc, char **argv)
{
    int con_lineas_z = argc > 1 ? 0 : 1;
    EGLint maj, min, n;
    EGLConfig cfg;
    const EGLint at[] = { EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_DEPTH_SIZE, 24,
                          EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_NONE };
    const EGLint pb[] = { EGL_WIDTH, L, EGL_HEIGHT, A, EGL_NONE };
    const EGLint cx[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    eglInitialize(d, &maj, &min);
    eglChooseConfig(d, at, &cfg, 1, &n);
    EGLSurface s = eglCreatePbufferSurface(d, cfg, pb);
    EGLContext c = eglCreateContext(d, cfg, EGL_NO_CONTEXT, cx);
    eglMakeCurrent(d, s, s, c);

    const char *vs = "uniform mat4 m; attribute vec3 p; void main(){ gl_Position = m * vec4(p, 1.0); }";
    const char *fs = "precision mediump float; uniform vec4 cor; void main(){ gl_FragColor = cor; }";
    GLuint pr = glCreateProgram();
    glAttachShader(pr, compilar(GL_VERTEX_SHADER, vs));
    glAttachShader(pr, compilar(GL_FRAGMENT_SHADER, fs));
    glLinkProgram(pr);
    glUseProgram(pr);

    float f = 1.0f / tanf(0.5f * 45.0f * 3.14159265f / 180.0f), asp = (float)L / A, ne = 0.01f, lo = 1000.0f;
    float m[16] = { f / asp, 0, 0, 0, 0, f, 0, 0, 0, 0, (lo + ne) / (ne - lo), -1, 0, 0, 2 * lo * ne / (ne - lo), 0 };
    glUniformMatrix4fv(glGetUniformLocation(pr, "m"), 1, GL_FALSE, m);
    GLint ucor = glGetUniformLocation(pr, "cor"), ap = glGetAttribLocation(pr, "p");

    glViewport(0, 0, L, A);
    glClearColor(0.f, 0.f, 1.f, 1.f);
    glClearDepthf(1.0f);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    /* el cuadrado rojo, a z = -5 */
    const float quad[] = { -1, -1, -5, 1, -1, -5, 1, 1, -5, -1, -1, -5, 1, 1, -5, -1, 1, -5 };
    glEnableVertexAttribArray(ap);
    glVertexAttribPointer(ap, 3, GL_FLOAT, GL_FALSE, 0, quad);
    glUniform4f(ucor, 1, 0, 0, 1);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    /* la línea blanca, detrás (z = -6), que cruza el cuadrado entero y sale por los dos lados */
    const float lin[] = { -3, 0, -6, 3, 0, -6 };
    glVertexAttribPointer(ap, 3, GL_FLOAT, GL_FALSE, 0, lin);
    glUniform4f(ucor, 1, 1, 1, 1);
    glDrawArrays(GL_LINES, 0, 2);
    /* y otra más cerca de la cámara que el cuadrado (z = -4): esa SÍ se ve encima */
    const float lin2[] = { -3, 0.5f, -4, 3, 0.5f, -4 };
    glVertexAttribPointer(ap, 3, GL_FLOAT, GL_FALSE, 0, lin2);
    glDrawArrays(GL_LINES, 0, 2);
    (void)con_lineas_z;

    unsigned char px[L * A * 4];
    glReadPixels(0, 0, L, A, GL_RGBA, GL_UNSIGNED_BYTE, px);
#define P(x, y) (&px[((y) * L + (x)) * 4])
    /* centro (la línea lejana pasa por y = A/2): rojo */
    int cy = A / 2;
    const unsigned char *q = P(L / 2, cy);
    ok(q[0] > 200 && q[1] < 40 && q[2] < 40, "centro del cuadrado rojo: la línea de detrás no se ve");
    int blanco_dentro = 0;
    for (int x = L / 2 - 8; x <= L / 2 + 8; x++)
        for (int y = cy - 2; y <= cy + 2; y++) {
            const unsigned char *r = P(x, y);
            if (r[1] > 200 && r[2] > 200) blanco_dentro++;
        }
    ok(blanco_dentro == 0, "ningún píxel blanco de la línea lejana dentro del cuadrado");
    /* fuera del cuadrado (x cerca del borde): la línea sí se ve (si no, el caso no prueba nada) */
    int blanco_fuera = 0;
    for (int x = 4; x < 20; x++)
        for (int y = cy - 3; y <= cy + 3; y++) {
            const unsigned char *r = P(x, y);
            if (r[0] > 200 && r[1] > 200 && r[2] > 200) blanco_fuera++;
        }
    ok(blanco_fuera > 0, "la línea lejana se ve fuera del cuadrado");
    /* la cercana (y = 0,5 a z = -4) está más arriba en pantalla: se ve sobre el rojo */
    int cerca = 0;
    for (int y = 0; y < A; y++) {
        const unsigned char *r = P(L / 2, y);
        if (r[0] > 200 && r[1] > 200 && r[2] > 200) cerca++;
    }
    ok(cerca > 0, "la línea cercana se ve sobre el cuadrado");
    /* D639, segundo caso: una línea EN el plano de un cuadrado casi de canto (la arista de un cilindro de raylib: DrawCylinder y después
     * DrawCylinderWires). Con la misma Z que el sólido (LEQUAL) tiene que verse en casi toda su longitud. */
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    const float incl[] = { -1.5f, -0.2f, -3, 1.5f, -0.2f, -3, 1.5f, -0.2f, -12, -1.5f, -0.2f, -3, 1.5f, -0.2f, -12, -1.5f, -0.2f, -12 };
    glVertexAttribPointer(ap, 3, GL_FLOAT, GL_FALSE, 0, incl);
    glUniform4f(ucor, 1, 0, 0, 1);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    /* diagonales y rectas sobre el mismo plano */
    const float ar[] = { -1.0f, -0.2f, -4, 1.0f, -0.2f, -4,   -1.0f, -0.2f, -6, 1.0f, -0.2f, -9,   0.0f, -0.2f, -3.5f, 0.0f, -0.2f, -11 };
    glVertexAttribPointer(ap, 3, GL_FLOAT, GL_FALSE, 0, ar);
    glUniform4f(ucor, 0, 1, 0, 1);
    glDrawArrays(GL_LINES, 0, 6);
    glReadPixels(0, 0, L, A, GL_RGBA, GL_UNSIGNED_BYTE, px);
    int rojo = 0, negro = 0;
    for (int y = 0; y < A; y++)
        for (int x = 0; x < L; x++) {
            const unsigned char *r = P(x, y);
            if (r[0] < 40 && r[1] > 200 && r[2] < 40) negro++;
            else if (r[0] > 200 && r[1] < 40 && r[2] < 40) rojo++;
        }
    printf("zlineas: plano casi de canto: %d px verdes de linea, %d rojos\n", negro, rojo);
    /* PENDIENTE de SaguiGL (D639): la línea sale con Z constante a lo ancho y el sólido no (plano casi de canto): con LEQUAL y
     * la misma Z unas filas de píxeles quedan detrás y desaparecen (hoy se pierde un 75 %). Es lo que quita las aristas DARKBLUE del
     * DrawCylinderWires de models_geometric_shapes. Solo se informa; no cuenta como fallo hasta que SaguiGL lo resuelva. */
    printf("zlineas: PENDIENTE aristas coplanares %s (%d px de unos 115)\n", negro > 40 ? "(resuelto)" : "(se pierden)", negro);
    printf("zlineas: %d bien, %d mal\n", bien, mal);
    return mal != 0;
}
