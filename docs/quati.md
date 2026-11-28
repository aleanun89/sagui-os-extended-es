# Quati: maquetación al estilo de Publisher

> Decisión D496 (v8.5.8, rama `v8.5.8-quati`). Programa `quati`, en el menú Inicio, grupo «Accesorios» (con Pluma, Macaco, Tucán y Arara).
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
| Prueba | `tests/h496_quati.py`, `tests/h498_quati_pdfx.py`, `tests/quati_imagenes.py` |
| Ejemplos | `rootfs/ejemplos/quati/` (`tools/quati_ejemplos.py`) |

## PDF/X para imprenta (D498)

`Archivo > Exportar a PDF para imprenta` escribe **PDF/X-4** (RGB con perfil sRGB y transparencia, PDF 1.6) o **PDF/X-1a:2003** (CMYK, sin transparencia que se aplana, PDF 1.4), con `OutputIntent`
y perfil ICC incrustado, XMP, `/ID`, `Trapped`, `TrimBox`/`BleedBox` y fuentes incrustadas; antes pasa el comprobador previo (`preflight()` en `quati_pdf.h`). El perfil CMYK es propio
(`tools/gerar_icc.py` → `quati_icc.h`; no es FOGRA39: ver `docs/terceros.md`); se puede dar otro con `--icc`. Validación: `pdf_validar.validar_pdfx` y `tests/h498_quati_pdfx.py`.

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
