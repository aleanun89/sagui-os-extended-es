# Origen de Micropolis (D660)

- Programa: **Micropolis**, el simulador de ciudades de Will Wright (código libre de Electronic Arts, «Open Source City»).
- Motor y cliente: el port a C puro de `MicropolisCore` con cliente C + SDL 2 que entregó el mantenedor
  (`input_share/apps/micropolis-master/micropolis-c`, importado el 2026-12-09). El motor (`fuentes/src/core`, unas
  12.000 líneas) es una traducción del C++ con paridad bit a bit (banco diferencial en `fuentes/tests`).
- Licencia: **GPL-3.0** con los términos adicionales de la sección 7: «No trademark or publicity rights are granted.
  This license does NOT give you any right, title or interest in the trademark SimCity or any other Electronic Arts
  trademark.» (`COPYING`, y el aviso de `micropolis-activity/README`). El proyecto no usa el nombre «SimCity».
- Datos (GPL-3.0, de Electronic Arts / OLPC): `datos/micropolis_tiles.png` (atlas de 1024 tiles de 16x16, de
  `laszlo/micropolis/resources/images/tiles`), `datos/escenarios/snro.*` (los ocho escenarios, de `MicropolisCore/res`),
  `datos/ciudades/*.cty` (ciudades de ejemplo, de `MicropolisCore/cities`) y `datos/sprites.png` (hoja de sprites
  montada con `tools/micropolis_sprites.py` a partir de los `obj*-*.png` de MicropolisJ, Jason Long, GPL-3.0, que a su
  vez salen del arte de EA).
- Qué se importó: `fuentes/include`, `fuentes/src/core`, `fuentes/tests`, `fuentes/tools`, `fuentes/PORTAJE.md` (las notas
  del port) y los `Makefile` del original solo de referencia. NO se importó la referencia C++ (el banco diferencial
  necesita `MicropolisCore`, que queda en `input_share`) ni los clientes Python, Java, Tcl/Tk ni los datos de sonido.
- Qué es nuestro (D660): el cliente `fuentes/src/ui` (interfaz nueva en español: barra de herramientas con iconos y costes,
  minimapa con capas, avisos, presupuesto, evaluación, guardar y cargar con los diálogos del sistema, escenarios; el mapa
  remasterizado de `arte.c`, `pintura.c` y `vista.c`: los tiles de EA escalados con xBR y con la paleta suavizada, y el
  terreno, el agua, los bosques, las carreteras, las vías y los cables dibujados por programa; iconos propios de `iconos.c`) y
  `fuentes/src/core/mp_sprite.c` (port de `sprite.cpp`: tren, helicóptero, avión, barco, monstruo, tornado y
  explosiones, y la cola de avisos). Los ganchos del motor que crean sprites no consumen aleatorios nuevos ni cambian
  el estado que mira el banco de paridad: el cliente es quien mueve los sprites, igual que en el original.
- `CellEngine` (autómata celular de calor y fuego del C++): no se porta porque la simulación del juego no lo usa; era del
  front-end de MicropolisCore.
- Mejoras de D669 (nuestras): `fuentes/src/ext/mp_ext_superficie.c` (los edificios del subsuelo en la superficie, avisos y
  consejos), `fuentes/src/ext/mp_ext_solar.c` (centrales solares; ganchos de una línea en `mp_power.c` y `mp_message.c`, que
  solo actúan con módulos) y `fuentes/src/ui/musica.c`. La música (`datos/musica/`) son seis MIDI de **dominio público** del
  Mutopia Project (Satie y Joplin); fuentes y créditos en `datos/musica/CREDITOS.txt`.
- Módulos de ampliación (D664, nuestros): `fuentes/src/ext` (motor de los módulos) y `fuentes/src/ui/modulos.c` (su dibujo).
  `datos/modulos.png` se genera con `tools/micropolis_modulos_arte.py` a partir de pixel art con licencia **CC BY 4.0**
  (https://creativecommons.org/licenses/by/4.0/):
  - `datos/arte_mantenedor/servicios_agua_transporte.png`: arte aportado por **el mantenedor de SaguiOS-Extended (aleanun89)** el 2026-12-09
    (depuradora, estación, bomba, depósito, semáforo, parada de autobús, furgoneta y el tramo de tubería del que salen las
    16 piezas). La hoja fuente se guarda en el repositorio pero no entra en la imagen.
  - `datos/arte_mantenedor/kit_carreteras_servicios.png`, del mismo autor y licencia: las carreteras de 3 y 4 carriles
    (avenida y autovía), la rotonda y los edificios de bomberos, policía y hospital, que se dibujan sobre los clásicos.
  - `datos/arte_mantenedor/atlas_urbano_moderno.png`, del mismo autor y licencia: el atlas clásico redibujado; reducido a
    `datos/micropolis_tiles_moderno.png` por `tools/micropolis_atlas_moderno.py` para `--mapa-moderno` (prototipo).
    `atlas_urbano_modular.png` (mismo autor y licencia) aún no se usa.
  - `datos/arte_mantenedor/metro_subsuelo.png`, del mismo autor y licencia: la vía del metro (recta, curva, T y cruce, de los
    que salen las 16 piezas), el andén de la estación de dos vías, la boca del metro con la «M» y el tren de tres coches.
  - El autobús: primer fotograma del autobús amarillo de «TopDown Vehicles v1.17» de **MinZiin** (@MinZiin_,
    https://minzinn.itch.io/), de openTextures.
  Todo recortado y reducido con filtro de área. Lo demás (las vías del tranvía y el tranvía) se dibuja por programa.
- Educación y aparcamientos (D674, nuestros): `fuentes/src/ext/mp_ext_educacion.c`. `datos/educacion.png` (1024x320, 64 px
  por casilla) se genera con `tools/micropolis_educacion_arte.py` a partir de dos hojas más de pixel art del mantenedor
  (**arte del mantenedor de SaguiOS-Extended (aleanun89), CC BY 4.0**, aportadas el 2026-12-13), que se guardan en el
  repositorio y no entran en la imagen:
  - `datos/arte_mantenedor/solar_hoteles_aparcamientos.png`: el hotel pequeño, el mediano y la torre (según el nivel del
    hotel), la central solar y el aparcamiento.
  - `datos/arte_mantenedor/educacion_deportes.png`: el colegio, el instituto, la universidad, la biblioteca y las pistas
    deportivas.
