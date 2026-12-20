<!-- categoria: Juegos y aplicaciones; orden: 56; titulo: Visor de PDF -->
# Visor de PDF

**Inicio > Accesorios > Visor de PDF**, o `visorpdf archivo.pdf` en el Terminal.

Muestra las páginas del PDF una debajo de otra, con desplazamiento continuo.

## La barra de herramientas

- **Abrir** un archivo, y **exportar la página** a imagen.
- **Anterior** y **siguiente** página. El texto «página N de M» te lleva a una página si haces clic.
- **Zoom -** y **zoom +**; **ajustar al ancho** o **a la página**; el porcentaje se puede escribir.
- **Girar**, **buscar** (**Ctrl+F**), el **panel lateral** (miniaturas e índice del PDF) y la **presentación**.

## Búsqueda

**Ctrl+F** resalta todas las coincidencias y salta de una a otra. No distingue mayúsculas ni acentos. El escaneo del texto
se hace por páginas en segundo plano, sin bloquear la ventana.

## Otras cosas que recuerda

- La página y el zoom de cada documento se guardan en `/home/.config/visorpdf.conf`, para volver a ellos la próxima vez.
- Si el PDF está cifrado, pide la contraseña en un cuadro propio; lo que escribes sale como asteriscos.
- Al desplazarte, las páginas ya dibujadas se guardan en una caché pequeña, así que volver atrás no las vuelve a dibujar.

## Límites

- El visor muestra los PDF; para crear o editar un documento, usa **Pluma** (exporta a PDF).

## Otras guías

- [Oficina](oficina.md)
- [Imágenes: Paint y visor](imagenes.md)
