# Cube

**Cube** (Start > Games > Cube) is a classic first-person shooter by Wouter van Oortmerssen (2005), with a tiny engine
and network play. SaguiOS draws it with SaguiGL (OpenGL ES 1.1, in software or on the GPU). The code is zlib licensed.

## Data

The system ships a **free package** (a test map, "libre1", with textures and sounds by Aardappel, the author). To play with
the original maps, models and music you must supply its data: when building, `tools/cube_datos.sh` downloads the official 2005
package to `input_share/games/Cube` (private use, not published), or copy the game folder (with `data/` and `packages/`) to
`/jogos/Cube`. That data comes from many authors with their own licenses, so it does not ship with the system (`docs/cube.md`).

If you do not have the original game data, the **"Descargar los datos originales del juego"** button (Download the original game data;
it shows the first time Cube opens with only the free package; afterwards, by hand from Start > Games > "Cube: download the original data", or with `cube --descargar`) downloads it from the original web site: the August 2005
package on SourceForge (`https://sourceforge.net/projects/cube/files/cube/2005_08_29/cube_2005_08_29_unix.tar.gz/download`, game web
site https://cubeengine.com/, about 29 MB). That data belongs to its authors, with their own terms (many allow non-commercial use only),
and is not distributed with SaguiOS: it is downloaded for your own use. The SHA-256 checksum is verified before installing it to
`/jogos/Cube`; if anything fails, or you cancel, nothing is left half done.

## Controls

Arrows or WASD: move. Mouse: look. Left click (or F in the free package): fire. Right click or Space: jump. Wheel or 1 to 4:
weapon. Tab: scores. **Esc: menu.** The key left of 1 opens the console (for example `/map metl3`). F12: screenshot.
E: map edit mode. Ctrl+Alt releases the mouse.

## From a terminal

`cube` (640x480 window), `cube --pantalla-completa` (fullscreen), `cube --datos /jogos/Cube`, `cube -w800 -h600`, `cube -d`
(dedicated server: the others connect over the local network from the "multiplayer" menu).
