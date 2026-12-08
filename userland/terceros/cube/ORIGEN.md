# Origen de Cube (D543)

- **Cube**, versión final de agosto de 2005 (`cube_2005_08_29_src_zlib.zip`, SourceForge, proyecto «cube»; https://cubeengine.com/).
  Autor: Wouter van Oortmerssen. Licencia zlib (`LICENSE-zlib.txt`, el readme de las fuentes). El código está en `jogo/src/`.
- **ENet** (Lee Salzman), la copia que trae Cube, en `jogo/enet/`. Licencia MIT (`jogo/enet/LICENSE`).
- Solo se copiaron `src/*.cpp`, `src/*.h` y los `.c` y cabeceras de ENet que usa el cliente; no se copian los proyectos de Windows,
  las bibliotecas (`lib/`, `include/`: SDL, FMOD, zlib de Windows), ni **ningún dato del juego** (mapas, texturas, modelos, sonidos, música:
  ver `docs/cube.md` para las licencias de cada paquete).

## Cambios respecto al original (la zlib pide marcarlos; cada uno lleva la palabra `SAGUI` en un comentario)

| Fichero | Cambio |
| --- | --- |
| `src/console.cpp` | sin X11 ni `SDL_syswm` (el portapapeles del sistema no existe) |
| `src/main.cpp` | `-L<mapa>` elige el mapa de arranque; a pantalla completa el dibujo toma el tamaño real de la ventana; `explosion.png` si no hay `.jpg`; captura en BMP propio (la SDL 2 del sistema no tiene superficies de 24 bits); marcas `CUBE_FPS` y `CUBE_POS` en la salida estándar |
| `src/rendergl.cpp` | `installtex` carga a un buffer RGB apretado (`SDL12_IMG_LoadRGB`) |
| `src/rendermd2.cpp` | un modelo que falta ya no es un error fatal: no se dibuja |
| `src/weapon.cpp` | marca `CUBE_DISPARO` para las pruebas |
| `jogo/enet/unix.c` | `sendto`/`recvfrom` en lugar de `sendmsg`/`recvmsg` (la libc del sistema no los tiene) |

Los ficheros de Cube llevan los finales de línea del original (CRLF): conviene no normalizarlos para que la diferencia con el original se vea.
