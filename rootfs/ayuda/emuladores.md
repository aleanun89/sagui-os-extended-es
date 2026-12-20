<!-- categoria: Juegos y aplicaciones; orden: 53; titulo: Emuladores -->
# Emuladores: Game Boy, Recreativa (DOS y consolas), DOSBox y mGBA

Un emulador reproduce otra máquina para que sus juegos corran en SaguiOS. Los **programas** vienen con el sistema;
los **juegos** (ROM, o carpetas de DOS) son tuyos y no se incluyen.

| Emulador | Cómo se abre | Para qué |
|----------|--------------|----------|
| **GNUBoy** | **Inicio > Juegos > Game Boy (GNUBoy)** | Game Boy y Game Boy Color. |
| **Recreativa** | **Inicio > Juegos > Recreativa (juegos y consolas)** | Lista de juegos de DOS y de otras consolas. |
| **DOSBox** | **Inicio > Juegos > DOSBox** | Programas y juegos de MS-DOS. |
| **mGBA** | orden `mgba` en el Terminal | Game Boy Advance, Game Boy y Game Boy Color. |

## Game Boy (GNUBoy)

- Pon las ROM (archivos `.gb` y `.gbc`) en `/jogos/gb`, que puedes copiar desde Archivos, o en `/home/gnuboy/roms`.
  Los pendrives montados con esas carpetas también valen.
- Al abrirlo sale una lista con el nombre de cada cartucho. También puedes abrir uno directamente: `gnuboy /ruta/juego.gb`,
  o desde Archivos con un doble clic en el `.gb`.

Teclas (se cambian en `/home/gnuboy/gnuboy.rc`):

- **Flechas**: cruceta. **Z** y **X**: botones A y B. **Intro**: Start. **Mayús** (o Tab): Select.
- **F5** guarda el estado y **F7** lo carga; los números **0** a **9** eligen la ranura.
- **F11**: pantalla completa, con la proporción correcta.
- **Esc**: salir (antes guarda la batería del cartucho).

La batería (`.sav`), el reloj (`.rtc`) y los estados (`.sv0` a `.sv9`) se guardan en `/home/gnuboy`.

## Recreativa

Es el lanzador de juegos de DOS y de otras consolas. A la izquierda eliges el sistema («Todos», «DOS», «NES»...). Las ROM
aparecen solas si están en las carpetas de ese sistema, y puedes añadir una ROM o una carpeta a mano. La lista de lo añadido
se guarda en `/home/.config/recreativa/roms.conf`.

- Sus opciones aparecen en la barra de herramientas: **Jugar**, **Añadir**, **Propiedades**, **Configurar**, **Quitar** y
  **Carpeta**. La lista se ve en cuadrícula o en detalles.
- **Propiedades** de cada juego: el programa, el núcleo de la CPU (automático, normal o dinámico), los ciclos, la memoria,
  la tarjeta de sonido y el CD. Los cambios se guardan en `/home/dos/juegos.conf`.
- **Quitar** de la lista no borra ningún archivo: el juego se oculta.

## DOSBox

DOSBox 0.74-3 emula un PC con MS-DOS. Los juegos no vienen con el sistema.

- Copia la carpeta del juego a `/home/dos`, que DOSBox ve como la unidad `C:`. También puedes montar una carpeta de un
  pendrive dentro de DOSBox con `mount c /ruta`.
- Las carpetas de `/home/dos` que tienen un `.exe`, un `.com` o un `.bat` en su raíz aparecen solas en Recreativa; con
  **Añadir** metes el resto. Un `.exe`, un `.com` o un `.bat` también se abre con DOSBox desde Archivos.
- La configuración está en `/home/.config/dosbox.conf`.
- **DOSBox (pantalla completa)** es la entrada del menú que arranca a pantalla completa.

## mGBA

Emula Game Boy Advance, Game Boy y Game Boy Color. No tiene entrada en el menú: se abre desde el Terminal.

```sh
mgba juego.gba
```

- Las ROM van en `/jogos/gba`, `/jogos/gb` o `/jogos/gbc`. No hace falta la BIOS de la GBA: mGBA trae la suya.
- Las partidas guardadas y los estados van a `/home/.config/mgba/`.

## Límites

- En equipos antiguos, algunos juegos de DOS van lentos. En **Propiedades** puedes bajar los ciclos o cambiar el núcleo
  de la CPU.
- Lo que no es tuyo no va en el sistema: usa solo ROM y juegos que tengas derecho a usar (los tuyos o los de licencia libre).

## Otras guías

- [Juegos clásicos](juegos-clasicos.md)
- [Juegos portados](juegos-portados.md)
- [Hardware: información, pantalla y discos](hardware.md)
