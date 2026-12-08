<!-- categoria: Juegos y aplicaciones; orden: 30; titulo: Arara -->
# Arara: diagramas

**Arara** (`/apps/bin/arara`, en **Inicio > Accesorios**) hace diagramas al estilo de Microsoft Visio, pero sencillos: diagramas de
flujo, redes, organigramas y esquemas con figuras que se unen con conectores. Sus archivos son `.arara` (un JSON de texto legible);
puedes exportar el diagrama a **PNG**, **SVG** y **PDF**.

    arara                       abre un diagrama vacío
    arara /ejemplos/arara/flujo.arara
    arara --abrir f.arara --png f.png --svg f.svg --pdf f.pdf     convierte sin abrir la ventana

## La pantalla

- **Izquierda, la paleta**: cuatro paletas que se eligen en la lista de arriba. *Básicas* (rectángulo, rectángulo redondeado, elipse,
  rombo, triángulo y texto), *Diagrama de flujo* (inicio o fin, proceso, decisión, entrada o salida, documento y base de datos), *Red*
  (PC, servidor, router, nube e impresora) y *Organigrama* (caja de persona).
- **Centro, el lienzo**, con las pestañas de las **páginas** encima y la rejilla de fondo.
- **Derecha, el inspector**: las propiedades de lo que está elegido (texto, posición, tamaño, relleno, línea y grosor; en los
  conectores, el tipo y las flechas). Sin nada elegido muestra las de la página.
- **Abajo, la barra de estado**: zoom, página, cuántas cosas hay elegidas y una pista.

## Dibujar

1. **Arrastra una figura** desde la paleta hasta el lienzo, o haz clic en ella y luego en el lugar donde la quieras. Con el
   ajuste a la rejilla activado cae alineada.
2. **Doble clic** en una figura para escribir dentro de ella. *Intro* hace un salto de línea; *Esc* o un clic fuera terminan.
3. Elige la herramienta **Recto** o **Ángulo** y arrastra de una figura a otra: el conector se pega al punto de conexión más
   cercano (arriba, derecha, abajo o izquierda). Con esas herramientas se ven los puntos de conexión. *Esc* vuelve al puntero.
   **Cuando mueves una figura, sus conectores la siguen.** El menú *Conector* decide las flechas de los conectores nuevos.

## Elegir y editar

| Acción | Cómo |
| --- | --- |
| Elegir una figura o un conector | clic; **Mayús**+clic añade o quita |
| Elegir varias | arrastra un rectángulo en el vacío, o **Ctrl+A** |
| Mover | arrastra (con ajuste a la rejilla) o usa las flechas del teclado |
| Cambiar el tamaño | arrastra las asas del recuadro de la selección |
| Color de relleno y de línea, grosor | en el inspector (el selector de color tiene transparencia) |
| Borrar | **Supr** (los conectores de una figura borrada quedan sueltos donde estaban) |
| Copiar, cortar, pegar, duplicar | **Ctrl+C**, **Ctrl+X**, **Ctrl+V**, **Ctrl+D** |
| Deshacer y rehacer | **Ctrl+Z**, **Ctrl+Y** (hasta 60 pasos) |

El menú **Organizar** trae **al frente** y **atrás**, **alinear** (izquierda, centro, derecha, arriba, medio, abajo) y **distribuir**
en horizontal o en vertical (tres figuras o más).

## La galería de formas e iconos

Tras las cuatro paletas clásicas, el selector de bibliotecas trae la **galería** (D538): *Formas básicas*, *Flujo ampliado*, *UML*, *BPMN*, *Red e
infraestructura*, *Planos de planta*, *Eléctrico y electrónico*, *Organigrama ampliado* y *Mapas mentales* (formas propias de SaguiOS) y, si están
instalados, los iconos *Tabler*, *Lucide* y *Material Symbols* y las *Ilustraciones* de Openclipart. La última entrada, *Buscar en todas las galerías*, busca en
todas a la vez.

- El **buscador** de la paleta filtra por nombre, categoría y palabras clave, en español o en inglés y sin distinguir mayúsculas ni acentos (`casa`, `resistor`, `flecha derecha`).
- La **rueda** del ratón desplaza la rejilla de miniaturas; debajo se lee el nombre del elemento y su biblioteca.
- **Haz clic** en una miniatura y otro clic en el lienzo la coloca; o **arrástrala** hasta donde la quieras.
- Una forma de la galería se comporta como las demás: texto dentro (doble clic), conectores pegados a sus cuatro puntos de conexión, relleno, línea, grosor y tamaño
  en el inspector, copiar, pegar, alinear y deshacer. Los iconos y las ilustraciones se estiran a cualquier tamaño sin perder nitidez, porque son vectoriales.
- *Exportar a SVG* deja cada elemento como un grupo con su identificador y trazados de curvas (vectorial); PNG y PDF como siempre.
- En el `.arara` una forma de la galería se guarda como `"tipo": "gal"` con su `"galeria": "flujo:decision"` (biblioteca y elemento) y su posición y tamaño.
  La galería vive en `/apps/galeria`; si falta, el elemento sale como un cuadro tachado y el resto del diagrama se abre igual.

## Conectores inteligentes

El conector **En ángulo recto** busca solo un camino con pocas esquinas que **esquiva las figuras** (nunca pasa por encima de una ni va pegado a su borde) y se recalcula cuando
mueves una figura. Donde un conector horizontal cruza otro vertical, **salta** con un pequeño arco. Un conector puede llevar una **etiqueta** (inspector, *Etiqueta*, o *Conector > Etiqueta
del conector*) que se coloca sobre la línea y la sigue; *Posición de la etiqueta* la desplaza a lo largo del recorrido.

## Organización automática y guías

Con figuras elegidas (o con todas, si no hay ninguna), el menú **Organizar** las reparte según sus conectores: **árbol** de arriba abajo o de izquierda a derecha (cada figura cuelga de la que le llega
por un conector y los padres quedan centrados sobre sus hijos), **flujo** por capas, de arriba abajo o de izquierda a derecha (aguanta ciclos) y **círculo**. Lo bloqueado y lo oculto no se mueve, y *Deshacer* lo devuelve todo.
Al **arrastrar** figuras aparecen las **guías inteligentes** (líneas magenta): se alinean con los bordes y los centros de las demás y se igualan las separaciones. *Organizar > Guías inteligentes al mover* las activa o las apaga.

## Capas, grupos y bloqueo

- El menú **Capas** crea capas (hasta 8), las renombra, las borra, cambia su orden y manda la selección a la capa activa; lo nuevo va a la capa activa. En el inspector de la página, cada capa tiene su estado:
  *Visible*, *Oculta* o *Bloqueada*. Lo que está en una capa oculta no se ve, ni se exporta ni se elige.
- **Ctrl+G** agrupa las figuras elegidas (elegir una figura del grupo elige todo el grupo); *Desagrupar* los deshace. En el inspector, un grupo tiene **nombre, marco, relleno y línea** propios (cambiar el relleno o la línea
  recolorea sus figuras).
- **Ctrl+L** bloquea las figuras elegidas: no se eligen ni se mueven (*Capas > Desbloquear todo* las libera). Una capa *Bloqueada* hace lo mismo con todo lo suyo.

## Plantillas y temas

El menú **Plantillas** rellena una página nueva con un diagrama de ejemplo para cambiar: *Diagrama de flujo*, *Organigrama*, *Red de oficina*, *Plano de oficina* (en dos capas), *Mapa mental*, *Cronograma* y *Gantt sencillo*
(una fila por tarea con su barra según las fechas; *Gantt a partir de una lista* pide las tareas como `nombre;AAAA-MM-DD;AAAA-MM-DD` separadas por `|`).
El menú **Tema** recolorea todo el diagrama de una vez: *Clásico*, *Océano*, *Bosque*, *Atardecer*, *Monocromo*, *Oscuro* y *Color del sistema* (sale del color de acento). *Deshacer* devuelve los colores.

## Zoom, rejilla y páginas

- La **rueda** del ratón acerca y aleja alrededor del puntero; para desplazar, arrastra con el botón central o con la barra espaciadora.
  *Ver > Ajustar a la ventana* encuadra todo el diagrama.
- *Rejilla* muestra u oculta la cuadrícula y *Ajuste* hace que lo que muevas salte a ella.
- Un diagrama tiene hasta **8 páginas**: la pestaña **+** crea una, la **x** de la pestaña la elimina y se pueden ordenar arrastrándolas.
  *Página > Cambiar el nombre* o el inspector la renombran.

## Exportar

*Archivo > Exportar a PNG* guarda la página actual como imagen (a doble resolución si no es enorme), *Exportar a SVG* como dibujo
vectorial y *Exportar a PDF* todas las páginas, una por hoja A4 apaisada.

- **PDF en hojas** (*Archivo > Exportar a PDF en hojas A4, A3 o Carta*): un diagrama grande se reparte en varias hojas a escala real, con **marcas de corte** en las esquinas, **solape** de 10 mm con las vecinas (con una línea donde empieza)
  y el rótulo *Hoja fila,columna* con las hojas que se unen a cada lado.
- **draw.io**: *Archivo > Importar de draw.io* abre un `.drawio` (sin comprimir o comprimido: figuras, texto, colores, conectores con sus puntos y etiquetas, capas y páginas; lo que no tiene equivalente sale como un
  rectángulo amarillo con un aviso) y *Exportar a draw.io* lo guarda (también comprimido). Arara y diagrams.net se pasan los diagramas sin perder nada. *Importar de Visio (.vsdx)* abre un `.vsdx` sencillo (formas básicas, texto y conectores).
  También `arara --abrir f.drawio`. Las órdenes del modo sin ventana: `--drawio f`, `--drawio-z f`, `--mosaico f.pdf --hoja a4|a3|carta` y `--cmd "orden"`.

## El formato `.arara`

JSON con una lista de páginas; cada una trae sus `figuras` (`tipo`, `x`, `y`, `l`, `a`, `relleno`, `linea`, `grosor`, `texto`) y sus
`conectores` (las figuras que unen y el punto de cada una, 0 arriba, 1 derecha, 2 abajo y 3 izquierda). Los colores son `#RRGGBB`
o `#AARRGGBB`. Se puede leer y editar a mano. Ejemplos en `/ejemplos/arara/`: `flujo.arara`, `red.arara` y `organigrama.arara`.

Cuando el diagrama usa capas, grupos, figuras bloqueadas o conectores con etiqueta o puntos, el archivo se guarda con `"arara": 2` (añade `capas`, `grupos` y, en cada figura o conector, `capa`, `grupo`, `bloqueada`, `etiqueta`, `etq_des` y `puntos`); si no,
sigue siendo el formato 1 de siempre, y Arara lee los dos.
