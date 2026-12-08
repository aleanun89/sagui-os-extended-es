# raylib

**raylib** (Start > Programming > "raylib: examples") is a C library for making games and graphical tools (window, shapes,
textures, text, 3D models, shaders and sound) by Ramon Santamaria and contributors, under the zlib license. SaguiOS ships
version 5.5 with its own platform layer (SaguiOS window, keyboard, mouse, full screen and clipboard) and draws with
SaguiGL's OpenGL ES 2.0, in software or on the GPU; sound goes out through the sound card.

## The examples

The launcher opens a list of the official raylib examples, unchanged: basic window, 2D shapes, 2D camera, keyboard and mouse,
resizable window, textures and text, first-person 3D camera, 3D shapes and meshes, a lighting shader and an Eratosthenes
shader, mesh instancing, sound (WAV, OGG and MP3) and **raygui** (interface controls, also zlib). Each one is a program in
`/apps/bin` named `rl_<example>` (for instance `rl_core_basic_window`) and loads its resources from `/apps/raylib/resources`.
**Esc** closes the example; **F11** toggles full screen.

## Controls

Each example's own (read them in its window). In the 3D camera ones: W, A, S, D, arrow keys or the mouse to look around; the
mouse is captured (Ctrl+Alt releases it).

## Programming with raylib

The sources of the library and the examples are in `userland/terceros/raylib`. A new program is built like the others: with
`raylib.mk`, linking `libraylib.a`, SaguiGL 2.0 and the libsagui. Not there yet: gamepads and touch screens. More details and
licenses: `docs/decisoes.md` (D639) and `docs/terceros.md`.

## Tools made with raylib

**rFXGen** (Start > Multimedia > "rFXGen (sound effects)", zlib) generates sound effects for games: pick a type (coin, shoot, explosion...), move the controls and press it to listen. It saves and opens in your home folder; the file name window is a raygui text box.
