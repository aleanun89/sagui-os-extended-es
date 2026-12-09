// SPDX-License-Identifier: GPL-3.0-only
/* es20_vao_inst.c - GL_OES_vertex_array_object y GL_EXT_instanced_arrays de la SaguiGL 2.0 (D639, para raylib).
 * Se compila en el anfitrión (-DSGL_ANFITRIAO -DSGL_ES2). Salida: «vao_inst: N bien, M mal». */
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <EGL/egl.h>
#include <stdio.h>
#include <string.h>

#define L 120
#define A 60
static int bien, mal;
static void ok(int c, const char *m) { if (c) bien++; else { mal++; printf("MAL: %s\n", m); } }

static GLuint compilar(GLenum t, const char *f)
{
    GLuint s = glCreateShader(t);
    glShaderSource(s, 1, &f, 0);
    glCompileShader(s);
    return s;
}

static unsigned char px[L * A * 4];
static const unsigned char *P(int x, int y) { return &px[(y * L + x) * 4]; }
static void ler(void) { glReadPixels(0, 0, L, A, GL_RGBA, GL_UNSIGNED_BYTE, px); }
static int cor(int x, int y, int r, int g, int b) { const unsigned char *q = P(x, y); return q[0] == r && q[1] == g && q[2] == b; }

int main(void)
{
    EGLint maj, min, n;
    EGLConfig cfg;
    const EGLint at[] = { EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_DEPTH_SIZE, 16,
                          EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_NONE };
    const EGLint pb[] = { EGL_WIDTH, L, EGL_HEIGHT, A, EGL_NONE };
    const EGLint cx[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    eglInitialize(d, &maj, &min);
    eglChooseConfig(d, at, &cfg, 1, &n);
    EGLSurface s = eglCreatePbufferSurface(d, cfg, pb);
    EGLContext c = eglCreateContext(d, cfg, EGL_NO_CONTEXT, cx);
    eglMakeCurrent(d, s, s, c);

    const char *ext = (const char *)glGetString(GL_EXTENSIONS);
    ok(strstr(ext, "GL_OES_vertex_array_object") && strstr(ext, "GL_EXT_instanced_arrays"), "las dos extensiones se anuncian");
    ok(ext[strlen(ext) - 1] == ' ', "la lista de extensiones acaba en espacio (raylib parte por los espacios y perdería la última)");
    /* eglGetProcAddress las conoce (así las carga raylib) */
    PFNGLGENVERTEXARRAYSOESPROC gen = (PFNGLGENVERTEXARRAYSOESPROC)eglGetProcAddress("glGenVertexArraysOES");
    PFNGLBINDVERTEXARRAYOESPROC bind = (PFNGLBINDVERTEXARRAYOESPROC)eglGetProcAddress("glBindVertexArrayOES");
    PFNGLDELETEVERTEXARRAYSOESPROC del = (PFNGLDELETEVERTEXARRAYSOESPROC)eglGetProcAddress("glDeleteVertexArraysOES");
    PFNGLVERTEXATTRIBDIVISOREXTPROC div = (PFNGLVERTEXATTRIBDIVISOREXTPROC)eglGetProcAddress("glVertexAttribDivisorEXT");
    PFNGLDRAWARRAYSINSTANCEDEXTPROC dai = (PFNGLDRAWARRAYSINSTANCEDEXTPROC)eglGetProcAddress("glDrawArraysInstancedEXT");
    PFNGLDRAWELEMENTSINSTANCEDEXTPROC dei = (PFNGLDRAWELEMENTSINSTANCEDEXTPROC)eglGetProcAddress("glDrawElementsInstancedEXT");
    ok(gen && bind && del && div && dai && dei, "eglGetProcAddress devuelve las siete funciones");
    if (!(gen && bind && del && div && dai && dei)) { printf("vao_inst: %d bien, %d mal\n", bien, mal); return 1; }

    const char *vs = "attribute vec2 p; attribute vec2 off; void main(){ gl_Position = vec4(p + off, 0.0, 1.0); }";
    const char *fs = "precision mediump float; uniform vec4 cor; void main(){ gl_FragColor = cor; }";
    GLuint pr = glCreateProgram();
    glAttachShader(pr, compilar(GL_VERTEX_SHADER, vs));
    glAttachShader(pr, compilar(GL_FRAGMENT_SHADER, fs));
    glBindAttribLocation(pr, 0, "p");
    glBindAttribLocation(pr, 1, "off");
    glLinkProgram(pr);
    glUseProgram(pr);
    glUniform4f(glGetUniformLocation(pr, "cor"), 1, 0, 0, 1);
    glViewport(0, 0, L, A);
    glClearColor(0, 0, 1, 1);

    /* un cuadrado pequeño (0,2 de lado en coordenadas de recorte) con índices */
    const float quad[] = { -0.1f, -0.1f, 0.1f, -0.1f, 0.1f, 0.1f, -0.1f, 0.1f };
    const unsigned short idx[] = { 0, 1, 2, 0, 2, 3 };
    const float offs[] = { -0.6f, 0, 0, 0, 0.6f, 0 };
    GLuint vb[3];
    glGenBuffers(3, vb);
    glBindBuffer(GL_ARRAY_BUFFER, vb[0]); glBufferData(GL_ARRAY_BUFFER, sizeof quad, quad, GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, vb[1]); glBufferData(GL_ARRAY_BUFFER, sizeof offs, offs, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, vb[2]); glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof idx, idx, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);

    /* 1) VAO: los atributos y los índices quedan en el VAO; con el VAO 0 ligado no hay nada */
    GLuint vao;
    gen(1, &vao);
    bind(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vb[0]);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, vb[2]);
    glVertexAttrib2f(1, 0, 0);
    bind(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    ler();
    ok(cor(L / 2, A / 2, 0, 0, 255), "con el VAO 0 ligado (sin atributos) no se dibuja nada");
    bind(vao);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, 0);
    ler();
    ok(cor(L / 2, A / 2, 255, 0, 0), "con el VAO ligado se dibuja con sus atributos y sus índices");
    ok(cor(L / 2 + 40, A / 2, 0, 0, 255), "...y solo en el centro");
    ok(glIsVertexArrayOES(vao) == GL_TRUE, "glIsVertexArrayOES");

    /* 2) instanciado: el atributo 1 (desplazamiento) avanza una vez por instancia */
    glBindBuffer(GL_ARRAY_BUFFER, vb[1]);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(1);
    div(1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    dei(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, 0, 3);
    ler();
    ok(cor(L / 2 - 36, A / 2, 255, 0, 0) && cor(L / 2, A / 2, 255, 0, 0) && cor(L / 2 + 36, A / 2, 255, 0, 0), "DrawElementsInstanced: tres cuadrados en sus desplazamientos");
    ok(cor(L / 2 - 18, A / 2, 0, 0, 255), "...y nada entre ellos");
    glClear(GL_COLOR_BUFFER_BIT);
    const float seis[] = { -0.1f, -0.1f, 0.1f, -0.1f, 0.1f, 0.1f, -0.1f, -0.1f, 0.1f, 0.1f, -0.1f, 0.1f };
    bind(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, seis);
    glBindBuffer(GL_ARRAY_BUFFER, vb[1]);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, 0);
    div(1, 2);       /* divisor 2: las instancias 0 y 1 usan el desplazamiento 0, la 2 el 1 */
    dai(GL_TRIANGLES, 0, 6, 3);
    ler();
    ok(cor(L / 2 - 36, A / 2, 255, 0, 0) && cor(L / 2, A / 2, 255, 0, 0) && cor(L / 2 + 36, A / 2, 0, 0, 255),
       "DrawArraysInstanced con divisor 2 (el VAO 0 es independiente del otro)");
    /* 3) un atributo mat4 (como el instanceTransform de raylib: 4 ubicaciones seguidas con divisor 1), con el VAO */
    {
        const char *vs4 = "attribute vec2 p; attribute mat4 mi; void main(){ gl_Position = mi * vec4(p, 0.0, 1.0); }";
        GLuint p4 = glCreateProgram();
        glAttachShader(p4, compilar(GL_VERTEX_SHADER, vs4));
        glAttachShader(p4, compilar(GL_FRAGMENT_SHADER, fs));
        glLinkProgram(p4);
        GLint lp = glGetAttribLocation(p4, "p"), lm = glGetAttribLocation(p4, "mi");
        ok(lp >= 0 && lm >= 0, "glGetAttribLocation de un atributo mat4");
        if (lp >= 0 && lm >= 0) {
            glUseProgram(p4);
            glUniform4f(glGetUniformLocation(p4, "cor"), 0, 1, 0, 1);
            float mats[2][16] = { { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -0.5f, 0, 0, 1 }, { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0.5f, 0, 0, 1 } };
            GLuint mb;
            glGenBuffers(1, &mb);
            glBindBuffer(GL_ARRAY_BUFFER, mb);
            glBufferData(GL_ARRAY_BUFFER, sizeof mats, mats, GL_STATIC_DRAW);
            GLuint v2;
            gen(1, &v2);
            bind(v2);
            glBindBuffer(GL_ARRAY_BUFFER, vb[0]);
            glVertexAttribPointer(lp, 2, GL_FLOAT, GL_FALSE, 0, 0);
            glEnableVertexAttribArray(lp);
            glBindBuffer(GL_ARRAY_BUFFER, mb);
            for (int i = 0; i < 4; i++) {
                glVertexAttribPointer(lm + i, 4, GL_FLOAT, GL_FALSE, 64, (const void *)(unsigned long)(i * 16));
                glEnableVertexAttribArray(lm + i);
                div(lm + i, 1);
            }
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, vb[2]);
            glClear(GL_COLOR_BUFFER_BIT);
            dei(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, 0, 2);
            ler();
            ok(cor(L / 2 - 30, A / 2, 0, 255, 0) && cor(L / 2 + 30, A / 2, 0, 255, 0) && cor(L / 2, A / 2, 0, 0, 255), "atributo mat4 por instancia: dos cuadrados verdes");
            bind(0);
        }
    }
    /* 4) D639b: el instanciado por la GPU (partido en dibujos normales con los atributos con divisor como constantes) y el de la CPU
     * dan los mismos píxeles. En el anfitrión no hay GPU: aquí se comprueba que el interruptor no cambia nada; la comparación
     * con la GPU de verdad (VirGL) la hace tests/h480_saguigl2_virgl.py con «es20demo -i». */
    {
        extern void sgl2_gpu_inst_modo(int on);
        static unsigned char c1[L * A * 4];
        bind(0);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glUseProgram(pr);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, seis);
        glBindBuffer(GL_ARRAY_BUFFER, vb[1]);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, 0);
        div(1, 1);
        sgl2_gpu_inst_modo(1);
        glClear(GL_COLOR_BUFFER_BIT);
        dai(GL_TRIANGLES, 0, 6, 3);
        ler();
        memcpy(c1, px, sizeof c1);
        sgl2_gpu_inst_modo(0);
        glClear(GL_COLOR_BUFFER_BIT);
        dai(GL_TRIANGLES, 0, 6, 3);
        ler();
        sgl2_gpu_inst_modo(1);
        ok(memcmp(c1, px, sizeof c1) == 0, "el instanciado da los mismos píxeles con el interruptor de la GPU encendido y apagado");
        ok(cor(L / 2 - 36, A / 2, 255, 0, 0) && cor(L / 2 + 36, A / 2, 255, 0, 0), "...y dibuja las instancias");
    }
    div(1, 0);
    bind(vao);
    del(1, &vao);
    ok(glIsVertexArrayOES(vao) == GL_FALSE, "glDeleteVertexArraysOES");
    ok(glGetError() == GL_NO_ERROR, "sin errores de GL");
    printf("vao_inst: %d bien, %d mal\n", bien, mal);
    return mal != 0;
}
