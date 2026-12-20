<!-- categoria: Juegos y aplicaciones; orden: 29; titulo: Luanti -->
# Luanti

**Luanti** (antes Minetest; Inicio > Juegos > Acción y aventura > Luanti) es un motor libre de juegos de bloques: un mundo
hecho de cubos que se pueden quitar y poner, con un juego dentro que decide las reglas. Es la versión 5.18.1 (LGPL 2.1), con los textos en el idioma del sistema (español o portugués; inglés si no),
con el dibujo de OpenGL ES 2.0 de SaguiGL (por la GPU si el equipo la tiene, si no por la CPU).

Por ahora solo viene en las imágenes de desarrollo, con dos juegos: **VoxeLibre** (el de serie; supervivencia y construcción,
libre: código GPL 3, texturas y música Creative Commons) y **Development Test** (`devtest`), el de pruebas del propio Luanti.
VoxeLibre pide más: con 512 MB de RAM o sin GPU va justo (ver «Rendimiento»).

## Empezar

1. En el menú principal, pestaña **Empezar juego**, pulsa **Nuevo**, escribe un nombre para el mundo y pulsa **Crear**.
2. Elige el mundo y pulsa **Jugar juego**. La primera vez tarda unos segundos en generar el terreno.
3. Al salir (Esc > Salir al menú, o cerrar la ventana) el mundo se guarda en `/root/.minetest/worlds/`.

## Controles

W, A, S, D: andar. Ratón: mirar (al entrar en el mundo el ratón queda capturado; Ctrl+Alt lo suelta). Espacio: saltar.
Mayúsculas: agacharse. Clic izquierdo: romper un bloque. Clic derecho: poner el bloque que llevas. Rueda o 1 a 8:
elegir objeto. I: inventario. T: chat. F12: captura (en `/root/.minetest/screenshots/`). Esc: menú.

## Rendimiento

Sin GPU, el dibujo va por la CPU y es lento: por eso el mundo se dibuja a media resolución (la interfaz, entera) y con
la distancia de visión corta. Si el equipo tiene una GPU con aceleración en SaguiOS, en `/root/.minetest/minetest.conf`
se puede poner `undersampling = 1` (resolución entera) y subir `viewing_range`.

Para medirlo y mandar los resultados: `sh /apps/luanti/medir.sh` en el Terminal (las instrucciones están al principio del
guion; el resultado queda en `/root/luanti-medidas.txt`).

## Jugar en red

Luanti trae su servidor: `luanti --server --gameid mineclone2 --world /root/.minetest/worlds/servidor --port 30000` lo
abre en la red local, y los demás entran desde **Unirse al juego** con la dirección del equipo y el puerto 30000. La lista de
servidores públicos de Internet y la tienda de contenidos (ContentDB) no están en esta versión.

## Lo que falta

Sombras dinámicas (piden OpenGL ES 3) y la lista de servidores de Internet. El sonido es un OpenAL sencillo: sin eco ni efecto Doppler.
