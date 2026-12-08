# Cube en SaguiOS (D543)

**Cube** (Inicio > Juegos > Cube) es el motor y juego de disparos en primera persona de Wouter van Oortmerssen
(Aardappel), en su versión final de agosto de 2005 (https://cubeengine.com/, SourceForge, proyecto «cube»). Va en
`/apps/bin/cube`; el código está en `userland/terceros/cube/` (`cube.mk`, `jogo/src`, `jogo/enet`, `plataforma/`).

## Licencias: qué va a git y a las imágenes públicas, y qué no

Se leyó el readme y los textos de cada paquete del archivo de 2005 (`cube_2005_08_29_unix.tar.gz`, SHA-256
`f531fdeaa30e5af430b1c9c8eaeb44c92e349490d6235261368049e3915720c4`, y `cube_2005_08_29_src_zlib.zip`).

| Parte | Licencia | Dónde va |
| --- | --- | --- |
| Código del motor (`src/`) | **zlib** (readme de las fuentes) | git y públicas. Marcado donde se cambió (`SAGUI`), como exige la cláusula 2 |
| ENet (red por UDP, Lee Salzman) | MIT | git y públicas (`jogo/enet/LICENSE`) |
| Textos de la web de Cube («Cube is freeware...») | solo dice que el archivo se puede distribuir **sin modificar** | los datos del juego no se pueden separar ni redistribuir por piezas |
| Texturas de Aardappel (`packages/aard`) | «completely free to use in any way you like» | **git y públicas**, en el paquete libre |
| Sonidos de Aardappel (`packages/sounds/aard`) | «placed in the public domain» | **git y públicas**, en el paquete libre |
| Modelos GPL (`gibc`, `gibh`, `quad`, `g_armour`, `y_armour`) | GPL-2.0 **solo** (Galbraith) | **fuera** (choca con la GPL v3, D259) |
| Mapas de terceros (`packages/base`, `fanatic`, `spen`, `mitaman`, `pigcam`...) | casi todos «gratis, sin lucro, con los ficheros intactos», «pida permiso» o «no modificar» | **fuera** (input_share o imágenes privadas) |
| Texturas de terceros (`ik2k`, `ikbase`, `tech1soc`, `egyptsoc`, `than_ind`, `jf1`...) | no comercial, o «cualquier otro uso o redistribución requiere mi permiso» | **fuera** |
| Modelos de monstruos (`models/monster/*`) | de Quake 2 y comunidad: «no comercial», marcas de id | **fuera** |
| Música (`fanatic`, `songs`, `drian`...) y sonidos `awesund`, `free`, `ppm` | no comercial / de packs de Sin / de procedencia dudosa | **fuera** |
| `data/` del juego (fuente, interfaz, `*.cfg`) | sin licencia propia: solo vale dentro del archivo sin modificar | **fuera**; el paquete libre trae los suyos propios |

Todo lo «fuera» se carga igual que los WAD de DOOM (D383): `tools/cube_datos.sh` baja el archivo oficial (con su suma SHA-256)
y deja la carpeta en `input_share/games/Cube`, que el `make` copia a `/jogos/Cube` (solo imágenes **privadas**: las entregas se
compilan sin `input_share`). El lanzador usa esa carpeta si la encuentra (la que trae `packages/base/metl3.cgz`).

### El paquete libre (`rootfs/jogos/CubeLibre`, en las imágenes públicas)

Lo que sí es libre, más lo hecho para SaguiOS, generado por `tools/cube_libre.py` (determinista): las texturas y sonidos de
Aardappel, la fuente de texto (la propia del sistema), la mira, los iconos, las partículas, los guiones (`keymap`, `menus`,
`defaults`, `sounds`, `default_map_settings`) y un mapa de prueba, **libre1** (sala con pilares, tarima con escalera,
pasillo bajo y sala del fondo, con luces, puntos de salida y objetos). Es jugable pero pobre: **no hay modelos** (ni armas en la
mano, ni monstruos: el motor los salta, parche `SAGUI` en `rendermd2.cpp`), ni música. Para el juego de verdad hacen falta
los datos de 2005. Alternativa libre a explorar: paquetes de datos CC0/CC-BY para Cube/Sauerbraten (los de Sauerbraten son
CC-BY-SA con partes sin licencia clara y otro motor: no se han tocado); lo razonable es ir sumando modelos y mapas propios al
paquete libre.

## Descargar los datos originales desde el propio sistema (ampliación de D543)

El lanzador tiene el botón **«Descargar los datos originales del juego»** (en la ventana «faltan los datos»; en la de oferta, que sale **solo la primera vez** que se abre Cube con únicamente el paquete libre
-se anota con el archivo `.oferta_vista` en esa carpeta, o en `/tmp` si no se puede escribir-; y siempre a mano en Inicio > Juegos > «Cube: descargar los datos
originales», o con `cube --descargar`). Abre una ventana que explica que esos datos son de sus autores, con condiciones propias (muchos
solo uso no comercial), que no se distribuyen con SaguiOS y que se bajan para uso propio, y que muestra:

- el origen exacto: `https://sourceforge.net/projects/cube/files/cube/2005_08_29/cube_2005_08_29_unix.tar.gz/download` (paquete de agosto de 2005
  del proyecto «cube» de SourceForge) y la web del juego, https://cubeengine.com/;
- el tamaño (30 412 318 bytes, unos 29 MB) y la suma SHA-256 que se exige antes de instalar
  (`f531fdeaa30e5af430b1c9c8eaeb44c92e349490d6235261368049e3915720c4`, la de `tools/cube_datos.sh`);
- una barra de progreso, el botón Cancelar y el resultado (Jugar / Reintentar / Cerrar).

Se baja con `wget` del sistema (HTTPS, con las redirecciones de SourceForge) a un temporal de la partición de juegos, se comprueba la suma, se
descomprime en una carpeta oculta (solo `data`, `packages`, `docs`, `demos`, `readme.html` y `autoexec.cfg`, con las rutas confinadas) y se renombra
a `/jogos/Cube`. Si no hay red, el certificado no vale, la suma no cuadra, se llena el disco o se cancela, se borra todo lo temporal y se avisa: no
queda nada a medias. Si `/jogos/Cube` ya existe no se pisa. El paquete libre no cambia. Detalles en la decisión D543 (ampliación) y la prueba
`tests/h543b_cube_descarga.py` (con un paquete sintético y un servidor HTTPS local; nunca con los datos reales).

## Cómo se porta

- **OpenGL**: Cube usa OpenGL 1.x (modo inmediato, listas, `double`, GLU). SaguiGL es OpenGL ES 1.1 completo. La capa
  `userland/libglcompat` (`GL/gl.h`, `GL/glu.h`, `GL/glext.h`, `glcompat.c`) los pone encima de ES 1.1 y sirve a otros ports:
  `glBegin/glEnd` (QUADS, POLYGON y QUAD_STRIP a triángulos; `glPolygonMode(GL_LINE)` a contornos), listas de visualización
  (guardan la geometría), `glOrtho`, `glRotated`, `glLoadMatrixd`, `glGetDoublev`, `gluPerspective`, `gluUnProject`, `gluSphere`,
  `gluBuild2DMipmaps`, `gluScaleImage`, el nombre `GL_EXT_texture_env_combine` y `glReadPixels(GL_RGB)`. Límite:
  `glReadPixels(GL_DEPTH_COMPONENT)` devuelve 1.0 (ES 1.1 no lo tiene; solo afecta al cursor del modo de edición).
- **SDL 1.2**: `userland/libsdl12sobre2` traduce SDL 1.2 a la SDL 2 del sistema (ventana con contexto GL, eventos con los códigos de
  tecla de 1.2, `unicode`, rueda como botones 4 y 5, hilos, `IMG_Load` a 24 bits). Para el ratón se añadió a la SDL 2
  `SDL_SetRelativeMouseMode` (la captura del kernel de D242, deltas crudos).
- **Red**: ENet sobre UDP con la pila del sistema. `sendmsg/recvmsg` no existen en la libc: `unix.c` usa `sendto/recvfrom` (marcado).
  El servidor va integrado (partida local y `-d` para dedicado); puerto fijo 28765. Ver el estado de la prueba en LAN en las notas
  de la decisión.
- Se compila con la x87 y la libc/libcxx del sistema; la zlib es la real (`userland/terceros/zlib`).
- Cambios en las fuentes de Cube (todos marcados `SAGUI`): `console.cpp` (sin X11), `main.cpp` (`-L` mapa de arranque, tamaño
  real de dibujo, `explosion.png`, y las marcas `CUBE_FPS`, `CUBE_POS` para las pruebas), `weapon.cpp` (marca `CUBE_DISPARO`),
  `rendermd2.cpp` (modelo ausente = no se dibuja), `enet/unix.c` (sin `sendmsg`).

## Uso

`cube` (ventana de 640x480), `cube --pantalla-completa`, `cube --datos CARPETA`; el resto son las opciones del motor (`-w`, `-h`,
`-d` servidor dedicado, `-n` nombre...). Esc abre el menú; la tecla de la izquierda del 1 abre la consola; clic izquierdo
dispara y derecho salta; la rueda cambia de arma. La configuración y las partidas van a la carpeta de datos (la partición de
juegos es de lectura y escritura).

## Prueba

`tests/h543b_cube_descarga.py` cubre el botón de descarga (capturas `H543-5` a `H543-11`).
`tests/h543_cube.py` (`unidad`, `fuentes`, `saguios`, `gpu`): la capa GL sobre un ES de mentira en el PC, las licencias y el
árbol, y en QEMU el arranque con el paquete libre, el movimiento, el disparo, las capturas y la salida limpia, por software y por
la GPU simulada. Las capturas (`docs/capturas/H543-*`) son siempre del paquete libre.
