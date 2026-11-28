// SPDX-License-Identifier: GPL-3.0-only
/* r600_glmark2.c - compila y enlaza con la SaguiGL 2.0 del PC los sombreadores de glmark2 de
 * tests/sgl/glmark2_sombreadores.txt (D491). Con SGL2_R600=fichero, cada programa enlazado pasa por el traductor de las
 * R6xx/R7xx y por su simulador (tests/sgl/r600_sim.c), como los de es20conf. Escribe «glmark2: N programas, M enlazados». */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <GLES2/gl2.h>
#include <EGL/egl.h>

static char *ler(const char *fn)
{
    FILE *f = fopen(fn, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *t = malloc((size_t)n + 1);
    if (!t || fread(t, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(t); return NULL; }
    t[n] = 0;
    fclose(f);
    return t;
}

static GLuint compilar(GLenum tipo, const char *src)
{
    GLuint s = glCreateShader(tipo);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512] = "";
        glGetShaderInfoLog(s, sizeof log, NULL, log);
        printf("no compila (%s): %s\n", tipo == GL_VERTEX_SHADER ? "vertices" : "fragmentos", log);
    }
    return ok ? s : 0;
}

int main(int argc, char **argv)
{
    const char *fn = argc > 1 ? argv[1] : "tests/sgl/glmark2_sombreadores.txt";
    char *t = ler(fn);
    if (!t) { printf("no se puede leer %s\n", fn); return 1; }
    EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLConfig cfg;
    EGLint n = 0;
    static const EGLint at[] = { EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE };
    static const EGLint pb[] = { EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE }, cx[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    if (!eglInitialize(d, 0, 0) || !eglChooseConfig(d, at, &cfg, 1, &n) || n < 1) { printf("sin EGL\n"); return 1; }
    EGLSurface s = eglCreatePbufferSurface(d, cfg, pb);
    EGLContext c = eglCreateContext(d, cfg, EGL_NO_CONTEXT, cx);
    if (!eglMakeCurrent(d, s, s, c)) { printf("sin contexto\n"); return 1; }
    int progs = 0, ligados = 0;
    char *p = strstr(t, "@@ vertices\n");
    while (p) {
        char *vs = p + strlen("@@ vertices\n"), *mf = strstr(vs, "@@ fragmentos\n");
        if (!mf) break;
        *mf = 0;
        char *fs = mf + strlen("@@ fragmentos\n"), *prox = strstr(fs, "@@ vertices\n");
        if (prox) *prox = 0;
        progs++;
        GLuint a = compilar(GL_VERTEX_SHADER, vs), b = compilar(GL_FRAGMENT_SHADER, fs);
        if (a && b) {
            GLuint pr = glCreateProgram();
            glAttachShader(pr, a);
            glAttachShader(pr, b);
            glLinkProgram(pr);
            GLint ok = 0;
            glGetProgramiv(pr, GL_LINK_STATUS, &ok);
            if (ok) ligados++;
            else { char log[512] = ""; glGetProgramInfoLog(pr, sizeof log, NULL, log); printf("no enlaza: %s\n", log); }
            glDeleteProgram(pr);
        }
        if (a) glDeleteShader(a);
        if (b) glDeleteShader(b);
        p = prox ? (*prox = '@', prox) : NULL;
    }
    printf("glmark2: %d programas, %d enlazados\n", progs, ligados);
    return ligados == progs ? 0 : 1;
}
