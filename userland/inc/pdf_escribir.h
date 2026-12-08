// SPDX-License-Identifier: GPL-2.0-or-later
/* pdf_escribir.h - escritor de PDF mínimo de la libsagui (mejora 116, D291).
 *
 * Crea PDF 1.4 con texto, rectángulos y líneas usando las 14 fuentes estándar
 * (Helvetica, Times y Courier con sus variantes, codificación WinAnsi: los acentos
 * de Latin-1 salen bien) y el contenido comprimido con Flate (deflar + cabecera
 * zlib). Incrusta las fuentes del sistema que use el texto (D319); las 14 estándar no.
 *
 * Todas las medidas van en TWIPS (1/20 de punto, como RTF), con el origen arriba a
 * la izquierda de la hoja y la "y" creciendo hacia abajo: el escritor lo invierte.
 * No usa coma flotante (la libsagui se compila sin ella, D076).
 *
 *   pdfw_t *w = pdfw_criar(PDFW_A4);
 *   pdfw_pagina(w);
 *   pdfw_texto(w, 1440, 1440 + 240, PDFW_SANS, PDFW_NEGRITA, 240, 0x000000, "Hola", 4, 0);
 *   uint8_t *dados; int n;
 *   pdfw_finalizar(w, &dados, &n);   // y a escribir; libera(dados) y pdfw_liberar(w)
 */
#ifndef SAGUI_PDF_ESCRIBIR_H
#define SAGUI_PDF_ESCRIBIR_H
#include "sagui.h"
#include "fontes_pdf.h"

#define PDFW_A4     0
#define PDFW_CARTA  1
/* Familias y estilos (el estilo es una máscara). */
#define PDFW_SANS   0       /* Helvetica */
#define PDFW_SERIF  1       /* Times */
#define PDFW_MONO   2       /* Courier */
#define PDFW_NEGRITA  1
#define PDFW_CURSIVA  2

typedef struct pdfw pdfw_t;

/* ---- fuentes del sistema (D319) ----
 * Las familias 0..2 son las clásicas (Helvetica, Times y Courier estándar). Las de numero >= 3
 * son fuentes TrueType/OpenType instaladas (/fontes, /apps/fuentes, /home/fuentes): las pone un
 * proveedor (userland/libfontes/familias.c, que usa la FPU y por eso no está en la libsagui; solo
 * lo instalan los programas que enlazan FONTES_OBJ, como Pluma). Sin proveedor, o si la fuente ya
 * no se puede abrir, todo se comporta como antes: una familia >= 3 mide, dibuja y exporta como
 * Helvetica. El PDF incrusta las fuentes del sistema usadas (subconjunto TrueType con FontFile2;
 * OpenType CFF entera con FontFile3). */
#define PDFW_FAM_SIS 3
#define PDFW_FAM_MAX 249
typedef struct {
    int  (*ancho)(int fam, int est, unsigned char c);        /* milésimas de em; -1 = esa fuente no está */
    bool (*info)(int fam, int est, pdfw_finfo_t *i);          /* para incrustar; false = no se puede */
    uint8_t *(*archivo)(int fam, int est, const uint8_t *usadas, int *n, int *original);  /* aloca; false... NULL = no */
    /* Un glifo de un carácter Latin-1 como mapa de cobertura 0..255 (l x a, con el desplazamiento ox, oy
     * respecto a la línea base); NULL = dibujar con la fuente 8x16. Vale para las clásicas y las del sistema. */
    const uint8_t *(*glifo)(int fam, int est, unsigned char c, int px, int *l, int *a, int *ox, int *oy);
    int  (*cantidad)(void);                                  /* mayor número de familia + 1 (>= 3) */
    const char *(*nombre)(int fam);                          /* nombre de familia; NULL si no existe */
    int  (*resolver)(const char *nombre);                    /* familia del sistema por nombre (sin distinguir mayúsculas), -1 = no hay */
    int  (*clase)(int fam);                                  /* 0 sans, 1 serif, 2 mono: la clásica más parecida */
    int  (*actualizar)(void);                                /* vuelve a mirar las carpetas; devuelve cuántas familias nuevas */
    int  (*estilos)(int fam);                                /* D327: estilos que trae la familia, máscara con el bit (1 << est),
                                                              * est = RTE_NEGRITA | RTE_CURSIVA (0 normal ... 3 negrita cursiva); NULL = los cuatro */
} fuentes_prov_t;
void fuentes_prov_instalar(const fuentes_prov_t *p);
const fuentes_prov_t *fuentes_prov_obter(void);
/* Nombre de la familia clásica o del sistema ("Arial", "Times New Roman", "Courier New" o la del sistema). */
const char *pdfw_nombre_familia(int fam);

/* Tamaño de la hoja en twips (A4 = 11906 x 16838, Carta = 12240 x 15840). */
void    pdfw_papel_tamanho(int papel, int *largura, int *altura);
/* Ancho de un carácter Latin-1 en milésimas de em (0 si no se dibuja). */
int     pdfw_largura_char(int familia, int estilo, unsigned char c);
/* Ancho de un texto en twips para un cuerpo de "tam" twips. */
int     pdfw_largura_texto(int familia, int estilo, int tam, const char *t, int n);

pdfw_t *pdfw_criar(int papel);
void    pdfw_tamanho(pdfw_t *w, int largura, int altura);       /* hoja de tamaño propio (twips) */
void    pdfw_liberar(pdfw_t *w);
void    pdfw_titulo(pdfw_t *w, const char *titulo);          /* /Info /Title (Latin-1) */
bool    pdfw_pagina(pdfw_t *w);                              /* abre una página nueva */
/* Texto con la línea base en (x, y). "extra" son twips que se suman a cada espacio
 * (para justificar). */
void    pdfw_texto(pdfw_t *w, int x, int y, int familia, int estilo, int tam, uint32_t cor,
                   const char *t, int n, int extra);
void    pdfw_retangulo(pdfw_t *w, int x, int y, int l, int a, uint32_t cor);   /* relleno */
void    pdfw_linha(pdfw_t *w, int x0, int y0, int x1, int y1, int espessura, uint32_t cor);
/* Imágenes (D296): la esquina de arriba a la izquierda en (x, y) y el tamaño l x a, en twips.
 * pdfw_imagem_rgb: píxeles 0x00RRGGBB (pw x ph), guardados como RGB de 8 bits con Flate.
 * pdfw_imagem_jpeg: un JPEG baseline tal cual (DCTDecode), con sus píxeles y componentes (1 o 3).
 * false = sin memoria, sin página abierta o demasiadas imágenes. */
bool    pdfw_imagem_rgb(pdfw_t *w, int x, int y, int l, int a, const uint32_t *px, int pw, int ph);
bool    pdfw_imagem_jpeg(pdfw_t *w, int x, int y, int l, int a, const uint8_t *jpg, int n, int pw, int ph, int ncomp);
/* Imagen RGB con canal alfa (0..255, un byte por píxel): se guarda con máscara suave (/SMask). alfa NULL = como pdfw_imagem_rgb.
 * Una imagen que se repite (mismos bytes y tamaño) se guarda una sola vez en el archivo (D496). */
bool    pdfw_imagem_rgba(pdfw_t *w, int x, int y, int l, int a, const uint32_t *px, const uint8_t *alfa, int pw, int ph);

/* ---- gráficos vectoriales y metadatos (D496, Quati) ----
 * Colores 0xAARRGGBB (alfa 0 = no se pinta). Las coordenadas siguen siendo twips con el origen arriba a la izquierda. */
void    pdfw_autor(pdfw_t *w, const char *autor);           /* /Info /Author (Latin-1) */
void    pdfw_productor(pdfw_t *w, const char *productor);   /* /Info /Producer */
/* TrimBox = tx,ty,tl,ta (el corte final de la hoja) y BleedBox = ese rectángulo más el sangrado, en todas las páginas. */
void    pdfw_cajas(pdfw_t *w, int tx, int ty, int tl, int ta, int sangrado);
void    pdfw_guardar(pdfw_t *w);                            /* q: guarda el estado gráfico (giros, recortes, transparencia) */
void    pdfw_restaurar(pdfw_t *w);                          /* Q */
/* Giro en grados enteros, en el sentido de las agujas del reloj, alrededor de (cx, cy); vale hasta el siguiente pdfw_restaurar.
 * Texto, imágenes y trazos que se dibujen después salen girados. */
void    pdfw_girar(pdfw_t *w, int cx, int cy, int grados);
void    pdfw_recorte(pdfw_t *w, int x, int y, int l, int a);    /* recorta a un rectángulo (dentro de guardar/restaurar) */
void    pdfw_opacidad(pdfw_t *w, int relleno, int linea);       /* 0..255, para lo que se pinte después (dentro de guardar/restaurar) */
void    pdfw_ruta_mover(pdfw_t *w, int x, int y);
void    pdfw_ruta_linea(pdfw_t *w, int x, int y);
void    pdfw_ruta_curva(pdfw_t *w, int x1, int y1, int x2, int y2, int x3, int y3);   /* Bézier cúbica */
void    pdfw_ruta_cerrar(pdfw_t *w);
/* Pinta la ruta: relleno y/o línea (grosor en twips; guiones 0 continua, 1 rayas, 2 puntos). Cada color lleva su alfa. */
void    pdfw_ruta_pintar(pdfw_t *w, uint32_t relleno, uint32_t linea, int grosor, int guiones);

/* ---- PDF/X para imprenta (D498) ----
 * PDFW_X4: PDF 1.6 con RGB y transparencia; el RGB se declara como sRGB con un perfil ICC incrustado (pdfw_perfil_rgb, obligatorio). PDFW_X1A (X-1a:2003, PDF 1.4):
 * todo el color sale en DeviceCMYK (el RGB se convierte con pdfw_rgb_a_cmyk, también en las imágenes; un JPEG en RGB se decodifica y se recomprime), sin
 * transparencia (el color con alfa se mezcla con blanco: quien llama debe aplanar antes lo que tenga algo debajo). En los dos: OutputIntent con el perfil de
 * salida CMYK (pdfw_intencion, obligatorio), XMP con pdfxid:GTS_PDFXVersion, Info con GTS_PDFXVersion, Trapped /False, fechas, /ID, y TrimBox y BleedBox en todas las
 * páginas (pdfw_cajas; si no se pusieron, la hoja entera). pdfw_finalizar devuelve false si falta un perfil. */
#define PDFW_X_NINGUNO 0
#define PDFW_X4        1
#define PDFW_X1A       2
void    pdfw_pdfx(pdfw_t *w, int perfil);
void    pdfw_intencion(pdfw_t *w, const uint8_t *icc, int n, const char *id, const char *condicion, const char *registro);   /* perfil CMYK de salida */
void    pdfw_perfil_rgb(pdfw_t *w, const uint8_t *icc, int n);                       /* X-4: el espacio del RGB sin perfil (DefaultRGB) */
void    pdfw_negro_sobreimpreso(pdfw_t *w, bool si);                                  /* X-1a: el texto en negro puro (K 100 %) se sobreimprime */
void    pdfw_fecha(pdfw_t *w, uint32_t utc);                                          /* creación y modificación (0 = ahora, solo en PDF/X) */
void    pdfw_rgb_a_cmyk(int r, int g, int b, int *c, int *m, int *y, int *k);         /* 0..255 -> 0..1000, la conversión del X-1a */
void    pdfw_tinta(pdfw_t *w, int tac_pct, bool negro_rico);                          /* X-1a: límite de tinta total (% de C+M+Y+K; 0 = sin límite) y negro enriquecido (D537) */

/* Cierra el documento; *dados se reserva con aloca (libera(*dados)). false = sin memoria
 * o sin páginas. */
bool    pdfw_finalizar(pdfw_t *w, uint8_t **dados, int *n);
int     pdfw_paginas(const pdfw_t *w);

#endif
