# OpenRCT2 en el SaguiOS: de dónde sale y qué se quitó (D671)

**Qué es:** [OpenRCT2](https://github.com/OpenRCT2/OpenRCT2), la reimplementación libre del motor de
*RollerCoaster Tycoon 2*. Licencia **GPL-3.0-or-later** (`fuentes/licence.txt`), la misma que el SaguiOS.

**Versión:** **v0.5.8** (publicada el 2026-12-06; la última estable al empezar el port, comprobado el 2026-12-13).
Tarball `https://github.com/OpenRCT2/OpenRCT2/archive/refs/tags/v0.5.8.tar.gz`,
SHA-256 `5a62a2e18f04603ced27b8f12453e7af23a190f6e4a4e715042808d2eb3eafd6`.

## Cómo se obtiene

Las fuentes **no van en git** (el tarball son 122 MB; recortado, unos 90 MB, casi todo PNG de los sprites
y las tablas de dibujo de las atracciones): `tools/openrct2_fuentes.sh` lo baja, comprueba la suma, recorta
y deja el árbol en `fuentes/` (ignorada por git), y aplica `parches/*.patch` si los hay. Así se hizo también
con la libstdc++ (D671) y NetSurf. **Decisión pendiente del mantenedor:** subirlas al repositorio, como
Micropolis (D660), si se prefiere no depender de la descarga.

Con `--datos-libres` baja también los **datos libres** de OpenRCT2 a `datos-libres/` (ignorada por git), con
las versiones y sumas de `assets.json`:

| Paquete | Versión | Licencia | Qué trae |
|---|---|---|---|
| objects | 1.8.1 | CC-BY-4.0 | descripciones JSON de los objetos (usan los sprites del RCT2) y objetos propios |
| title-sequences | 0.5.6 | CC-BY-4.0 | las secuencias del título |
| OpenSoundEffects | 1.0.6 | MIT (código) y CC-BY-4.0 (sonidos) | sonidos libres que sustituyen a los del RCT2 |
| OpenMusic | 1.6.1 | CC-BY-SA-4.0 | música libre para las atracciones |

Todas permiten redistribuir con atribución; se pueden meter en las imágenes públicas.

Los **datos del juego original** (RCT2) son comerciales: `tools/openrct2_datos.sh` los saca de la ISO que
tenga el usuario a `input_share/` (privada). **Nunca** van a git ni a nada público, ni capturas hechas con ellos.

## Qué se quitó y por qué

| Quitado | Por qué |
|---|---|
| `test/` (17 MB) | pruebas de Google Test y repeticiones grabadas; el SaguiOS tiene las suyas (h671 y siguientes) |
| `docs/`, `scripts/`, `debian/`, `emscripten/` | documentación del proyecto, guiones de CI y paquetes de otras plataformas |
| `resources/mac/` (8 MB) | iconos y paquete de macOS |
| `src/openrct2-android/`, `src/openrct2-win/` | plataformas que no son la nuestra (Android es otra tarea, fase 4) |
| `distribution/android`, `windows`, `macos` | instaladores de otras plataformas |
| `src/thirdparty/quickjs-ng/` | el motor de JavaScript de los *plugins*: sin *scripting* (`ENABLE_SCRIPTING=OFF`) |
| `data/shaders/` | el dibujado por OpenGL: el port dibuja por software (`DISABLE_OPENGL`) |
| `data/language/*.txt` salvo `en-GB` y `es-ES` | el inglés británico es la base obligatoria (las demás lenguas caen a él); el español, el del sistema |
| `*.sln`, `*.proj`, `*.props`, `*.targets`, `CMakeLists_mingw.txt`, `CMakeSettings.json`, `OpenRCT2.entitlements` | proyectos de Visual Studio, MinGW y macOS |

Se **quedan** `src/openrct2` (el motor), `src/openrct2-ui` (interfaz sobre SDL2), `src/openrct2-cli` (útil para
construir `g2.dat`, `fonts.dat`, `palettes.dat` y `tracks.dat` desde `resources/`), `resources/{g2,fonts,palettes,tracks,logo}`
(son las **fuentes** de esos `.dat`: PNG y JSON, lo que pide la GPL), `data/scenario_patches`, `distribution/*.txt` y
`src/thirdparty` sin quickjs (`sfl`, `filesystem.hpp`, `linenoise.hpp`, `base64.hpp`, `picosha2.hpp`, todos MIT o BSD).
También `src/openrct2/network` y `scripting`: con `DISABLE_NETWORK` y sin *scripting* compilan vacíos, y quitarlos obliga a
tocar el motor en muchos sitios.

Se **añaden** `terceros-incluidos/nlohmann/json.hpp` y `json_fwd.hpp` (nlohmann/json 3.11.3, MIT; SHA-256
`9bea4c80...0cf103ea6` y `5cefbba7...b71137b9`, en `tools/openrct2_fuentes.sh`): OpenRCT2 la pide al sistema.

## Opciones con que se compila (como en el PC)

`DISABLE_NETWORK`, `DISABLE_HTTP`, `DISABLE_TTF` (las letras son los sprites del juego), `DISABLE_DISCORD_RPC`,
`ENABLE_SCRIPTING=OFF`, `DISABLE_OPENGL`, `DISABLE_FLAC`, `DISABLE_VORBIS`, `DISABLE_VERSION_CHECKER`, sin descargas.

## El port al SaguiOS (fase 3)

Se compila con `userland/terceros/openrct2/openrct2.mk` (incluido desde el `Makefile`; `OPENRCT2=0` lo apaga) y se
instala en `/apps/bin/openrct2`, con sus recursos en `/apps/openrct2` (partición `SAGUI-APPS`).

- **Parche** `parches/0001-saguios.patch` (lo aplica `tools/openrct2_fuentes.sh`; se rehace con `diff -ruN` contra el
  árbol recién recortado): `Version.h` conoce la plataforma «SaguiOS»; `Platform.Linux.cpp` busca los recursos en
  `/apps/openrct2` y el RCT2 en `/jogos/RCT2`, español y euros por defecto; `Platform.Posix.cpp` sin `flock` (una sola
  instancia: no hace falta el cerrojo); `Platform.Common.cpp` mira AVX2 con `cpuid` (sin `__builtin_cpu_supports`, que
  está en la libgcc); `String.cpp` y `RTL.ICU.cpp` sin ICU; `Imaging.cpp` y `Zip.cpp` sin libpng ni libzip;
  `JobPool.cpp` hace el trabajo en el acto (sin hilos de trabajo); los 22 `thread_local` pasan a `static ORCT_TLS`
  (vacío en el SaguiOS, `thread_local` en el PC); `Context.cpp` y `Diagnostic.cpp` escriben marcas y errores en el
  registro del sistema (la serie).
- **Parche** `parches/0002-escala.patch` (D682, encima del 0001; el mismo guion lo aplica): la escala de la ventana
  (`window_scale`) la aplica la SDL del sistema al presentar (`sagui_sdl2_escala_presentacion`): el motor pinta un lienzo
  menor y la SDL lo amplía. `UiContext.cpp` (aplica la escala, no se deja pisar por `InferDisplayDPI`, guarda la ventana del
  sistema y no el lienzo), `MouseInput.cpp`, `Context.cpp` y `HardwareDisplayDrawingEngine.cpp` (la escala de la geometría
  pasa a 1: `ORCT_ESCALA_GEOM`, de `sagui/escala_sdl.h`), `Platform.Common.cpp` (`GetDefaultScale` según la máquina) y, para
  medir, los tiempos por fase en el registro «estado» y `SAGUI_ORCT_REDIBUJAR` / `SAGUI_ORCT_DESPLAZAR`.
- **Lo propio** (`sagui/`, GPL-3.0-or-later): `cadenas.cpp` (UTF-8, UTF-32, cp1252 y mayúsculas latinas en lugar de ICU),
  `png.cpp` (lector y escritor de PNG sobre zlib que **conserva los índices de paleta**, como hace OpenRCT2 con libpng),
  `zip.cpp` (lectura de zip «store» y «deflate»; al escribir rehace el fichero entero sin comprimir), `registro.cpp`
  `escala.h` y `escala.cpp` (la escala por defecto según la CPU y la pantalla, D682), `escala_sdl.h` (quién aplica la
  escala) y `sprites_anfitriao.cpp` (herramienta del PC que construye `g2.dat`, `fonts.dat`, `palettes.dat` y `tracks.dat` con
  el código del propio OpenRCT2: salen idénticos byte a byte a los de `openrct2-cli sprite build`).
- **Bibliotecas:** **zstd 1.5.7** (BSD-3-Clause; `tools/openrct2_fuentes.sh` copia `lib/common`, `compress`,
  `decompress` y `LICENSE` a `terceros-incluidos/zstd`; sin ensamblador ni hilos) y **zlib 1.3.1** (la de Freeciv,
  `userland/terceros/zlib/fuentes`).
- **SDL2:** la `userland/libsdl2` propia; para OpenRCT2 se añadieron `SDL_ReadLE16/32`, `SDL_LoadBMP_RW`,
  `SDL_RenderSetVSync`, `SDL_GetKeyFromName`, los eventos de edición de texto y de gestos (no llegan nunca) y un
  `SDL_GameController` sin mandos.
- **Datos:** los libres de `datos-libres/` van a `/apps/openrct2` (objetos, secuencias del título, sonidos y música
  libres). Los del RCT2, comerciales, solo en imágenes privadas: `input_share/games/RCT2` se copia a `/jogos/RCT2`
  (`tools/copiar_jogos.sh`, como el AoE de AoEN).
