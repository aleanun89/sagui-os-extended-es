<!-- categoria: Juegos y aplicaciones; orden: 29; titulo: Luanti -->
# Luanti

**Luanti** (formerly Minetest; Start > Games > Action and adventure > Luanti) is a free block game engine: a world made
of cubes you can remove and place, with a game inside that sets the rules. This is version 5.18.1 (LGPL 2.1), with its texts in the system language (Spanish or Portuguese; English otherwise), drawn with
SaguiGL's OpenGL ES 2.0 (on the GPU if the computer has one, otherwise on the CPU).

For now it only comes in the development images, with two games: **VoxeLibre** (the default; survival and building, free:
GPL 3 code, Creative Commons textures and music) and **Development Test** (`devtest`), Luanti's own test game. VoxeLibre
needs more: with 512 MB of RAM or without a GPU it is tight (see «Performance»).

## Getting started

1. In the main menu, **Start Game** tab, press **New**, type a name for the world and press **Create**.
2. Choose the world and press **Play Game**. The first time it takes a few seconds to generate the terrain.
3. When you leave (Esc > Exit to Menu, or closing the window) the world is saved in `/root/.minetest/worlds/`.

## Controls

W, A, S, D: walk. Mouse: look (inside the world the mouse is captured; Ctrl+Alt releases it). Space: jump. Shift: sneak.
Left click: break a block. Right click: place the block you hold. Wheel or 1 to 8: choose an item. I: inventory. T: chat.
F12: screenshot (in `/root/.minetest/screenshots/`). Esc: menu.

## Performance

Without a GPU, drawing runs on the CPU and is slow: that is why the world is drawn at half resolution (the interface at
full) with a short viewing range. If the computer has a GPU with acceleration in SaguiOS, set `undersampling = 1` (full
resolution) in `/root/.minetest/minetest.conf` and raise `viewing_range`.

To measure it and send the results: `sh /apps/luanti/medir.sh` in the Terminal (instructions at the top of the script;
the result is left in `/root/luanti-medidas.txt`).

## Network play

Luanti includes its server: `luanti --server --gameid mineclone2 --world /root/.minetest/worlds/servidor --port 30000`
opens it on the local network, and others join from **Join Game** with the computer's address and port 30000. The list of
public Internet servers and the content store (ContentDB) are not in this version.

## Missing

Dynamic shadows (they need OpenGL ES 3) and the Internet server list. Sound uses a simple OpenAL: no echo or Doppler effect.
