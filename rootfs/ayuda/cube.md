# Cube

**Cube** (Inicio > Juegos > Cube) es un clásico juego de disparos en primera persona de Wouter van Oortmerssen (2005),
con un motor pequeño y partidas en red. SaguiOS lo dibuja con SaguiGL (OpenGL ES 1.1, por software o por la GPU). El
código tiene licencia zlib.

## Datos

El sistema trae un **paquete libre** (un mapa de prueba, «libre1», con texturas y sonidos de Aardappel, el autor). Para
jugar con los mapas, modelos y música del juego original hay que poner sus datos: al compilar, `tools/cube_datos.sh`
baja el paquete oficial de 2005 a `input_share/games/Cube` (uso propio, no se publica), o copia la carpeta del juego
(con `data/` y `packages/`) a `/jogos/Cube`. Esos datos son de muchos autores con licencias propias, por eso no vienen
con el sistema (`docs/cube.md`).

Si no tiene los datos del juego original, el botón **«Descargar los datos originales del juego»** (aparece la primera vez que abre Cube
con solo el paquete libre; después, a mano en Inicio > Juegos > «Cube: descargar los datos originales», o con `cube --descargar`) los baja de la web original: el paquete de agosto de 2005 de SourceForge
(`https://sourceforge.net/projects/cube/files/cube/2005_08_29/cube_2005_08_29_unix.tar.gz/download`, web del juego
https://cubeengine.com/, unos 29 MB). Esos datos son de sus autores, con condiciones propias (muchos solo uso no comercial) y no se
distribuyen con SaguiOS: se bajan para su uso propio. Se comprueba la suma SHA-256 antes de instalarlos en `/jogos/Cube`; si algo
falla, o cancela, no queda nada a medias.

## Controles

Flechas o WASD: moverse. Ratón: mirar. Clic izquierdo (o F en el paquete libre): disparar. Clic derecho o Espacio: saltar.
Rueda o 1 a 4: arma. Tab: marcador. **Esc: menú.** La tecla de la izquierda del 1 abre la consola (por ejemplo `/map metl3`).
F12: captura. E: modo de edición del mapa. Ctrl+Alt suelta el ratón.

## Desde una terminal

`cube` (ventana 640x480), `cube --pantalla-completa`, `cube --datos /jogos/Cube`, `cube -w800 -h600`, `cube -d` (servidor
dedicado: los demás se conectan por la red local desde el menú «multijugador»).
