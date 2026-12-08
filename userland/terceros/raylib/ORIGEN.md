# Origen de raylib (D639)

- **raylib 5.5** (tag `5.5` de https://github.com/raysan5/raylib; Ramon Santamaria «raysan5» y colaboradores). Licencia **zlib/libpng**
  (`LICENSE-zlib.txt`), compatible con la GPL v3 del sistema. La web: https://www.raylib.com/
- En `fuentes/` está el `src/` del upstream **sin** GLFW, RGFW, la copia de `dirent.h` de Windows ni las plataformas de escritorio, web,
  DRM y Android (no se usan; queda `platforms/rcore_template.c` como referencia). Las bibliotecas de `src/external/` que trae raylib
  (miniaudio, stb, dr_libs, cgltf, tinyobj, par_shapes, m3d...) conservan sus licencias (MIT, dominio público, zlib o MIT-0).
- En `ejemplos/` están los ejemplos oficiales (sin tocar) y los recursos que cargan (`ejemplos/resources`: el logo de raylib y las
  fuentes de mapa de bits de los ejemplos de texto, licencias zlib/CC0 del propio raylib).

## Cambios respecto al original (la zlib pide marcarlos; cada uno lleva la palabra `SAGUI` en un comentario)

| Fichero | Cambio |
| --- | --- |
| `fuentes/platforms/rcore_saguios.c` | **nuevo**: la plataforma `PLATFORM_SAGUIOS` (ventana, EGL, teclado, ratón, tiempo, pantalla completa, portapapeles) |
| `plataforma/saguios_janela.c/.h` | **nuevo**: lo que toca la libsagui (ventanas, eventos, mapa de teclas, audio) |
| `fuentes/rcore.c` | incluye `rcore_saguios.c` y rotula la plataforma |
| `fuentes/external/miniaudio.h` | el backend nulo entrega los cuadros a la tarjeta de sonido de SaguiOS; sin prioridades de hilo |
| `fuentes/rlgl.h` | dos constantes de OES |
| `raygui/` | raygui 4.0 (zlib) y su ejemplo controls_test_suite, sin tocar |
| `rfxgen/` | rFXGen (zlib), el `src/` sin tinyfiledialogs ni recursos de otros sistemas; se compila con `CUSTOM_MODAL_DIALOGS` |
| `plataforma/` | `lanzador_raylib.c` (el menú), `principal_raylib.c` y `principal_herramienta.c`, `matematica_extra.c` (`hypotf`) |
