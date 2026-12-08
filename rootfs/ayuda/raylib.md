# raylib

**raylib** (Inicio > Programación > «raylib: ejemplos») es una biblioteca de C para hacer juegos y herramientas gráficas
(ventana, figuras, texturas, texto, modelos 3D, sombreadores y sonido) de Ramon Santamaria y colaboradores, con licencia
zlib. SaguiOS trae la versión 5.5 con una plataforma propia (ventana, teclado, ratón, pantalla completa y portapapeles de
SaguiOS) y dibuja con OpenGL ES 2.0 de SaguiGL, por software o por la GPU; el sonido sale por la tarjeta de sonido.

## Los ejemplos

El lanzador abre una lista con los ejemplos oficiales de raylib, sin cambios: ventana básica, figuras 2D, cámara 2D,
teclado y ratón, ventana redimensionable, texturas y texto, cámara 3D en primera persona, formas y mallas 3D, un sombreador
de iluminación y otro de Eratóstenes, el instanciado de mallas, sonido (WAV, OGG y MP3) y el **raygui** (controles de
interfaz, también zlib). Cada uno es un programa de `/apps/bin` con el nombre `rl_<ejemplo>` (por ejemplo `rl_core_basic_window`)
y carga sus recursos de `/apps/raylib/resources`. **Esc** cierra el ejemplo; **F11** lo pasa a pantalla completa y lo devuelve.

## Controles

Los de cada ejemplo (se leen en su ventana). En los de cámara 3D: W, A, S, D, flechas o ratón para mirar; el ratón queda
capturado (Ctrl+Alt lo suelta).

## Para programar con raylib

Los fuentes de la biblioteca y de los ejemplos están en `userland/terceros/raylib`. Un programa nuevo se compila como los demás
ejemplos: con `raylib.mk`, enlazando `libraylib.a`, la SaguiGL 2.0 y la libsagui. Lo que no hay todavía: mandos y pantalla
táctil. Más datos y licencias: `docs/decisoes.md` (D639) y `docs/terceros.md`.

## Herramientas hechas con raylib

**rFXGen** (Inicio > Multimedia > «rFXGen (efectos de sonido)», zlib) genera efectos de sonido para juegos: elija un tipo (moneda, disparo, explosión...), mueva los controles y púlselo para oírlo. Guarda y abre en su carpeta personal; la ventana de nombre de fichero es un cuadro de texto de raygui.
