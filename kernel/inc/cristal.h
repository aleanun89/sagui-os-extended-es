// SPDX-License-Identifier: GPL-3.0-only
/* cristal.h - el estilo de ventanas «Cristal» (D662): título, bordes y barra de tareas translúcidos que dejan ver lo de
 * detrás desenfocado y teñido. Ver cristal.c. */
#ifndef SAGUI_CRISTAL_H
#define SAGUI_CRISTAL_H
#include "tipos.h"
#include "desenho.h"

#define CRISTAL_HUECOS       34   /* huecos de la caché: uno por ventana (índice en janelas[]), la barra y el menú Inicio */
#define CRISTAL_HUECO_BARRA  32
#define CRISTAL_HUECO_INICIO 33

typedef struct {
    uint32_t cor;      /* el tinte (0xRRGGBB) */
    int      alfa;     /* cuánto tinte sobre lo de detrás, 0-256 */
    int      brilho;   /* el reflejo de arriba, 0-256 */
    int      raio;     /* esquinas de arriba redondeadas (0-6 píxeles) */
} cristal_tinte_t;

bool cristal_ativo(void);          /* el esquema vigente tiene marcos de cristal */
bool cristal_transparente(void);   /* ... y con transparencia (si no, cristal opaco) */

/* Pinta en s (la pantalla, con su recorte) el cristal del rectángulo (x, y, l, a): lo que hay debajo (el escritorio y
 * las `abaixo` ventanas de más abajo) desenfocado, teñido y con el reflejo; o el degradado opaco sin transparencia.
 * El desenfoque se guarda en el hueco `hueco` (dono: de quién es) y se rehace solo si cambió lo de detrás. */
void cristal_pintar(superficie_t *s, int hueco, uint32_t dono, int x, int y, int l, int a, int abaixo, const cristal_tinte_t *t);
/* Mezcla un color sobre lo que ya hay (alfa 0-256), dentro del recorte de s. */
void cristal_misturar(superficie_t *s, int x, int y, int l, int a, uint32_t cor, int alfa);
/* Cuántos píxeles se salta la fila dy (0..raio-1) de una esquina redondeada de radio raio. */
int  cristal_canto(int raio, int dy);
/* El esquema cambió: sin cristal, se suelta la memoria de la caché. */
void cristal_tema_mudou(void);
/* Para la medida (h662): veces que se rehízo un desenfoque y veces que sirvió la caché. */
void cristal_contadores(uint32_t *rehechos, uint32_t *cache);

/* Lo pone janelas.c: compone en dst (bw x bh, cuyo (0,0) es (bx, by) de la pantalla) el escritorio y las `abaixo`
 * ventanas de más abajo, y una clave que cambia cuando cambia algo de eso en el rectángulo. */
void     janelas_compor_abaixo(int abaixo, uint32_t *dst, int bx, int by, int bw, int bh);
uint32_t janelas_chave_abaixo(int abaixo, int bx, int by, int bw, int bh);
int      janelas_qtd_ordem(void);
/* Lo pone area_trabalho.c: el fondo ya compuesto (imagen o degradado e iconos) y su versión. */
const uint32_t *area_fundo_px(int *l, int *a);
uint32_t area_fundo_versao(void);
#endif
