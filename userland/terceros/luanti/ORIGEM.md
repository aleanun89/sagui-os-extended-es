# Luanti en SaguiOS (D675): de dónde sale y qué se cambia

**Prueba de viabilidad**, apagada de serie (`LUANTI=0`) y sin fusionar en `main`. Nada de terceros va en git.

| Pieza | Versión | Licencia |
|---|---|---|
| Luanti (motor, `builtin/`, sombreadores) | 5.18.1 | LGPL-2.1-or-later |
| IrrlichtMt (`irr/`, dentro de Luanti) | la de 5.18.1 | zlib (licencia de Irrlicht) |
| Lua 5.1.5, bitop, lstrpack (`lib/`) | las de 5.18.1 | MIT |
| jsoncpp, tiniergltf (`lib/`) | las de 5.18.1 | MIT |
| mini-gmp (`lib/gmp`) | la de 5.18.1 | LGPL-3.0-or-later o GPL-2.0-or-later |
| FreeType | 2.13.3 | FTL (o GPL-2.0), se usa como FTL |
| zstd | 1.5.7 | BSD-3-Clause |
| Letras Arimo y Cousine / Droid Sans Fallback | las de 5.18.1 | OFL 1.1 / Apache-2.0 |
| Texturas del motor y de `games/devtest` | las de 5.18.1 | CC BY-SA 3.0 y 4.0, CC BY 4.0, CC0, Apache-2.0 (por fichero en LICENSE.txt) |

De SaguiOS: SDL 2, SaguiGL, libstdc++ (D671), SQLite, zlib de upstream, stb_image y stb_vorbis (el sonido).

**Quitado por la licencia:** `lib/sha256` es de la OpenSSL antigua, cuya licencia pide una mención publicitaria incompatible con
la GPL de SaguiOS en un mismo ejecutable. En su lugar, `sagui/inc/my_sha256.h` sobre el SHA-256 propio (`kernel/lib/sha256.c`).

Fuera del árbol: android, fastlane, po (traducciones), util, catch2, pruebas y banco de pruebas. Sin compilar: cURL (lista de
servidores, ContentDB), gettext, libzip, OpenGL antiguo y los cargadores de libpng y libjpeg.

**Sonido (fase 2):** OpenAL y vorbisfile no se traen: `sagui/openal_sagui.cpp` es un OpenAL 1.1 mínimo propio (búferes,
fuentes con cola, bucle, volumen, tono, atenuación inversa con tope y panorama estéreo; mezcla en la llamada de vuelta de la
SDL 2) y `sagui/vorbisfile_sagui.cpp`, la parte de vorbisfile que usa Luanti sobre stb_vorbis. Sus cabeceras
(`sagui/inc/AL/`, `sagui/inc/vorbis/`) solo declaran la API con los valores de la especificación.

`parches/0001-saguios.patch`, por temas:

- sin TLS: los `thread_local` son `HiloLocal` (`sagui/hilo_local.h`), un objeto por hilo según su pila; el enlace falla si queda
  alguno;
- sin `wchar_t` en la libstdc++: `gettext.h`, `translation.cpp` y `string.cpp` sin flujos anchos (`sagui/anchos.h`);
- OpenGL ES 2.0 de verdad: `glDrawRangeElements`, `glDrawBuffers` y `glGetUniformBlockIndex` no existen ahí y el controlador de
  IrrlichtMt los llama sin mirar (fallo de upstream que otros sistemas tapan porque su driver ES 2 también trae ES 3);
- plataforma: rutas, nombre y prioridad de hilos, `open_uri` (avisa y no hace nada), zip (avisa y falla) y SDL 2 recortada;
- medidas: una línea «MEDIDA» cada 5 s en el registro del sistema (`sagui/lancador.cpp`).
- caché de medios (fase 2, VoxeLibre): con el servidor en el mismo proceso no se copian los medios del juego a
  `~/.cache/minetest/media` (unos 100 MB en la RAM del sistema en vivo): se apunta de dónde leerlos (`client/filecache.cpp`).

**VoxeLibre (fase 2, decisión del mantenedor del 2026-12-20).** El juego de serie en las imágenes privadas. No va en git:
`tools/voxelibre_fuentes.sh` baja la 0.92.4 de ContentDB (SHA-256 fijo), quita herramientas y documentación de programadores
y acorta carpetas para las rutas de 113 bytes del instalador (modpacks a dos letras; dos mods con `name =` en su `mod.conf`).
Licencias revisadas mod a mod: `docs/terceros.md`.
