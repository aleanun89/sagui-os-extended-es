// SPDX-License-Identifier: GPL-2.0-or-later
/* GL/gl.h - capa de compatibilidad OpenGL 1.x de escritorio sobre OpenGL ES 1.1 (SaguiGL) (D543).
 *
 * Para portar juegos escritos contra OpenGL 1.x (modo inmediato glBegin/glEnd, listas de
 * visualización, variantes de doble precisión, glOrtho, glPolygonMode...) sin tocar sus
 * fuentes: esta cabecera incluye la de ES 1.1 (GLES/gl.h) y añade lo que falta; lo que
 * ES 1.1 ya tiene se usa tal cual (glDrawArrays, glTexImage2D, la niebla, COMBINE...).
 * La implementación es glcompat.c (se enlaza con SaguiGL). Límites conocidos:
 *   - glBegin/glEnd: GL_QUADS, GL_POLYGON y GL_QUAD_STRIP se pasan a triángulos; con
 *     glPolygonMode(GL_LINE) salen como contornos (GL_LINE_LOOP).
 *   - Las listas guardan solo la geometría (los bloques glBegin/glEnd); el estado dentro
 *     de una lista (colores, matrices, texturas) se aplica en el momento y no al llamarla.
 *   - glReadPixels(GL_DEPTH_COMPONENT) no existe en ES 1.1: devuelve 1.0 (el fondo).
 *   - Sin luces, sin glEvalMesh ni nada de lo que ES 1.1 no tiene.
 */
#ifndef SAGUI_GLCOMPAT_GL_H
#define SAGUI_GLCOMPAT_GL_H 1

#include <GLES/gl.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef double GLdouble;
typedef double GLclampd;

#ifndef GL_QUADS
#define GL_QUADS                0x0007
#define GL_QUAD_STRIP           0x0008
#define GL_POLYGON              0x0009
#endif
#define GL_POINT                0x1B00
#define GL_LINE                 0x1B01
#define GL_FILL                 0x1B02
#define GL_COMPILE              0x1300
#define GL_COMPILE_AND_EXECUTE  0x1301
#define GL_DEPTH_COMPONENT      0x1902
#define GL_DOUBLE               0x140A
#define GL_CLAMP                0x2900
#define GL_BGR                  0x80E0
#define GL_BGRA                 0x80E1
#define GL_POLYGON_OFFSET_LINE  0x2A02
#define GL_POLYGON_OFFSET_POINT 0x2A01

/* SaguiGL ya trae su propio glBegin/glEnd (el de su API v6): los de esta capa llevan otro nombre en el enlace. */
#define glBegin glcompat_Begin
#define glEnd glcompat_End
#define glVertex2i glcompat_Vertex2i
#define glVertex2f glcompat_Vertex2f
#define glVertex2d glcompat_Vertex2d
#define glVertex3f glcompat_Vertex3f
#define glVertex3d glcompat_Vertex3d
#define glVertex3fv glcompat_Vertex3fv
#define glTexCoord2f glcompat_TexCoord2f
#define glTexCoord2d glcompat_TexCoord2d
#define glColor3f glcompat_Color3f
#define glColor3d glcompat_Color3d
#define glColor3fv glcompat_Color3fv
#define glColor3ub glcompat_Color3ub
#define glNormal3f glcompat_Normal3f

/* Modo inmediato */
void glBegin(GLenum modo);
void glEnd(void);
void glVertex2i(GLint x, GLint y);
void glVertex2f(GLfloat x, GLfloat y);
void glVertex2d(GLdouble x, GLdouble y);
void glVertex3f(GLfloat x, GLfloat y, GLfloat z);
void glVertex3d(GLdouble x, GLdouble y, GLdouble z);
void glVertex3fv(const GLfloat *v);
void glTexCoord2f(GLfloat s, GLfloat t);
void glTexCoord2d(GLdouble s, GLdouble t);
void glColor3f(GLfloat r, GLfloat g, GLfloat b);
void glColor3d(GLdouble r, GLdouble g, GLdouble b);
void glColor3fv(const GLfloat *v);
void glColor3ub(GLubyte r, GLubyte g, GLubyte b);
void glNormal3f(GLfloat x, GLfloat y, GLfloat z);
/* glColor4f y glColor4ub son de ES 1.1: se envuelven para que el modo inmediato sepa el color actual. */
#ifndef GLCOMPAT_IMPL
#define glColor4f   glcompat_Color4f
#define glColor4ub  glcompat_Color4ub
#endif
void glcompat_Color4f(GLfloat r, GLfloat g, GLfloat b, GLfloat a);
void glcompat_Color4ub(GLubyte r, GLubyte g, GLubyte b, GLubyte a);

/* Matrices y doble precisión */
void glOrtho(GLdouble l, GLdouble r, GLdouble b, GLdouble t, GLdouble n, GLdouble f);
void glRotated(GLdouble a, GLdouble x, GLdouble y, GLdouble z);
void glTranslated(GLdouble x, GLdouble y, GLdouble z);
void glScaled(GLdouble x, GLdouble y, GLdouble z);
void glLoadMatrixd(const GLdouble *m);
void glGetDoublev(GLenum pname, GLdouble *p);
void glClearDepth(GLclampd d);
void glDepthRange(GLclampd n, GLclampd f);
void glFogi(GLenum pname, GLint v);

/* Estado */
void glPolygonMode(GLenum cara, GLenum modo);

/* Listas de visualización */
GLuint glGenLists(GLsizei n);
void glNewList(GLuint lista, GLenum modo);
void glEndList(void);
void glCallList(GLuint lista);
void glDeleteLists(GLuint lista, GLsizei n);

/* Lo que ES 1.1 tiene pero con otras reglas: se envuelve (el código del juego no cambia). */
#ifndef GLCOMPAT_IMPL
#define glReadPixels        glcompat_ReadPixels
#define glGetString         glcompat_GetString
#define glVertexPointer     glcompat_VertexPointer
#define glColorPointer      glcompat_ColorPointer
#define glTexCoordPointer   glcompat_TexCoordPointer
#define glEnableClientState  glcompat_EnableClientState
#define glDisableClientState glcompat_DisableClientState
#endif
void glcompat_ReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum formato, GLenum tipo, void *datos);
const GLubyte *glcompat_GetString(GLenum nombre);
void glcompat_VertexPointer(GLint n, GLenum tipo, GLsizei paso, const void *p);
void glcompat_ColorPointer(GLint n, GLenum tipo, GLsizei paso, const void *p);
void glcompat_TexCoordPointer(GLint n, GLenum tipo, GLsizei paso, const void *p);
void glcompat_EnableClientState(GLenum a);
void glcompat_DisableClientState(GLenum a);

#ifdef __cplusplus
}
#endif
#endif
