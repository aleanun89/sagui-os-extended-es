# Inventario de la ayuda de SaguiOS (v8.5.9.3, ayuda-curso)

Estado de la documentación de la Ayuda (`rootfs/ayuda/`) frente a los programas del menú Inicio
(`kernel/gui/barra.c`, tabla `programas[]`) y de `/apps`. Se hizo el 2026-12-17.

**Cómo se midió.** Cada programa se busca por su fichero fuente (`userland/programas/`, `userland/terceros/`,
`userland/apps/`) y su guía (`rootfs/ayuda/NOMBRE.md`, con `_EN` y `_PT`). «Desfasada» quiere decir que el
programa tuvo un cambio importante después de la última revisión de la guía (fecha de `git log`). Es una señal
aproximada: una fecha nueva no prueba que el texto esté mal, y una fecha vieja tampoco prueba que esté bien.
Lo que no se pudo ligar a un fuente se marca «no localizada».

Idiomas: ES = español, EN = inglés (`_EN.md`), PT = portugués de Brasil (`_PT.md`).

## Estado de partida

Se cuentan los programas del menú y los de `/apps` que no están en el menú.

| Programa (menú) | Binario | Guía | Idiomas | Estado de partida |
|---|---|---|---|---|
| Archivos | arquivos | archivos.md | ES | Sin revisar en esta tarea (solo se cambió un símbolo fuera de Latin-1) |
| Calculadora | calculadora | ninguna | - | Ayuda nueva: accesorios.md (2026-12-17) |
| Editor de texto | editor | ninguna | - | Ayuda nueva: accesorios.md (2026-12-17) |
| Recortes | recortes | ninguna | - | Ayuda nueva: accesorios.md (2026-12-17) |
| Iconos | icones | ninguna | - | Ayuda nueva: accesorios.md (2026-12-17) |
| Música | musica | ninguna | - | Ayuda nueva: multimedia.md (2026-12-17) |
| MIDI | midi | ninguna | - | Ayuda nueva: multimedia.md (2026-12-17) |
| Sintonía (reproductor) | sintonia | ninguna | - | Ayuda nueva: multimedia.md (2026-12-17) |
| Markdown | markdown | markdown.md | ES | Sin revisar en esta tarea |
| Visor de registros | visorlogs | visorlogs.md | ES, EN, PT | Desfasada (fuente del 2026-12-09) |
| Ayuda | ayuda-gui | ayuda.md | ES | Revisada (2026-12-17): las imágenes sí se dibujan (corregido) |
| Mico (editor de código) | mico | mico.md | ES | Desfasada (fuente del 2026-11-18) |
| VisualPythonS | vps | visualpythons.md, visualpythons-manual.md | ES | No localizada (el código va en Python) |
| Explorador SQLite | exploradorsqlite | bases-de-datos.md | ES | No localizada |
| Explorador lite-monkey | exploradorlmk | bases-de-datos.md | ES | No localizada |
| Pluma | pluma | ninguna | - | Sin ayuda |
| Traductor | traductor | ninguna | - | Ayuda nueva: oficina.md (2026-12-17) |
| Macaco (hoja de cálculo) | macaco | ninguna | - | Ayuda nueva: oficina.md (2026-12-17) |
| Tucán (presentaciones) | tucan | ninguna | - | Ayuda nueva: oficina.md (2026-12-17) |
| Arara (diagramas) | arara | arara.md | ES, EN, PT | Al día |
| Quati (maquetación) | quati | quati.md | ES, EN, PT | Al día |
| Paint | paint | ninguna | - | Ayuda nueva: imagenes.md (2026-12-17) |
| Visor de imágenes | visor | ninguna | - | Ayuda nueva: imagenes.md (2026-12-17) |
| PlanoMini (CAD 2D) | planomini | planomini.md | ES, EN, PT | Al día |
| Visor de PDF | visorpdf | ninguna | - | Ayuda nueva: pdf.md (2026-12-17) |
| Reproductor de vídeo | reproductor | ninguna | - | Ayuda nueva: multimedia.md (2026-12-17) |
| Grabadora de sonido | grabadora | ninguna | - | Ayuda nueva: multimedia.md (2026-12-17) |
| Conversor de audio | convertir-audio | ninguna | - | Ayuda nueva: multimedia.md (2026-12-17) |
| Cámara | camara | ninguna | - | Ayuda nueva: multimedia.md (2026-12-17) |
| Cipó (navegador) | cipo | cipo-javascript.md (solo JavaScript) | ES | Parcial: no hay guía general; la de JavaScript es de 2026-11-26 y el programa cambió el 2026-12-08 |
| GebraMini | gebramini | ninguna | - | Sin ayuda |
| Jabuti | jabuti | jabuti.md | ES | Al día |
| Laboratorio de C | labc | laboratorio-c.md | ES | Al día |
| Actividades JClic | jclic | ninguna | - | Sin ayuda |
| Actividades JClic (bajar) | jclicbajar | ninguna | - | Sin ayuda |
| NetSurf (navegador) | netsurf | ninguna | - | Ayuda nueva: navegadores.md (2026-12-17) |
| Sagui Atrapa Bananas | banana | ninguna | - | Ayuda nueva: juegos-clasicos.md (2026-12-17) |
| Solitario Spider | spider | ninguna | - | Ayuda nueva: juegos-clasicos.md (2026-12-17) |
| Buscaminas | buscaminas | ninguna | - | Ayuda nueva: juegos-clasicos.md (2026-12-17) |
| Snake | snake | snake.md | ES | Al día |
| AoEN | aoen | aoen.md, modificar-aoen.md | ES | No localizada (la fuente no está en la ruta esperada) |
| Cube | cube | cube.md | ES, EN, PT | No localizada |
| Cube (pantalla completa, descargar datos) | cube | cube.md | ES, EN, PT | Igual que Cube |
| Brumacanto | brumacanto | brumacanto.md | ES | No localizada |
| Micropolis | micropolis | micropolis.md | ES | Revisada (2026-12-17): menú, capas, teclas y ventana corregidos |
| OpenRCT2 | openrct2 | openrct2.md | ES | Revisada (2026-12-17): atajos de ventana y límite de nombres corregidos |
| raylib: ejemplos | raylib | raylib.md, raylib_EN.md, raylib_PT.md | ES, EN, PT | Al día |
| rFXGen (efectos de sonido) | rfxgen | raylib.md | ES, EN, PT | Solo mencionado en la guía de raylib |
| Capibara: editor | capibara-editor | capibara-editor.md | ES | No localizada |
| Capibara: plataformas / escuadrón | capibara | capibara.md | ES | No localizada |
| OpenTyrian (y pantalla completa) | opentyrian | ninguna | - | Ayuda nueva: juegos-portados.md (2026-12-17) |
| Freeciv | freeciv-sdl2 | ninguna | - | Ayuda nueva: juegos-portados.md (2026-12-17) |
| OpenTTD | openttd | ninguna | - | Sin ayuda |
| OpenJazz (y pantalla completa) | openjazz | ninguna | - | Ayuda nueva: juegos-portados.md (2026-12-17) |
| Command & Conquer | conquer | ninguna | - | Ayuda nueva: juegos-portados.md (2026-12-17) |
| Quake (y pantalla completa) | quake | ninguna | - | Ayuda nueva: juegos-portados.md (2026-12-17) |
| DOOM / Freedoom | chocolate-doom | doom.md | ES | Al día por fecha (fuente y guía del 2026-11-18) |
| Tzar | tzar | tzar.md | ES | Revisada (2026-12-17): menús, mapas aleatorios y ruta del menú corregidos |
| Game Boy (GNUBoy) | gnuboy | ninguna | - | Ayuda nueva: emuladores.md (2026-12-17) |
| Recreativa (juegos de DOS) | recreativa | ninguna | - | Sin ayuda |
| DOSBox (y pantalla completa) | dosbox | ninguna | - | Ayuda nueva: emuladores.md (2026-12-17) |
| Sagui 3D | sagui3d | ninguna | - | Ayuda nueva: juegos-clasicos.md (2026-12-17) |
| CHIP-8 | chip8 | chip8.md | ES | Al día |
| ROM de CHIP-8 (bajar) | python | chip8.md | ES | Al día |
| Terminal | terminal | terminal.md | ES | Revisada (2026-12-17): ruta de configuración y F1 corregidos |
| Administrador de tareas | tareas | tareas.md | ES | Ayuda nueva (2026-12-17) |
| Información del PC | infopc | ninguna | - | Ayuda nueva: hardware.md (2026-12-17) |
| Pantalla | pantalla | ninguna propia (energia.md trata la pantalla apagada) | ES | Ayuda nueva: hardware.md (2026-12-17) |
| Fecha y hora | zona | ninguna | - | Ayuda nueva: accesorios.md (2026-12-17) |
| Configuración | configuracion | configuracion.md (visión general), estilos.md, unidades-red.md | ES | Ayuda nueva por secciones (2026-12-17); las secciones de detalle siguen en sus guías |
| Discos | discos | ninguna | - | Ayuda nueva: hardware.md (2026-12-17) |
| Bluetooth | bluetooth | ninguna | - | Sin ayuda (soporte no fusionado: no se documenta) |
| Instalar SaguiOS | instalar | instalar.md | ES | Ayuda nueva (2026-12-17) |
| DEBUG-APP | debug-app | ninguna | - | Sin ayuda (uso interno) |
| IA (chat) | ia | llm.md | ES | Al día |
| Chat IA | chatia | llm.md | ES | Al día |
| Coruja (calculadora avanzada) | coruja | coruja*.md (7 guías) | ES, EN, PT (la general) | Al día |
| Abubilla (mensajería) | abubilla | abubilla.md | ES, EN, PT | Al día |
| Benteveo (noticias) | benteveo | benteveo.md | ES, EN, PT | Al día |
| Lince (GitHub) | lince | lince.md | ES, EN, PT | Al día |
| Correo | correo | ninguna | - | Ayuda nueva: correo.md (2026-12-17) |
| Escritorio remoto (VNC) | vnc | ninguna | - | Ayuda nueva: remoto.md (2026-12-17) |
| Wi-Fi (ventana del icono de red) | wifi | wifi.md | ES | Ayuda nueva (2026-12-17) |
| Wireguard (VPN) | wg | ninguna | - | Ayuda nueva: remoto.md (2026-12-17) |
| Reparar | reparar | reparar.md | ES | Revisada (2026-12-17): se añade --sin-copia |
| Energía y pantalla | energia | energia.md | ES | Revisada (2026-12-17): valores por defecto y orden verificados, sin cambios |
| Escáner | escaner | escaner.md | ES | Sin revisar en esta tarea |
| Unidades de red | configuracion | unidades-red.md | ES | Revisada (2026-12-17): ruta del menú corregida |

Programas de `/apps` que no están en el menú:

| Programa | Guía | Estado |
|---|---|---|
| sqlite3 | bases-de-datos.md (la menciona) | Parcial |
| qjs (JavaScript) | cipo-javascript.md | Parcial |
| gprolog (intérprete de Prolog) | ninguna | Sin ayuda |
| cc (compilador C de SaguiOS) | lenguajes/c.md | Al día en lo general (no comprobado el compilador) |
| chip8asm | chip8.md | Al día |
| sgldemo, es11demo, es20demo | opengl-es.md, 11-graficos | Parcial (demos) |
| java, javac | java.md | Al día |
| python, python-x87 | python.md, python-tk.md | Al día |
| pascal | pascal.md | Desfasada (fuente del 2026-11-14; guía del 2026-11-08) |
| tcc | tcc.md | Al día |
| gcc, g++, binutils, patch, pkg-config | lenguajes/gcc.md | ES, EN, PT | Ayuda nueva (2026-12-17) |
| git, make, awk, vim, valkey, lua, ffmpeg | git.md, make.md, awk.md, vim.md, valkey.md, lua.md, ffmpeg.md | Al día (por fecha) |

## Idiomas

- Con `_EN` y `_PT`: `arara`, `quati`, `planomini`, `abubilla`, `benteveo`, `lince`, `coruja`, `cube`, `raylib`,
  `visorlogs`, y todas las guías de `lenguajes/` y de `sistemas-operativos/`.
- Solo español: el resto de `rootfs/ayuda/*.md`. Se acepta así porque la Ayuda vuelve al español cuando no hay
  versión (`ayuda-gui.c`).

## Cambios de este trabajo (v8.5.9.3-ayuda-curso, 2026-12-17)

**Guías nuevas (ES):** `accesorios.md` (calculadora, editor, recortes, iconos, fecha y hora), `juegos-clasicos.md`,
`juegos-portados.md`, `emuladores.md`, `multimedia.md`, `imagenes.md`, `pdf.md`, `oficina.md` (Pluma, Tucán, Macaco,
Traductor), `correo.md`, `navegadores.md` (Cipó y NetSurf), `hardware.md` (información, pantalla y discos), `remoto.md`
(VNC y WireGuard), `tareas.md`, `configuracion.md`, `wifi.md`, `instalar.md`. Guía nueva en tres idiomas:
`lenguajes/gcc.md`.

**Corregidas:** `ayuda.md` (imágenes), `micropolis.md`, `openrct2.md`, `tzar.md`, `estilos.md`, `atajos.md` (Windows+L y
tabla de atajos por programa), `terminal.md`, `unidades-red.md`, `reparar.md`, `aoen.md`. Se han quitado números de
decisión, rutas del repositorio, variables de make y referencias a pruebas de las guías de usuario.

**Sin cambios de contenido (revisadas):** `energia.md`.

**Sin ayuda todavía:** GebraMini, Actividades JClic (y JClic para bajar), gprolog, DEBUG-APP y Bluetooth (no documentado:
el soporte Bluetooth de la tarjeta Intel 7265 y los mandos por Bluetooth no están fusionados). Quedan fuera de las guías de usuario las órdenes
`tools/...` de la guía de Go y de Java: se usan en el PC y dependen del repositorio.

**Ficheros de la prueba de curso:** `tests/curso_asm.py` y `tests/curso_gpu.py` (anclas y rangos movidos);
`tests/manuales_lenguajes.py` (lista de guías con `gcc`).
