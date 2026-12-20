<!-- categoria: Juegos y aplicaciones; orden: 52; titulo: Juegos portados -->
# Juegos portados: Freeciv, OpenTyrian, OpenJazz, Command & Conquer y Quake

Estos juegos son **motores libres** que corren en SaguiOS. El motor viene con el sistema; los **datos** (gráficos, sonidos,
niveles y música) no siempre. Cada uno dice qué datos necesita. Si faltan, el juego no arranca o avisa.

| Juego | Menú | ¿Necesita datos del usuario? |
|-------|------|------------------------------|
| **Freeciv** | Estrategia y simulación | No. Los datos vienen en `/apps/freeciv`. |
| **OpenTyrian** | Acción y aventura | No, si la imagen trae los datos. Si no, ver abajo. |
| **OpenJazz** | Acción y aventura | Sí: los ficheros del juego (ver abajo). |
| **Command & Conquer** | Estrategia y simulación | Sí: los ficheros `.MIX` del juego original. |
| **Quake** | Acción y aventura | Sí: el archivo `pak0.pak` del juego. |

Los datos de los juegos comerciales (OpenJazz, Command & Conquer y Quake) **no son libres** y no vienen con SaguiOS. Copia
los tuyos a la carpeta que se indica. SaguiOS no los distribuye.

## Freeciv

Juego de estrategia por turnos (civilizaciones, ciudades e investigación). Hay un servidor y un cliente con ventana (SDL 2).
Los datos están en `/apps/freeciv/data`; las partidas guardadas van a `/home/.freeciv/saves`. Nada que configurar para jugar
en tu equipo.

## OpenTyrian

El shooter vertical del *Tyrian 2.1*. Los 79 ficheros de datos del juego están en `/jogos/opentyrian` (en la partición de
juegos de la imagen, solo de lectura).

Si tu imagen no los trae, ponlos en un pendrive, en la carpeta `/usb/jogos/opentyrian`. El juego los busca allí.

- Pantalla completa: la entrada **OpenTyrian (pantalla completa)** del menú.

## OpenJazz

Plataformas de Jazz Jackrabbit. El motor busca los datos en `/jogos/openjazz` y en cualquier otra carpeta de `/jogos`. Si
encuentra varias versiones, prefiere la completa a la de demostración.

- **Versión completa**: copia sus ficheros (los de `MAINCHAR.000`, `BLOCKS.000` y compañía) a `/jogos/openjazz`.
- **Versión de demostración** (el episodio 1): si tu imagen la trae, funciona sin nada más.
- La configuración y las partidas van a `/home/openjazz`.

## Command & Conquer

El juego de Westwood en su versión libre (Vanilla Conquer). Los gráficos, la música y las misiones son los del original, en
archivos `.MIX`.

- Copia los `.MIX` del juego original a `/jogos/CnC`. El juego busca en esa carpeta y en cualquier otra de `/jogos`.
- Los ficheros que necesita son, entre otros, `CONQUER.MIX`, `GENERAL.MIX`, `UPDATE.MIX`, `SOUNDS.MIX`, `SPEECH.MIX`,
  `TEMPERAT.MIX`, `WINTER.MIX` y `DESERT.MIX`.
- Las escenas de vídeo (`MOVIES.MIX`) son opcionales: sin ellas, el juego se salta las escenas.

## Quake

El motor de id Software con su renderizado por software. Los mapas, gráficos y sonidos están en el archivo `pak0.pak`.

- Copia la carpeta `id1` del juego (con `pak0.pak`) a `/jogos/<nombre>/id1`. El lanzador busca en cada carpeta de `/jogos`.
- Si tienes la versión completa, copia también `pak1.pak` a la misma carpeta. El juego prefiere la completa.
- Sin `pak0.pak` el juego no encuentra sus datos.

## Límites

- Estos juegos corren en software: en equipos lentos, bajan los cuadros por segundo.
- Las partidas de cada juego están en su propia carpeta de `/home`.

## Otras guías

- [Juegos clásicos](juegos-clasicos.md)
- [Emuladores](emuladores.md)
