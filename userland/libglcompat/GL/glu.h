// SPDX-License-Identifier: GPL-2.0-or-later
/* GL/glu.h - la parte de GLU que usan los juegos de OpenGL 1.x, sobre ES 1.1 (D543). */
#ifndef SAGUI_GLCOMPAT_GLU_H
#define SAGUI_GLCOMPAT_GLU_H 1
#include <GL/gl.h>
#ifdef __cplusplus
extern "C" {
#endif
#define GLU_FILL     100012
#define GLU_LINE     100011
#define GLU_POINT    100010
#define GLU_SILHOUETTE 100013
#define GLU_SMOOTH   100000
#define GLU_FLAT     100001
#define GLU_NONE     100002
#define GLU_OUTSIDE  100020
#define GLU_INSIDE   100021
typedef struct GLUquadric GLUquadricObj;
typedef struct GLUquadric GLUquadric;
void gluPerspective(GLdouble fovy, GLdouble aspecto, GLdouble cerca, GLdouble lejos);
void gluOrtho2D(GLdouble l, GLdouble r, GLdouble b, GLdouble t);
void gluLookAt(GLdouble ox, GLdouble oy, GLdouble oz, GLdouble cx, GLdouble cy, GLdouble cz, GLdouble ux, GLdouble uy, GLdouble uz);
GLint gluUnProject(GLdouble wx, GLdouble wy, GLdouble wz, const GLdouble *modelo, const GLdouble *proy,
                   const GLint *vista, GLdouble *ox, GLdouble *oy, GLdouble *oz);
GLUquadric *gluNewQuadric(void);
void gluDeleteQuadric(GLUquadric *q);
void gluQuadricDrawStyle(GLUquadric *q, GLenum estilo);
void gluQuadricOrientation(GLUquadric *q, GLenum orientacion);
void gluQuadricTexture(GLUquadric *q, GLboolean t);
void gluQuadricNormals(GLUquadric *q, GLenum n);
void gluSphere(GLUquadric *q, GLdouble radio, GLint cortes, GLint pilas);
GLint gluBuild2DMipmaps(GLenum destino, GLint interno, GLsizei w, GLsizei h, GLenum formato, GLenum tipo, const void *datos);
GLint gluScaleImage(GLenum formato, GLsizei wi, GLsizei hi, GLenum tipoi, const void *entrada,
                    GLsizei wo, GLsizei ho, GLenum tipoo, void *salida);
const GLubyte *gluErrorString(GLenum e);
#ifdef __cplusplus
}
#endif
#endif
