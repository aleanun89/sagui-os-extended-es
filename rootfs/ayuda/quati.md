<!-- categoria: Juegos y aplicaciones; orden: 31; titulo: Quati -->
# Quati: maquetación

**Quati** (`/apps/bin/quati`, en **Inicio > Accesorios**) maqueta folletos, trípticos, carteles, tarjetas, boletines, diplomas y
calendarios al estilo de Microsoft Publisher, pero sencillo, y **exporta a PDF de calidad**: las fuentes van incrustadas, el texto se puede
seleccionar y buscar, los JPEG no se recomprimen, los vectores son vectores y las hojas miden exactamente lo que dices (con sangrado y marcas de
corte para la imprenta). Sus archivos son `.quati` (un JSON de texto legible, con las imágenes incrustadas o por ruta).

    quati                                  abre un documento vacío
    quati /ejemplos/quati/boletin.quati
    quati --plantilla folleto --pdf folleto.pdf --png folleto
    quati --abrir f.quati --pdf f.pdf --marcas --sangrado 30      PDF para imprenta (sangrado en décimas de milímetro)
    quati --abrir f.quati --pdf f.pdf --pdfx x4|x1a [--icc perfil.icc --condicion FOGRA39] [--sobreimprimir] [--preflight]
    quati --plantilla tarjetas --combinar contactos.csv --hoja --pdf tarjetas.pdf

## La pantalla

- **Arriba**, el menú, la barra de herramientas (*Elegir*, *Texto*, *Imagen*, *Forma*, *Línea*, *WordArt*, *Tabla*...) y la barra de formato del
  texto (fuente, cuerpo, negrita, cursiva, subrayado, color, alineación e interlineado).
- **Izquierda, el panel de páginas** con una miniatura de cada una; los botones crean, duplican, borran y reordenan páginas.
- **Centro, el tablero** con las **reglas en milímetros** (arrastra desde una regla para sacar una **guía**), los márgenes en azul y la retícula.
- **Derecha, el inspector** con las propiedades de lo elegido (posición, tamaño, giro, relleno, línea, columnas, ajuste de la imagen...).
  Sin nada elegido muestra las de la página: papel (A4, A5, A3, A6, Carta, tarjeta de visita, cuadrado), orientación, márgenes, sangrado,
  **dos páginas enfrentadas**, página maestra, título y autor del documento.

## Los cuadros

Todo en Quati es un **cuadro** que se coloca donde quieras y se apila por capas. Elige la herramienta y **arrastra en la página**:

| Cuadro | Qué es |
| --- | --- |
| **Texto** | texto enriquecido: fuente, cuerpo, negrita, cursiva, subrayado, color, alineación (también justificada), interlineado, **columnas** y margen interior |
| **Imagen** | PNG, JPEG, GIF o BMP; se **rellena**, se **ajusta** o se **estira** al cuadro, con recorte |
| **Forma** | rectángulo, redondeado, elipse, triángulo, rombo, estrella o flecha, con relleno y línea con transparencia |
| **Línea** | recta, con rayas o puntos y flechas |
| **WordArt** | los títulos con efectos de Pluma (20 estilos) |
| **Tabla** | filas y columnas con la primera fila de títulos; **doble clic** en una celda para escribir |

Con el puntero: clic elige (Mayús suma); arrastrar mueve; las asas cambian el tamaño y la de arriba **gira**; las flechas del teclado mueven. En
*Organizar*: traer al frente, enviar atrás, **agrupar**, alinear, distribuir y girar 90 grados. **Ctrl+C**, **Ctrl+X**, **Ctrl+V**, **Ctrl+D**
(duplicar), **Supr**, **Ctrl+Z** y **Ctrl+Y** (deshacer y rehacer) funcionan como siempre. Arrastrar un cuadro a otra página lo pasa a ella.

Escribe en un cuadro de texto con **doble clic** (o *Intro* si está elegido); **Esc** termina. Las teclas de siempre (flechas, Inicio, Fin, Mayús para
seleccionar, **Ctrl+A/C/X/V**, **Ctrl+B/I/U**). El formato se aplica a la selección y, sin selección, a lo que escribas después; con el cuadro elegido
(sin escribir) afecta a todo su texto.

## Texto enlazado

Cuando el texto no cabe, el cuadro enseña un cuadradito rojo con «+». Tienes dos caminos:

- **Organizar > Continuar en un cuadro nuevo** crea otro cuadro igual en la página siguiente (y la página si hace falta) y le pasa el texto sobrante.
- **Organizar > Enlazar con otro cuadro de texto**: con un cuadro elegido, haz clic en otro cuadro de texto **vacío** (en esta página o en otra) y el
  texto continúa en él. Los cuadros enlazados llevan un cuadradito verde «>». **Romper el enlace** los separa.

## Guías, retícula y ajuste

*Ver > Ajuste a la retícula y a las guías* hace que lo que mueves se pegue a las guías, a los márgenes, al centro y a los bordes de la página. Las
guías se arrastran desde las reglas, se mueven arrastrándolas y se quitan arrastrándolas fuera. *Ver > Dos páginas enfrentadas* muestra los pliegos
de un libro (la primera página sola a la derecha). El zoom «Tamaño real» muestra la hoja a 96 puntos por pulgada.

## Párrafos, listas, tabuladores y estilos

El formato es **por párrafo** (lo que va entre dos Intro): el menú **Formato** y la barra de formato lo aplican a los párrafos de la selección (o al del cursor), y con el cuadro elegido
(sin escribir) a todos. **Intro** copia el formato del párrafo al nuevo.

- **Párrafo...** (el mismo diálogo de Pluma) y la sección *Párrafo* del inspector: alineación, interlineado, espacio antes y después y sangrías (izquierda, derecha y de primera línea).
- **Viñetas y numeración**: los botones `*` y `1.` de la barra o el menú *Formato* (disco, círculo, cuadrado, guion, flecha; `1.`, `1)`, `a)`, `A.`, `i.`, `I.`). **Tab** baja de nivel y
  **Mayús+Tab** sube (cuatro niveles); en un párrafo sin lista, Tab escribe un tabulador. La numeración sigue de un cuadro enlazado al siguiente y se reinicia si cambia la clase.
- **Tabuladores...**: escribe la posición en mm y el tipo (`i` izquierda, `c` centro, `d` derecha, `p` decimal) y, si quieres relleno, un punto, un guion o un subrayado: `50c 120d.`
  Sin tabuladores, el salto es cada 12,5 mm.
- **Estilos con nombre**: de párrafo (Título, Subtítulo, Cuerpo, Pie de foto, Cita, Viñetas...) y de carácter (Énfasis, Importante, Código). Elige uno en el combo **Estilo** de la barra (o
  en el inspector). *Formato > Crear estilo de párrafo desde el párrafo* guarda el aspecto del párrafo con un nombre; *Actualizar el estilo del párrafo* **cambia todo el documento** (todos los
  párrafos con ese estilo). Los de carácter se crean, aplican y actualizan igual desde el texto. Los estilos viajan en el `.quati` y en las plantillas.

## Tablas

Doble clic en una celda: escribe su texto (**¶** es un salto de línea; el texto se ajusta solo al ancho y **la fila crece** con él). En *Formato*: **unir celdas** (fila, columna, filas y columnas),
**separar celdas** y **fondo y borde de una celda**. Si la tabla es más alta que su cuadro, la barra de estado y la comprobación previa lo avisan.

## Páginas maestras

Una **maestra** es una página de fondo con lo que se repite: cabecera, pie, marco, color. *Página > Editar la página maestra* la abre (el panel muestra
las maestras); pon un cuadro de texto, escribe y usa *Insertar > Número de página* para el **número automático**. *Volver a las páginas* regresa. En la
página, el inspector tiene la lista **Maestra** para aplicar una (o ninguna) a cada página.

## Formas, iconos e imágenes prediseñadas

El menú **Insertar** trae tres entradas que abren el selector de la **galería común** de SaguiOS (D538), la misma de Arara: **Formas...** (flujo, UML, BPMN, red, planos,
eléctrico, organigrama y mapas mentales), **Iconos...** (Tabler, Lucide y Material Symbols) e **Imágenes prediseñadas...** (ilustraciones libres de Openclipart, CC0). El selector
tiene un **buscador** (nombre, categoría y palabras clave, en español o inglés), la lista de bibliotecas y una rejilla de miniaturas con rueda y barra; **doble clic**, **Intro** o *Insertar* lo
colocan en el centro de la página y **Esc** cancela. Es un cuadro más: se mueve, se gira, se agrupa, cambia de tamaño y de color (relleno y línea en el inspector).

Son **vectoriales**: en el PDF (también el de imprenta) salen como trazados con sus curvas, sin ninguna imagen, así que no pierden nitidez a ningún tamaño. En pantalla y en el PNG se dibujan a 200 ppp.
En el `.quati` el cuadro es `"tipo": "galeria"` con su `"galeria": "tabler:home"` (biblioteca y elemento). Si la galería (`/apps/galeria`) no está, sale un cuadro tachado.

## Plantillas

*Archivo > Nuevo desde una plantilla* trae **folleto**, **tríptico**, **cartel**, **tarjeta de visita**, **tarjetas (10 por hoja)**, **boletín**
(con maestra y texto enlazado por tres páginas), **diploma**, **calendario** y **etiquetas (24 por hoja)**. Todas son documentos normales: cambia
los textos, las fuentes y los colores. Hay ejemplos en `/ejemplos/quati/`.

## Exportar a PDF

- **Archivo > Exportar a PDF** crea un PDF con una página por página del documento. **Exportar a PDF para imprenta** pregunta el **sangrado** y si
  quieres **marcas de corte**: la hoja del PDF crece lo necesario y el PDF lleva `TrimBox` (el corte) y `BleedBox` (con el sangrado).
- Las **fuentes** van incrustadas (subconjunto TrueType de las fuentes de `/fontes`, `/apps/fuentes` y `/home/fuentes`); el **texto** es texto de
  verdad (se selecciona, se busca y se copia); las **imágenes JPEG** van tal cual y las demás con su resolución; las formas, líneas y el borde son
  vectores; el título y el autor van en los metadatos. Los **WordArt** van como imagen con fondo transparente.
- **Exportar la página a PNG** guarda una imagen a 150 puntos por pulgada.

## PDF para imprenta (PDF/X)

**Archivo > Exportar a PDF para imprenta...** pregunta el sangrado, las marcas de corte y el **perfil**; antes de exportar pasa el **comprobador previo (preflight)**, que también está en
**Archivo > Comprobar antes de imprimir**:

- **PDF/X-4** (el de serie): PDF 1.6 con color RGB (declarado como sRGB con su perfil incrustado) y transparencia; los JPEG siguen sin recomprimirse.
- **PDF/X-1a**: solo **CMYK** y **sin transparencia** (la imprenta más exigente). Los colores RGB y las imágenes se convierten a CMYK; **el negro puro es K 100 %**, también el del texto
  (con la casilla *Sobreimprimir el texto en negro* se sobreimprime); lo que tiene transparencia (WordArt, colores con alfa) se **aplana** en una imagen a 300 ppp.
- En los dos: **perfil de salida ICC incrustado** (`OutputIntent`), metadatos XMP, `Trapped /False`, identificador del documento, `TrimBox` y `BleedBox` y todas las fuentes incrustadas.

El perfil que lleva Quati, «Quati CMYK sencillo», lo genera el propio proyecto (papel estucado aproximado): **no es FOGRA39 ni SWOP**. Para tu imprenta, pídele su perfil y dalo en el cuadro
*Perfil ICC de salida* (o `--icc perfil.icc --condicion FOGRA39`): se incrusta tal cual. El **comprobador previo** avisa de imágenes de menos de 150 ppp, fuentes que no se pueden incrustar,
imágenes que faltan, transparencia que se aplanará, objetos fuera del sangrado o fuera de la hoja, fondos que llegan al borde sin sangrado, texto de menos de 5 pt o pequeño en cuatricromía y líneas
demasiado finas. No hay un validador libre de PDF/X: la comprobación final la hace la imprenta (Acrobat Preflight, callas...).

En PDF/X-1a **solo se aplana la zona transparente que tiene algo debajo** (una transparencia sobre papel en blanco es solo un color mezclado, en vectores). El cuadro pregunta el
**límite de tinta total** (suma de C+M+Y+K, 300 % de serie) y, con una `r`, el **negro enriquecido** (K 100 % lleva C60 M40 Y40). **Archivo > Comprobar un PDF ya escrito...** revisa el fichero
escrito (estructura, `xref`, longitudes de los flujos, fuentes, perfil y, en PDF/X, ni RGB ni transparencia); también se hace al terminar una exportación para imprenta.

## Combinar correspondencia

Escribe campos con **dobles llaves** en cualquier texto, tabla o WordArt: `{{nombre}}`, `{{correo}}`. *Archivo > Combinar correspondencia...* pide los
datos: un **CSV** (coma, punto y coma o tabulador, con comillas, en UTF-8 o Latin-1; la primera fila trae los nombres de los campos) o un **libro de
Macaco** (`.mxs`: se calculan las fórmulas). Dos modos:

- **Una copia por registro**: el documento entero se repite con cada fila (diplomas, cartas).
- **Varios por hoja**: la hoja lleva varios huecos con el mismo campo (tarjetas, etiquetas) y se rellenan por orden con filas seguidas; la última hoja
  deja en blanco los huecos que sobran.

El resultado es **un solo PDF**. Hay un `contactos.csv` de ejemplo en `/ejemplos/quati/`.

## Imprimir

*Archivo > Imprimir...* todavía no tiene impresoras: ofrece exportar a PDF para imprimir desde otro equipo. La impresión por red llegará más adelante y
usará el PDF de Quati.

## Límites

Hasta 64 páginas, 120 cuadros por página y 96 textos; el texto es Latin-1
(los caracteres de otros alfabetos no se pueden escribir). Las imágenes PNG con transparencia se mezclan con blanco.

## Versión portable

Quati compila para Linux con SDL 2 (`make -f userland/portable/Makefile APPS=quati`, ver `docs/apps-portables.md`).
