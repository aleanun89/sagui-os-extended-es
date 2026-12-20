<!-- categoria: Juegos y aplicaciones; orden: 28; titulo: OpenRCT2 -->
# OpenRCT2

**OpenRCT2** (`/apps/bin/openrct2`) es la reimplementación libre del motor de *RollerCoaster Tycoon 2*: construyes
un parque de atracciones con montañas rusas, tiendas y caminos, y lo gestionas para que los visitantes estén
contentos y el parque dé dinero. Es la versión 0.5.8 de OpenRCT2 (GPL v3), recortada para SaguiOS: sin juego en red,
sin *plugins* y con el dibujo por software.

## Lo que hace falta

OpenRCT2 trae su propio motor, sus textos (en español) y sus datos libres (objetos, música y sonidos), pero **los
gráficos de las atracciones y los escenarios son los del juego original**, que es comercial y no viene con el sistema.
Hay que tener *RollerCoaster Tycoon 2* (o la *Triple Thrill Pack*) y copiar su instalación a **`/jogos/RCT2`**, con las
carpetas `Data`, `ObjData`, `Scenarios` y `Tracks`. 

Sin esos datos, OpenRCT2 avisa con un cuadro de mensaje de que faltan y de dónde ponerlos, y se cierra.

## Cómo se arranca

- Desde la terminal: `openrct2` abre la pantalla del título (con el parque de la secuencia de presentación y el menú
  para empezar un escenario). `openrct2 "/jogos/RCT2/Scenarios/Africa - Oasis.SC6"` empieza directamente ese escenario
  (las comillas, porque el nombre lleva espacios); también abre partidas guardadas (`.park`, `.SV6`).
- Va en una ventana, como los demás programas de SaguiOS.

## Controles

- Ratón: casi todo. Arrastrar con el botón derecho mueve la vista; las lupas de la barra de arriba (o la rueda) acercan
  y alejan. El juego tiene además una opción para mover la vista al llevar el ratón a un borde de la ventana.
- Flechas: mover la vista.
- `Retroceso`: cierra la ventana de arriba. `Mayús+Retroceso`: cierra todas las ventanas flotantes.
  `Esc`: cancela el modo de construcción.
- Los atajos se miran y se cambian en la ventana **Atajos de teclado** del juego.

## Pantalla: escala y pantalla completa

OpenRCT2 dibuja con la CPU, así que en un equipo antiguo o con una pantalla grande lo que más pesa es cuántos píxeles pinta. La
**escala** hace que pinte menos: con escala 2 el juego dibuja a la mitad de resolución en cada lado (un cuarto de píxeles) y
el sistema lo amplía al presentar, píxel a píxel, sin suavizar (los sprites del juego siguen nítidos, solo más grandes; también
la interfaz).

- **Por defecto** la elige el propio juego la primera vez que arranca (mientras `config.ini` no tenga `window_scale`): un banco de
  pruebas de unos 20 ms mide la CPU y, con el tamaño de la pantalla, escoge la menor escala (1, 1,5, 2 o 3) con la que repintar
  toda la pantalla cabe en 25 ms. Un PC actual se queda en 1; un Core 2 con 2 GB, en 1,5 o 2. Se lee en la serie
  (`[OPENRCT2] escala por defecto ...`).
- **Cambiarla en el juego:** Opciones > Pantalla > Escala (flechas, de 0,25 en 0,25; de 100 % a 400 %), o los atajos de
  escala, o la consola (`set window_scale 2`). Se aplica al momento y se guarda en `config.ini` (`window_scale`).
- **Pantalla completa y ventana sin bordes:** Opciones > Pantalla > Pantalla completa. Con la escala puesta, a pantalla completa
  el juego pinta la pantalla entera entre la escala (1360x768 con escala 2: 680x384).
- Con escala 2 o 3 cada píxel del juego son 2x2 o 3x3 píxeles exactos (la ruta rápida de la SDL del sistema); las escalas
  intermedias (1,25, 1,5...) se estiran a la ventana por el vecino más próximo, así que algún píxel sale más ancho que otro.
- `SAGUI_ORCT_ESCALA=motor openrct2` aplica la escala por el camino de antes (el juego amplía por su cuenta; algo más lento);
  `SAGUI_ORCT_VELOCIDAD=<Mpx/s>` finge otra CPU para ver qué escala elegiría. Solo para medir.

## Límites en SaguiOS

- Un solo hilo de dibujo (SaguiOS todavía no tiene almacenamiento local de hilos, TLS): en máquinas lentas, menos
  fotogramas que en Linux. En QEMU sin aceleración va lento.
- Sin juego en red, sin *plugins* de JavaScript y sin letras TrueType (los textos se dibujan con las letras del juego).
- Las lenguas instaladas son el español y el inglés; el juego empieza en español y en euros.
- El sonido sale por la SDL del sistema (aún sin probar en máquinas reales).
- No hay ventanas para elegir ficheros del sistema (en Linux usa zenity o kdialog): se usan las del propio juego.
- Los escenarios de nombre largo (hasta 72 caracteres en el juego) cargan desde que SaguiOS admite nombres de archivo
  de hasta 127 caracteres. Antes, diez descripciones de escenarios no cargaban.

## Licencias

OpenRCT2 es GPL-3.0-or-later (lleva zstd, BSD-3-Clause, y nlohmann/json, MIT); sus objetos y secuencias del título son CC-BY-4.0, los sonidos libres MIT y CC-BY-4.0,
y la música libre CC-BY-SA-4.0 (créditos en `/apps/openrct2/doc/`). Los datos de *RollerCoaster Tycoon 2* son de sus
autores y no se distribuyen con SaguiOS.
