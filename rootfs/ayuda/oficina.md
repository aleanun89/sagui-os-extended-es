<!-- categoria: Juegos y aplicaciones; orden: 57; titulo: Oficina -->
# Oficina: Pluma, Tucán, Macaco y Traductor

Cuatro programas para escribir, presentar y calcular. Están en **Inicio > Accesorios**, salvo el Traductor.

## Pluma (procesador de textos)

Un procesador con aspecto sencillo: barras de menús y herramientas, regla con márgenes y sangrías, y la hoja en vista de
página sobre fondo gris.

- Formatos: **RTF** (se lee y se guarda; sirve para intercambiar con Word y LibreOffice), texto plano y **PDF**.
- **Ctrl+N** nuevo, **Ctrl+O** abrir, **Ctrl+S** guardar, **Ctrl+P** exportar a PDF. Papel A4 o Carta en el menú.
- **Ctrl+Z** y **Ctrl+Y** deshacen y rehacen. **Ctrl+B**, **Ctrl+I** y **Ctrl+U** dan negrita, cursiva y subrayado.
- **Ctrl+Intro** inserta un salto de página. Hay también imagen y WordArt.

## Tucán (presentaciones)

Diapositivas en miniatura a la izquierda, el lienzo en el centro (16:9 o 4:3) y las notas del orador debajo.

- Arrastra las miniaturas para ordenarlas; puedes duplicar, eliminar u ocultar una diapositiva.
- Objetos: cuadros de texto con viñetas, formas, imágenes, WordArt, tablas y gráficos.
- **Presentar** a pantalla completa, con transiciones, láser y pantalla negra.
- Formatos: **.tcn** (el propio), **.pptx** (se lee y se guarda), y **PDF** y **PNG** (se exportan).

## Macaco (hoja de cálculo)

Una hoja de cálculo sencilla, con sus propios archivos `.mxs` (texto legible).

- Celdas con desplazamiento y selección por teclado y ratón. La barra de fórmulas muestra el valor de la celda activa.
- Fórmulas con `=`: `=A1+B2`, `=SUM(A1:A10)`, `=AVERAGE(...)`, `=MIN`, `=MAX`, `=COUNT`, `=IF`, `=ROUND`, `=ABS` y
  `=PRODUCT`. También puedes usar una celda de otra hoja: `=Hoja2!A1`.
- Gráficos de barras verticales, de barras horizontales y de tarta, en otra ventana y con su leyenda.
- Abrir, guardar y guardar como, con archivos `.mxs`.

## Traductor (editor de traducciones)

Para quien traduce SaguiOS o un programa. Abre archivos `.po` y `.pot`, al estilo de Poedit.

- La ventana muestra las cadenas por traducir, las dudosas y las ya traducidas.
- Desde el Terminal, `traductor --estadisticas A.po` cuenta las traducidas, las dudosas y las que faltan, y
  `traductor --validar A.po` busca problemas de formato, de atajos y de cabecera.
- `traductor --actualizar A.po A.pot` pone al día una traducción con una plantilla nueva.

## Límites

- Pluma no tiene macros.

## Otras guías

- [Visor de PDF](pdf.md)
- [Imágenes: Paint y visor](imagenes.md)
- [Accesorios](accesorios.md)
