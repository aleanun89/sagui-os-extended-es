# Quati: maquetación al estilo de Publisher

> Decisiones D496 y D498 (v8.5.8, rama `v8.5.8-quati`) y D537 (v8.5.9, rama `v8.5.8-quati2`). Programa `quati`, en el menú Inicio, grupo «Accesorios» (con Pluma, Macaco, Tucán y Arara).
> Licencia **GPL-3.0-or-later**. Ayuda de usuario: `/ayuda/quati` (`rootfs/ayuda/quati.md`, en tres idiomas). El diseño y los límites están en la D496 de `decisoes.md`.

## Qué es

Un maquetador sencillo de páginas con cuadros (texto enlazado y con columnas, imagen, forma, línea, WordArt, tabla), guías, reglas, páginas maestras, plantillas
y combinar correspondencia, cuyo punto fuerte es **exportar a PDF de calidad**: fuentes TrueType incrustadas (subconjunto), texto seleccionable, JPEG sin recomprimir,
vectores como vectores, giros y transparencia, tamaños exactos, `TrimBox`/`BleedBox`, sangrado y marcas de corte.

## Dónde está

| Pieza | Fichero |
| --- | --- |
| Interfaz (menús, barras, inspector, lienzo, panel de páginas, gestos) | `userland/programas/quati.c` |
| Documento, estilos, historias, historial, JSON `.quati`, CSV y combinar | `userland/programas/quati_modelo.h` |
| Maquetación del texto (twips, columnas, enlaces, cursor) | `userland/programas/quati_texto.h` |
| Dibujo de las páginas: rasterizador con antialias y sumidero de PDF | `userland/programas/quati_dibujo.h` |
| Plantillas | `userland/programas/quati_plantillas.h` |
| Exportar a PDF y PNG, combinar y modo sin ventana | `userland/programas/quati_pdf.h` |
| Escritor de PDF (vectores, giros, transparencia, cajas, imágenes con alfa) | `userland/libsagui/pdf_escribir.c` |
| Lector y escritor de JSON | `userland/libsagui/json_mini.c` |
| WordArt con transparencia | `userland/libsagui/wordart.c` (`wordart_renderizar_rgba`) |
| Perfiles ICC propios (generador y datos) | `tools/gerar_icc.py`, `userland/programas/quati_icc.h` |
| Prueba | `tests/h496_quati.py`, `tests/h498_quati_pdfx.py`, `tests/h537_quati_maquetacion.py`, `tests/quati_imagenes.py` |
| Ejemplos | `rootfs/ejemplos/quati/` (`tools/quati_ejemplos.py`) |

## PDF/X para imprenta (D498)

`Archivo > Exportar a PDF para imprenta` escribe **PDF/X-4** (RGB con perfil sRGB y transparencia, PDF 1.6) o **PDF/X-1a:2003** (CMYK, sin transparencia que se aplana, PDF 1.4), con `OutputIntent`
y perfil ICC incrustado, XMP, `/ID`, `Trapped`, `TrimBox`/`BleedBox` y fuentes incrustadas; antes pasa el comprobador previo (`preflight()` en `quati_pdf.h`). El perfil CMYK es propio
(`tools/gerar_icc.py` → `quati_icc.h`; no es FOGRA39: ver `docs/terceros.md`); se puede dar otro con `--icc`. Validación: `pdf_validar.validar_pdfx` y `tests/h498_quati_pdfx.py`.

## Párrafos, listas, tabuladores y estilos (D537)

Cada historia lleva una tabla de formatos de párrafo (`par_t` en `quati_modelo.h`; el párrafo k es el que va tras k saltos de línea): alineación, interlineado, espacio antes y después,
sangrías (primera línea, izquierda, derecha), viñeta o numeración con cuatro niveles y hasta seis tabuladores (izquierda, centro, derecha y decimal, con relleno de puntos, guiones o línea).
`lay_flujo` (`quati_texto.h`) los maqueta por los cuadros enlazados y `dib_texto_cuadro` los dibuja igual en pantalla, PDF y PDF/X (las viñetas de disco, círculo y cuadrado y los rellenos de
tabulador son trazos vectoriales; en el PDF no queda ningún carácter de tabulación). Estilos con nombre de párrafo y de carácter (`pest_*`, `cest_*`): aplicar copia y enlaza, actualizar
**cambia todo el documento**. El `.quati` pasa a la **versión 2** (`parrafos`, `estilos_parrafo`, `estilos_caracter`, `cest`); los de la versión 1 se leen y reciben los estilos básicos.
Interfaz: menú **Formato**, botones `*` y `1.`, combo **Estilo** y la sección *Párrafo* del inspector. Tablas: varias líneas por celda (`\v`), unir celdas, fondo y borde por celda
(`formato_celdas`), alto de fila automático y aviso si la tabla es más alta que su cuadro. Los cuadros girados se editan en la página.

## Imprenta: aplanado, tinta total y comprobar el PDF escrito (D537)

PDF/X-1a aplana solo la caja que une los solapes de una transparencia con lo que tiene debajo; `--tac N` (300 % de serie) limita C+M+Y+K quitando tinta a CMY (`pdfw_tinta`) y
`--negro-rico` pone el K 100 % puro como C60 M40 Y40 K100; `--comprobar-pdf f.pdf [--pdfx x4|x1a]` (y *Archivo > Comprobar un PDF ya escrito...*) revisa el PDF ya escrito con una versión en C
de `tests/pdf_validar.py` (`pdf_comprobar`, `quati_pdf.h`). `--lineas` vuelca cada línea maquetada (twips, viñeta, tabuladores) para las pruebas, y `--estilo-desde`, `--aplicar-estilo`,
`--redefinir-estilo` (y las `-car`) operan con los estilos desde la línea de órdenes. Prueba: `tests/h537_quati_maquetacion.py`.
## Formas, iconos e imágenes prediseñadas (D538)

**Insertar > Formas, Iconos e Imágenes prediseñadas** abren `gal_dialogo` (`userland/libsagui/galeria_dialogo.c`) sobre la galería común de la libsagui (`/apps/galeria`, la misma de Arara;
ver D538). El cuadro nuevo es de tipo `galeria` (`quati_galeria.h`): guarda `biblioteca:id` en `wtxt`. En el PDF sale **vectorial**: `gal_ruta` entrega las curvas a `pdfw_ruta_*`
(ninguna imagen, tampoco en PDF/X); en pantalla y en el PNG, `gal_pintar` a 200 ppp por el sumidero `rgba`. Prueba: `tests/h538_galeria.py`.

## Modo sin ventana

    quati --abrir f.quati | --plantilla folleto|triptico|cartel|tarjeta|tarjetas|boletin|diploma|calendario|etiquetas
          [--papel N] [--imagen f] [--referenciar] [--sangrado dmm] [--marcas]
          [--pdf f.pdf] [--png prefijo [--dpi n]] [--combinar datos.csv|datos.mxs [--hoja]]
          [--pdfx x4|x1a] [--icc perfil.icc] [--condicion FOGRA39] [--sobreimprimir] [--preflight]
          [--guardar g.quati] [--info]

`--info` escribe cuántas páginas, cuadros e historias hay y, por historia, cuántas líneas y si el texto **cabe** o **desborda**.
`--sangrado` va en décimas de milímetro. Con `--combinar` el PDF lleva una variante por registro, o varios registros por hoja con `--hoja`.

## Calidad del PDF: cómo se comprueba

`tests/h496_quati.py` valida cada PDF con `tests/pdf_validar.py` (estructura, `xref`, `Length`, recursos, fuentes con las tablas obligatorias y suma de comprobación),
abre con FreeType (`fc-scan`) cada fuente incrustada y comprueba que las páginas no citan ninguna fuente estándar sin incrustar. Si el equipo tiene `pdffonts`, `pdftotext` y
`qpdf` (poppler), la prueba también los usa (fuentes incrustadas, texto extraído, `qpdf --check`).
