# AoEN en SaguiOS (D382, mejora 140)

AoEN es un juego de estrategia en tiempo real al estilo de Age of Empires, escrito desde cero por el mantenedor
(C99 + SDL2, dibujo por software). Código en `userland/juegos/aoen/` (GPL-3.0-or-later). Se abre desde
**Inicio > Juegos > AoEN**; ayuda para el jugador en `/ayuda/aoen.md`.

## Datos y licencias

- **No se distribuye** ningún dato del Age of Empires original (`GRAPHICS.DRS`, `INTERFAC.DRS`, `TERRAIN.DRS`, `SOUNDS.DRS`),
  ni las texturas HD de terreno ni la música MIDI de `input_share/aoen`: son de terceros. No van a git ni a las imágenes
  públicas (`INPUT_SHARE=`).
- Orden de búsqueda de los datos: argumento, `AOEN_DATA`, `aoen.cfg` (`aoen-config`), **`/jogos/AOE`** (con `DATA` o
  `GAME/DATA`) y `/jogos/AOE/DATA`. `input_share/games/AOE` los deja en `/jogos/AOE` en las imágenes privadas.
  Texturas y música: `/apps/aoen/texturas` y `/apps/aoen/musica` (las copia `aoen.mk` si existen en
  `$(INPUT_SHARE)/aoen`; ver `docs/input_share.md`). Configuración y partidas: `~/.config/aoen/`.
- `stb_image` (dominio público o MIT): `userland/terceros/stbimage/`, fila en `docs/terceros.md`.

## Compilar

`make` lo incluye (`userland/juegos/aoen/aoen.mk`): `/apps/bin/aoen` y `/apps/bin/aoen-config`. Sin los DRS el juego
muestra las instrucciones en su ventana.

## Límite de FPS (Opciones > Gráficos, D476)

Selector «Límite de FPS»: **60** (de serie), **30** o **Ilimitado**. La espera duerme (no gasta CPU) y el audio va por su hilo, así que no se corta.
Se guarda como `fps_max` en `aoen.cfg` (60, 30 o 0) y vale al arrancar; `AOEN_FPS_MAX=N` manda para esa vez. A 30 el portátil se calienta y suena
menos; ilimitado sirve para medir. Además, la variable general `SDL_SAGUI_FPS_MAX` de la SDL de SaguiOS (`docs/sdl-gpu.md`) también se aplica.

## Efectos gráficos (Opciones > Gráficos)

Tres perfiles: **Equipos lentos** (todo apagado: el AoEN original), **Normal** (transiciones, agua, niebla suave, sombras,
partículas, obras y ruinas; por defecto con SSE2) y **Completo** (más día y noche y zoom suave). Cada efecto se activa por
separado (perfil «Personalizado»). Para depurar: `AOEN_EFECTOS=0|1|2`, `AOEN_FX=<máscara de bits>` (1 transiciones, 2 agua,
4 niebla, 8 sombras, 16 partículas, 32 obras, 64 día y noche, 128 zoom suave). Interfaz: escala entera (x2 desde 1600x960).
Presentación: superficie de la ventana o renderizador 2D de la SDL (`render2d`, `AOEN_RENDER=1`).

## Variables de prueba

`AOEN_SCENE=game|fx|options`, `AOEN_SEED`, `AOEN_SELECT=1`, `AOEN_FULL=1` (pantalla completa a la resolución del escritorio),
`AOEN_BENCH=N` (N cuadros sin límite de 60 por segundo, con la cámara en vaivén, y sale), `AOEN_FPS_LENTO` y `AOEN_AUDIO_WAV` (audio, D431). Cada suceso sale por el registro
(serie) como `[AOEN] ...`.

## Rendimiento (fps, escaramuza de 4 jugadores, cámara en vaivén)

Antes (sin rutas rápidas, división por píxel, ARGB, minimapa por cuadro; DRS sintéticos):

| Máquina | 800x600 | 1024x768 |
|---|---|---|
| QEMU TCG (sin KVM) | 26 | 20 |
| QEMU KVM | 226 | 116 |

Después (sin efectos, misma escena y medida con cámara en vaivén; los números de antes eran con cámara quieta):

| Máquina / efectos | 800x600 | 1024x768 |
|---|---|---|
| TCG, efectos 0 / 1 / 2 | 149 / 100 / 68 | 114 / 56 / 88 |
| KVM, efectos 0 / 1 / 2 | 1622 / 1225 / 923 | 1304 / 732 / 909 |

**Con los datos reales** (medida privada, KVM, cámara en vaivén, DRS originales sin texturas HD): 800x600, efectos 0 / 1 / 2:
1667 / 635 / 645 fps; 1024x768: 1212 / 488 / 494 fps. **Con las texturas HD opcionales** (terreno calculado píxel a píxel con
coma flotante) bajaba a unos 13 fps (800x600) y 10 fps (1024x768), con cualquier perfil. **v8.5.4.7:** el terreno HD pasa a
punto fijo (ver «v8.5.4.7: interfaz») y con KVM sube de 14,8 a 235 fps a 1024x768 (de 0,7 a 20 sin KVM) (perfil Normal, texturas HD, DRS sintéticos;
`AOEN_HD_FLOAT=1` vuelve a la versión de coma flotante para comparar). El perfil *Equipos lentos* sigue sin texturas HD salvo que
se pidan en Opciones.

Con cámara quieta y efectos 0 (comparable con «antes»): TCG 57 y 53 fps, KVM 811 y 667 fps. Las medidas con TCG son ruidosas
(otros procesos en el equipo). Pendiente: Pentium III y
Athlon reales.

## v8.5.4.7: funcionalidades

- **Asedio** (Taller de asedio, Hierro): balista (daño alto a unidades), catapulta y catapulta pesada (daño de área; la pesada
  pide la mejora Ingeniería). Mejoras: Ingeniería (alcance), Balística (+25% de daño).
- **Flota** (Muelle, en la orilla, Edad de Herramientas): barco de pesca (clic derecho en un pez; entrega en el muelle), barco de
  transporte (clic derecho de una unidad sobre el barco para embarcar; mandar el barco a tierra desembarca) y trirreme.
- **Murallas** (piedra) con Muralla media y Fortificación (Centro de gobierno); **torres** con Centinela, Guardia y Ballesta.
- **Mejoras**: Arquitectura, Rueda, Monoteísmo, Fe. **Civilizaciones**: bonificación de asedio o de barcos y mejoras prohibidas.
- **Victoria** (`Setup.victory`): conquista, Maravilla, reliquias (60 s) o tiempo (puntuación). **Diplomacia**: enemigo,
  neutral, aliado y tributo (hace falta un mercado).
- **Órdenes**: Mayús + clic derecho encola puntos de ruta (hasta 4); patrulla.
- Partidas guardadas: formato 9 (D530: 12 jugadores); las anteriores se rechazan como incompatibles.

Estas funciones del juego están en `game.c`; la interfaz que las muestra (menús, tooltips, pantalla final) la lleva otra rama.
`userland/juegos/aoen/NOTAS-IA.md` explica lo que la IA aún no usa.

## v8.5.4.7: interfaz

La interfaz se rehace entera; el bucle queda en `main.c` y lo demás en cinco ficheros: `ui_comun.c` (controles, ayudas
emergentes, iconos, texturas de los paneles, foco del teclado, comprobación de solapes), `ui_menu.c` (menú principal,
configuración de la partida, opciones, partidas guardadas), `ui_hud.c` (barras de la partida, ficha de la selección, rejilla de
órdenes, minimapa, avisos y órdenes con el ratón y el teclado), `ui_paneles.c` (marcador, diplomacia, ayuda de teclas, pausa,
pantalla final) y `ui_pruebas.c` (guiones de prueba). El estado compartido está en `interfaz.h`.

- **Texto:** la fuente de 8x16 de SaguiOS (minúsculas y acentos, con sombra), tomada de la libsagui (`AOEN_FONTE_SAGUI`);
  fuera de SaguiOS sigue la de 5x7.
- **Aspecto:** con los datos originales, las barras y los diálogos usan las texturas de INTERFAC.DRS del estilo de la
  civilización del jugador (piedra egipcia, mármol griego, ladrillo babilonio, madera asiática; el relieve de la barra inferior
  se repite con su periodo, que se busca comparando columnas) y los iconos originales de recursos, órdenes y mejoras; la
  bandera del punto de reunión es la animada del juego. Sin ellos (DRS sintéticos) hay iconos y paneles dibujados.
- **Disposición** (coordenadas lógicas, x2 a partir de 1600x960): barra superior de 32 (recursos con quién los recoge,
  población, edad con su progreso, reloj y velocidad, puntuación, diplomacia, ayuda, menú) y barra inferior de 150 si caben
  tres filas de órdenes (alto lógico desde 600) o 118 (la de 1920x1080 con x2 es de 960x540): ficha, rejilla y minimapa; los
  botones de aldeano y soldado inactivos y los filtros del minimapa van en las esquinas que deja libres el rombo. Medido sin
  solapes a 640x480, 800x600, 1024x768, 1280x720 y 1920x1080 (`AOEN_SOLAPES=1` cuenta los bloques que se pisan).
- **Ficha:** retrato con el color del jugador, vida, ataque, armaduras cuerpo a cuerpo y a distancia, alcance (con el mínimo),
  velocidad, el aumento de las mejoras en verde (la ayuda dice cuáles), carga y estado; edificios con la cola (clic: cancelar),
  la mejora y la edad en curso; varios tipos agrupados con su número y vida media (clic: solo ese tipo; Mayús: quitarlo).
- **Órdenes:** rejilla de 3x(5..9) o 2x(4..10) con páginas; cada botón tiene ayuda (nombre, coste con iconos y tiempo,
  requisitos, tecla y descripción) y, si está gris, el motivo («Necesitas la Edad del Bronce», «Falta oro: 30», «Necesitas más
  casas», «La cola está llena (5)»). Teclas 1..9, 0 por posición y letras fijas: Z X C V posturas, G proteger, P patrullar,
  Q detener, E desembarcar, R embarcar, Y punto de reunión, Supr eliminar, AvPág/RePág páginas.
- **Mapa:** Mayús+clic derecho encola puntos de ruta (se dibujan con puntos), la patrulla se ve entre sus dos extremos, cada
  orden deja una marca breve, doble clic elige todos los del tipo a la vista y Mayús+clic añade o quita.
- **Avisos** (arriba a la izquierda, se borran a los 12 s): ataque (parpadea, clic o Espacio para ir), edades propias y
  ajenas, mejoras terminadas, obras terminadas, población llena, Maravillas, cambios de diplomacia y derrotas. Cuentas atrás
  de Maravilla, reliquias y tiempo límite, visibles para todos.
- **Diplomacia (F3):** relación con cada jugador (la máquina decide con `cmd_diplomacy`), tributo de 50 a 500 por recurso con el
  20 % del mercado indicado y el motivo si no se puede; de los aliados de la máquina, `ia_estado` en la ayuda.
- **Marcador (Tab):** compacto, ampliado (edad, población, militar, economía, tecnología, total) o nada.
- **Pantalla final:** pestañas Resumen, Militar, Economía, Tecnología y Gráfica (la puntuación cada 15 s, `hist[]`).
- **Configuración de la partida:** por jugador color, civilización (con su descripción y estilo), equipo y dificultad (con la
  descripción de cada una, «Muy difícil» incluida); mapa (tipo, tamaño, semilla), recursos (cuatro preajustes o por recurso),
  población máxima, victoria y tiempo límite, mapa explorado y **modo espectador** (la máquina también juega por ti). La
  **vista previa** genera el mapa de verdad con la misma semilla (unos milisegundos a 100x100) y marca los inicios. Todo con
  el teclado (flechas o Tab, Izquierda/Derecha, Intro). En pantallas de menos de 760 de ancho lógico, dos pestañas.
- **Ayuda (F1):** las teclas, en la partida; la ayuda completa sigue en `/ayuda/aoen.md`.

**Terreno HD en punto fijo:** la posición en el mundo va en 16.16 y avanza sumando un paso por píxel; el ruido de las manchas se
precalcula en las esquinas de las casillas (una vez por mapa) y se interpola; las ondas del agua salen de una tabla de senos
con la fase en 0.32; niebla y mezclas con pesos de 0 a 256. Comparado con la versión de coma flotante en el PC: PSNR 58,7 dB
(prácticamente igual). Además ni el terreno HD ni el de losetas se dibujan bajo las barras.

| Terreno HD, perfil Normal (DRS sintéticos, cámara en vaivén) | 800x600 | 1024x768 |
|---|---|---|
| SaguiOS KVM: coma flotante -> punto fijo | 27,3 -> 387 fps | 14,8 -> 235 fps |
| SaguiOS TCG (sin KVM) | | 0,7 -> 20,1 fps |
| PC (x86-64, SSE, datos reales) | | 181 -> 304 fps |

La interfaz nueva cuesta poco: en el PC, 1024x768 sin efectos, de 1801 a 1422 fps (texturas de las barras ya dibujadas y
copiadas por filas).

**Variables de prueba de la interfaz:** `AOEN_PRUEBA=teclado|ayuda|reunion|cola|patrulla|alerta|diplomacia|seleccion`
(guiones de `ui_pruebas.c`, que simulan ratón y teclado), `AOEN_SCENE=setup|final` (`AOEN_PEST=0..4` elige la pestaña),
`AOEN_SOLAPES=1`, `AOEN_HD_FLOAT=1`. Prueba: `h389_aoen.py interfaz` (capturas H389-20 a H389-29).

**Pendiente:** que la máquina proponga paz o alianza al humano con un aviso de aceptar o rechazar (la IA no lo hace aún:
`NOTAS-INTERFAZ.md`), iconos propios para mejoras que no tienen dibujo en el original, y arrastrar el ratón para formar.

## v8.5.4.7: IA de la máquina (`ia.c`)

La IA sale de `game.c` a `userland/juegos/aoen/ia.c` (game.c solo llama a `ia_actualizar`). Cada jugador de la máquina piensa
cada 2 s (fácil), 1 s (normal) o 0,6 s (difícil y muy difícil):

- **Visión sin trampas:** una cuadrícula de celdas de 4x4 casillas con lo explorado y lo visible ahora, y la memoria de los
  edificios enemigos vistos. Solo ataca lo que ha visto; si no conoce nada, explora (primero el anillo donde empiezan los
  jugadores, después lo que hace más tiempo que no ve). La «muy difícil» ve un 20 % más lejos (no lo ve todo).
- **Economía:** reparto de aldeanos por recurso según lo que necesita (edad siguiente, piedra para torres, lo que sobra pesa
  menos), almacenes y graneros junto al recurso que se recoge más lejos, casas antes de llenarse (con más margen cuanto más
  produce), granjas cuando se acaba la comida silvestre, caza y exploración si se queda sin comida, mercado (difícil) para
  cambiar sobrantes. Muelle y barcos de pesca donde hay peces.
- **Edades:** construye lo que pide la edad siguiente y ahorra para ella, pero mantiene un ejército mínimo mientras ahorra.
- **Ejército:** la mejor unidad de cada edificio según fuerza/coste y lo que ha visto del rival (arqueros contra infantería,
  caballería contra arqueros, hoplitas y falanges contra caballería); asedio (2-4 máquinas) contra edificios; sacerdotes que
  siguen al grupo y curan; un explorador a caballo. Defiende la base con todo lo que tiene (los aldeanos heridos huyen al
  centro urbano). Ataca en grupo: se reúne entre la base y el centro del mapa, sale cuando su fuerza supera 1,3 veces la mayor
  fuerza rival que ha visto, avanza por pasos con los rezagados alcanzando al grupo, y se retira si pierde dos tercios y el
  rival es más fuerte (los heridos vuelven antes). Contraataca tras rechazar un ataque.
- **Islas:** muelle, trirremes que exploran el agua y atacan la costa, y transportes que embarcan a 5 soldados cada uno y zarpan
  juntos hacia el objetivo. **Murallas** (difícil): tramos sueltos delante de la base con huecos (la búsqueda de caminos no
  abre brechas). **Torres** (1 normal, 3 difícil) y sus mejoras.
- **Diplomacia** entre máquinas: si hay un líder claro, busca la paz y la alianza con otro rival que tampoco lo es; con
  mercado, envía tributo a un aliado escaso. A los humanos no les propone nada (la difícil y la muy difícil no aceptan alianzas).

| Dificultad | Aldeanos | Mejoras | Primer ataque | Retirada y contraunidades | Otras |
|---|---|---|---|---|---|
| Fácil | 10-18 | no | 15 min, 6 soldados, lo más barato | no | edades lentas (Herramientas no antes de 7 min) |
| Normal | 14-34 | economía (todas desde el Bronce) | 10 min, 8 | sí | 1 torre, sacerdote |
| Difícil | 18-50 | todas | 8 min, 10 | sí | 3 torres, murallas con huecos, mercado, 3 obras a la vez |
| Muy difícil | 18-55 | todas | 7 min, 10 | sí | la difícil + **visión +20 %** y **recogida +0,22/s por recolector** (declarado en el menú) |

- **Victorias alternativas:** con la victoria por Maravilla (o la estándar, la difícil cuando le sobra) construye la Maravilla
  con 6-10 aldeanos y ahorra para ella, la guarda con el ejército y sale enseguida contra una Maravilla rival (las terminadas
  las anuncia el juego a todos). Con la de reliquias lleva más sacerdotes, las busca por todo el mapa y ataca los templos rivales.
- **Islas:** cada casilla de tierra sabe a qué isla pertenece (relleno al empezar), así que nadie va a por un recurso de otra
  isla. Si en la propia se acaba la madera o el oro, un transporte lleva 5 aldeanos a otra isla conocida, donde levantan un
  almacén (colonia). Los desembarcos salen en oleada (todos los transportes a la vez) con los trirremes delante; el ejército de
  tierra se limita a 20-30 para dejar población a la flota, y el mercado llega antes si falta oro.
- **Final de las partidas «cada uno por su cuenta»:** las paces y alianzas hechas durante la partida se rompen cuando ya no
  queda ningún enemigo vivo (los equipos del menú se respetan siempre), para que la partida termine.
- Los aldeanos son como mucho la mitad de la población máxima de la partida.

**Rendimiento del mundo (v8.5.4.7):** `nearest_enemy` usa una rejilla de celdas de 8 casillas que se rehace en cada tic, y la
población máxima se calcula para todos los jugadores de una vez por tic. Con 8 jugadores de la máquina en 400x400, 10 minutos
de juego pasan de 37 s a 14 s en el PC; la partida guardada sigue igual al recargarla (`AOEN_SCENE=savetest`: IDENTICAL).

**IA contra IA** (`tests/aoen_ia.c`, en el PC, sin ventana; mapa 100x100 de tierra, 75 de población, `h389_aoen.py ia`):
difícil contra fácil 20-0 (media 18 min), normal contra fácil 10-0 (23 min), difícil contra normal 7-1 (2 sin terminar en
islas), muy difícil contra difícil 14-4 en 20 (25 min; con +0,25 ganaba 18-0 y con +0,20, 12-6), normal contra normal 5-5 (28 min). Edades: la
normal y la difícil llegan a Herramientas a los 4 min y al Bronce a los 10-13; la fácil a Herramientas a los 7,5. En islas
terminan casi todas gracias a los transportes; algunas se alargan más de 60 min. Tras las mejoras de islas (30 partidas
en mapa de islas): difícil contra fácil 10-0 (25 min), normal contra normal 5-4 con 1 sin terminar, difícil contra normal 6-1
con 3 sin terminar (40 min de media). Las que no terminan son un último aldeano escondido o una flota rival que domina el mar.
Con la victoria por Maravilla y partida rica (`AOEN_IA_RICO=1 AOEN_IA_VICTORIA=2`) todas terminan en 10-20 min, la mayoría
por Maravilla; con reliquias (`AOEN_IA_VICTORIA=3`) la mitad termina por reliquias.

## v8.5.4.7: victoria compartida, recursos del mapa y comercio

Tres opciones nuevas en la configuración de la partida (formato de partida guardada 5; las de formato 4 se rechazan como
incompatibles, porque `Setup` cambia de tamaño):

- **Victoria compartida por equipos y aliados** (activada por defecto). La conquista acaba cuando ha caído alguien y todos los
  que quedan son del mismo bando (`mismo_bando`: mismo equipo del menú o, con esta opción, aliados por la diplomacia); ganan
  todos juntos, también los del bando que ya cayeron, y el humano ve «VICTORIA (compartida)». La Maravilla y las reliquias de
  un aliado cuentan para el bando. La IA no rompe sus alianzas en este modo (solo las paces). Desactivada: solo un equipo del
  menú gana; las alianzas de la partida se rompen al final. Si el humano juega en modo espectador, su caída no acaba la partida.
- **Riqueza** (recursos del mapa: escasos, normales —por defecto—, abundantes). Además de lo de la base, cada jugador recibe los
  mismos parches de expansión de oro y piedra a unas 24 casillas (16 en mapas pequeños), en su lado del mapa y en su isla
  (escasos 1+1 de 2 casillas, normales 1+1 de 4, abundantes 2+2 de 5). Luego hay minas y bayas repartidas, (tamaño/2500 +
  2·jugadores) × 0,5/1/2, cada sitio con hasta 40 reintentos; los bosques son más o menos densos según el nivel, y en las islas
  la mayor isla sin jugadores recibe 2-4 parches de oro y piedra. En 100x100 con 4 jugadores hay 85, 157 y 349 casillas de oro y
  piedra; las distancias medias de los parches de cada jugador difieren menos de una casilla.
- **Comercio mejorado (barcos y carros)** (desactivada por defecto, como el juego original; así un jugador nuevo ve solo el modo
  clásico). El **barco mercante** (Muelle, Herramientas) y el **carro mercante** (Mercado, Bronce; gráfico provisional del carro
  arquero; el barco usa el barco de carga 648 del original) van y vienen entre un muelle o mercado propio y el de **otro jugador**
  (cualquiera: aliado, neutral o enemigo), fijado con clic derecho; la ruta se repite sola hasta que se le da otra orden.
  La distancia `d` es la recta entre los centros de los dos edificios (la misma para barcos y carros, y no cambia de un viaje a
  otro aunque el camino real sí):
  - **modo oro** (siempre): `oro = min(120, 5 + 0,6·d)` por viaje de ida y vuelta; nadie pierde nada.
  - **modo intercambio** (solo con la opción): carga 15 del recurso «dar» en su puerto (si no los hay, espera allí: «Esperando
    15 de piedra»), los cambia en el puerto ajeno sin tocar a su dueño y al volver da `floor(15 · min(3, 1 + d/60) · tasa)` del
    recurso «recibir», con `tasa = clamp(total_recibir / total_dar, 0,25, 4)` sobre lo que tienen ahora todos los jugadores
    vivos (total_dar 0 cuenta como 1). Máximo 180 por viaje; en la práctica 20-90. Si se hunde con carga, se pierde.
  - **Reglas de equilibrio (decisión del mantenedor):** el jugador del puerto de destino no pierde nada (ni en el modo oro ni en
    el intercambio); vale cualquier puerto ajeno, también el de un aliado; y el intercambio puede rendir más que el modo oro
    (hasta 180 por viaje frente a 120), a cambio de inmovilizar 15 del recurso y de depender de la escasez de la partida.
  - Cambiar el modo, «dar» o «recibir» a mitad de ruta la reinicia (sin carga y desde el puerto propio): si había cargado 15 y aún
    no había salido del puerto, se le devuelven; si ya había salido, se pierden. Si el puerto ajeno desaparece, el mercante queda
    libre («Ruta perdida»); si es el propio, busca otro propio y, si no hay, también queda libre.
  - La IA (normal y más) tiene 1-3 mercantes en modo oro hacia el puerto ajeno no enemigo más lejano (o el enemigo más cercano) y,
    con la opción, pasa uno al intercambio cuando le sobra un recurso (más de 900) y le falta otro (menos de 150).

Medidas con el arnés (10 partidas por serie): en tierra, difícil contra fácil 10-0, normal contra difícil 1-8, muy difícil
contra difícil 9-1; en islas, difícil contra fácil 10-0 (18 min), y entre rivales parejos aún 4 de cada 10 pasan de 60 min.

## v8.5.4.10r2: barcos en tierra, modo intercambio y edificios contra el original

Fallos que vio el mantenedor jugando, y lo que se cambió:

1. **Los barcos atravesaban tierra.** `walk_step` seguía la ruta casilla a casilla, pero cuando no había ruta (la búsqueda no
   encontraba camino y la casilla más cercana era la de salida), en el tramo final hacia `tx,ty` y al atacar algo en tierra (con
   un `tx,ty` viejo) iba en línea recta sin mirar el terreno; además, `unstick` apartaba a los barcos buscando casillas **de
   tierra**. Con 4 unidades por jugador y órdenes al azar, en islas había miles de casos por partida, y en las partidas de IA
   contra IA en islas la tropa también **andaba por el agua** (así era como la IA invadía otras islas). Ahora todo movimiento
   pasa por `mover_a`: una unidad no cambia de casilla a otra de distinto terreno (agua para los barcos, tierra para el resto;
   en diagonal tampoco cruza una esquina), y si el paso no vale se desliza por un eje o se para en la orilla y suelta la ruta
   (quien la pidió la vuelve a buscar o se detiene). Lo usan también los empujones entre unidades, `unstick` (que ya busca la
   casilla de la unidad) y el retroceso de las catapultas. Una unidad que ya estuviera en terreno ajeno (partida antigua) puede
   moverse para salir. Al atacar, el `tx,ty` es el del objetivo. La IA ya no cuenta barcos ni pasajeros como amenaza dentro de
   su base (el ejército de tierra no los alcanza y se quedaba «defendiendo» para siempre); ahora invade en transporte.
   Prueba: `h389 terreno` (6 partidas de 150 s con barcos y tropa recibiendo órdenes al azar cada medio segundo, en islas y
   costa: 0 unidades en terreno ajeno en 27 000 comprobaciones, y todos siguen moviéndose, embarcando y desembarcando) y las
   partidas de `h389 ia` comprueban el terreno en cada tic. Como la tropa ya no cruza el mar andando, en islas la difícil tarda
   más en acabar con la fácil (media de 40 min en vez de 20; 5 de 6 antes de una hora, como antes del arreglo).
2. **No se podía configurar el modo intercambio del mercante.** El botón de cada orden de comercio (`OR_COM_*`) buscaba su
   icono en `por_tipo[]`, que acababa en `OR_ELIMINAR`: leía fuera de la tabla. Ahora tienen icono propio (oro, o el recurso
   que se da o se recibe). Los botones se llaman «Modo oro» (O), «Modo intercambio» (I), «Dar» (N) y «Recibir» (M). Sin la
   opción «Comercio mejorado», «Modo intercambio» sale gris y su ayuda dice «Activa Comercio mejorado al crear la partida»; la
   ficha del mercante lo repite en una segunda línea (con la opción, resume las teclas y los recursos). Los barcos ya no ofrecen
   «Embarcar». En la configuración, la vista previa del mapa deja sitio a las filas de debajo, para que la casilla no se salga
   del panel con «Recursos: a medida» y «Victoria: puntuación». La opción va en la partida guardada (`Setup`). Prueba: guion
   `AOEN_PRUEBA=comercio` en `h389 interfaz` (capturas H389-31 y H389-32).
3. **Edificios.** Revisados uno a uno contra las reglas del Age of Empires original (manual y tablas de tecnologías de los
   sitios de aficionados; solo las reglas). Lo que se corrigió: las armas y la armadura de caballería se investigan en el
   **Almacén** (antes en el Cuartel y el Establo), las mejoras de torres y murallas en el **Granero** (antes en la Torre y el
   Centro de gobierno), Ingeniería y Balística en el **Centro de gobierno** (antes en el Taller de asedio); el arquero a caballo
   y el de elefante salen del **Campo de tiro** (antes del Establo) y el hondero del **Cuartel** (como en Rise of Rome); la
   **carne de caza** se entrega también en el Almacén. La IA clasifica como «economía» solo las mejoras de recolección. Prueba:
   `h389 edificios` (lo que entrena, investiga y recoge cada edificio, contra esta tabla).

| Edificio | Original (AoE 1997) | AoEN (v8.5.4.10r2) | Pendiente o diferencia deliberada |
|---|---|---|---|
| Centro urbano | Aldeanos; avanzar de edad; recoge todo | Igual; población +10 | Original: más centros urbanos solo con un Centro de gobierno (en AoEN se construyen sin él) |
| Casa | Población +4 | Población +5 | Diferencia deliberada (equilibrio de AoEN) |
| Granero | Recoge comida (bayas, granjas); investiga murallas y torres (Pequeña, Media, Fortificación; Atalaya, Centinela, Guardia, Ballesta) | Recoge comida (bayas, granjas y caza); investiga Domesticación y Arado, Torre centinela, de guardia y de ballesta, Muralla media y Fortificación | Agricultura: en el original va en el Mercado (Herramientas); aquí el Mercado es del Bronce. La muralla y la torre se construyen sin investigarlas |
| Almacén | Recoge madera, oro, piedra y carne; investiga armas (Herramientas, Metalurgia...), armaduras de infantería, arqueros y caballería y escudos | Recoge madera, oro, piedra y carne; investiga Herramientas, Hachas de bronce, Minería (recolección), Armadura de cuero y de escamas, Armas de bronce y de hierro, Armadura de caballería | Las de recolección van en el Mercado en el original. Faltan los escudos y la tercera armadura y arma |
| Granja | 250 de comida, se agota y se reconstruye; necesita Mercado | 250 de comida para un aldeano; se agota | Pendiente: exigir el Mercado (aquí es del Bronce y la granja de Herramientas) |
| Cuartel | Clubman, hachero, espadachines; mejoras de unidad | Clubman, hachero, espadachín y hondero | Faltan las mejoras de espada (corta, ancha, larga, legión) |
| Campo de tiro | Arqueros, carro arquero, arquero a caballo, arquero de elefante; arco mejorado y compuesto | Igual; Flechas mejoradas y Arcos compuestos | — |
| Establo | Explorador, carro, caballería, elefante de guerra; caballería pesada, catafracta | Explorador, caballería, caballería pesada, catafracta, elefante de guerra | Falta el carro (no arquero) |
| Academia | Hoplita; falange, centurión | Igual | — |
| Taller de asedio | Lanzapiedras (Bronce), catapulta, balista, helépolis | Balista, catapulta, catapulta pesada (Hierro) | Pendiente: taller en el Bronce; falta la helépolis |
| Muelle | Pesca, mercante, transporte, barcos de guerra; recoge pescado; mejoras de barcos; de la Edad de Piedra | Pesca, mercante, transporte y trirreme; recoge el pescado y el oro de las perlas de los barcos; Redes de lino trenzado y Cascos de cedro y buzos de apnea (D494); de Herramientas | Pendiente: otras mejoras de barcos, trirreme de catapultas; los aldeanos no pescan desde la orilla |
| Mercado | Mejoras económicas (madera, minería, agricultura, Rueda, Acuñación); necesario para las granjas y el tributo | Rueda y Astronomía; compra y venta de recursos; tributo (se queda el 20 %); carro mercante | Compra/venta y carro mercante son de AoEN; las de recolección están en Almacén y Granero |
| Templo | Sacerdotes; mejoras religiosas; (las reliquias no existen en el original) | Sacerdotes; Medicina, Fe, Mística, Monoteísmo; guarda reliquias (dan oro) | Faltan Politeísmo, Más allá y Fanatismo |
| Centro de gobierno | Arquitectura, Nobleza, Escritura, Aristocracia, Alquimia, Balística, Ingeniería; permite más centros urbanos | Arquitectura, Ingeniería, Balística, Logística | Faltan Nobleza, Escritura, Aristocracia y Alquimia |
| Torre | Defiende; se mejora en el Granero | Igual | — |
| Muralla | Corta el paso; se mejora en el Granero | Igual | — |
| Maravilla | Victoria si resiste | Igual (10 minutos terminada) | — |

## v8.5.5.3: interfaz y presentación (D394)

- **Cursor propio** según la orden y **aro y rótulo** de lo que hay bajo el ratón (`ui_cursor.c`, `hud_cursor` y
  `hud_rotulo_raton` en `ui_hud.c`). Opciones `cursor_propio` y `nombres_raton` en `aoen.cfg`; `AOEN_CURSOR=0` lo apaga.
- **Menú principal** con rótulo (`gfx_titulo`), **fundido** de 0,25 s entre pantallas y aviso **«Preparando la partida»**.
- **Opciones en pestañas**: Gráficos, Interfaz (tamaño Automático/1x/2x/3x, cursor, rótulo, renderizador 2D), Sonido y
  Teclas (la misma tabla que F1).
- **Fuego** en los edificios por debajo del 40 % (con «Humo, fuego y polvo»).
- **Resolución de dibujo** en pantalla completa (SaguiOS): `escala_dibujo` = 100, 75 o 50 (`AOEN_DIBUJO`); el búfer se
  hace más pequeño y la SDL del sistema lo amplía. Nunca por debajo de 640x480. **«Tamaño real → 768»** (`escala_dibujo` = 768,
  `AOEN_DIBUJO=768`, D530): el alto pasa a 768 y el ancho sigue la relación de aspecto del escritorio (`dibujo_tam` en `escala.c`:
  1920x1080 -> 1365x768, 1920x1200 -> 1229x768, 3440x1440 -> 1835x768); si el escritorio ya es de 768 de alto o menos, no cambia.
  El registro dice `pantalla completa: escritorio WxH, dibujo a alto 768 (wxh)`.
- **GPU**: el renderizador de la SDL (`render2d`) sube el cuadro hecho por la CPU y lo vuelve a leer para presentarlo
  (D288): no gana nada con AoEN y sigue apagado por defecto. Ver D394.
- Escenas nuevas: `AOEN_SCENE=cursores` (todos los cursores ampliados), `AOEN_SCENE=options AOEN_PAG=0..3`; guion
  `AOEN_PRUEBA=cursor`.

## v8.5.5.3: varios núcleos (D393)

AoEN usa un hilo por núcleo (hasta 8; con `--smp` en SaguiOS, los secundarios): el terreno (HD y clásico) y lo que va encima
(entidades, sombras, barras de vida, partículas, día y noche) se dibujan por franjas horizontales, y los jugadores de la máquina
piensan a la vez. El resultado es el mismo que con un hilo, bit a bit: la imagen y la partida (misma semilla, misma suma).

- **Forzar un hilo**: `AOEN_HILOS=1`, `hilos=1` en `aoen.cfg` o `aoen-config --hilos 1` (`hilos=0`, por defecto: tantos
  como núcleos). Con un núcleo no se crea ningún hilo.
- **Medir**: `AOEN_PERFIL=1` con `AOEN_BENCH=N` escribe `[AOEN] perfil: por cuadro (ms): simulación ... ia ... terreno ...
  entidades ... interfaz ... presentar ...`. Partida cargada: `AOEN_SCENE=game AOEN_PLAYERS=8 AOEN_SIZE=4 AOEN_DIF=2
  AOEN_ESPECTADOR=1 AOEN_REVEAL=1 AOEN_FFWD=600` (la máquina lleva también al jugador 1, así nadie pierde enseguida).
- **Determinismo**: `AOEN_SIM=segundos` simula sin dibujo y escribe `[AOEN] sim t=... suma=...` cada minuto;
  `AOEN_IA_ORDEN=inverso`; `AOEN_PASO_FIJO=1`, `AOEN_TIEMPO_ANIM=s` y `AOEN_SUMA_CUADRO=N` para comparar cuadros.
- **Texturas HD sintéticas** para probar sin las del mantenedor: `python3 tools/aoen_texturas_sintetico.py CARPETA` y
  `AOEN_TEX=CARPETA`.

Medidas (KVM, 1024x768 a pantalla completa, DRS y texturas sintéticos, partida de 8 jugadores de la máquina adelantada 10
minutos, `--smp`; `tests/h398_aoen_multinucleo.py bench`), en fps; el detalle, en D393 (`docs/decisoes.md`):

| | 1 CPU | 2 CPU | 4 CPU |
|---|---|---|---|
| Terreno HD, antes / ahora | 107 / 131 | 124 / 224 | 120 / 260 |
| Clásico con efectos, antes / ahora | 201 / 283 | 206 / 359 | 201 / 323 |

## v8.5.5.3: islas que terminan y diplomacia con la máquina (D415)

**Qué fallaba en las islas.** El generador de «islas» casi nunca deja a los jugadores en islas de verdad: de 25 mapas de
100x100, un tercio dejaba a los dos jugadores separados por agua **o por bosque** (los árboles bloquean a las unidades; el
arnés lo cuenta con `tile_walk`, línea `mapa separadas=1`). Eso rompía a la IA de cuatro maneras:
1. Con rivales en la misma masa de tierra, los soldados esperaban un transporte en la reunión para siempre (la regla «en las
   islas, esperan el transporte» valía aunque se pudiera ir andando).
2. Los transportes iban al agua más cercana al objetivo **en línea recta**, que a menudo era una ensenada cerrada junto a casa:
   desembarcaban en su propia isla y volvían andando (`desembarcan 5 unidades (jugador 0, en 72,16)` una y otra vez).
3. Un uno o dos infiltrados (un transporte rival con 1 soldado) hacían que el ejército entero «defendiera» y deshiciera la
   reunión y la invasión, indefinidamente.
4. Con la población llena de tropa de tierra no cabía el segundo transporte; y los peces del generador cerraban a veces
   el único canal de una ensenada, con toda la flota del jugador dentro.

**Qué hace ahora la IA** (`ia.c`):
- **Zonas por las que se anda** (`terr`, al empezar la partida: tierra sin edificios ni recursos, 4 vecinos) y **masas de agua**
  (`marc`). Un rival está «por mar» si su edificio conocido está en otra zona; las islas a las que no se llega por mar desde el
  agua del muelle no son objetivo (`isla_alcanzable`). Con todos los rivales en la misma zona no se hacen transportes ni flota
  de más y el ejército marcha por tierra.
- **Plan de desembarco** (`sitio_orilla`): la orilla de la isla del objetivo más cercana a él, alcanzable desde el agua del muelle
  (casilla de agua y casilla de tierra pegadas), lejos de las torres que conoce. La flota navega a esa agua y los transportes
  bajan a la tropa allí; lo desembarcado va directo al objetivo (grupo en la isla enemiga) y los refuerzos esperan en casa el
  siguiente viaje. Antes de zarpar hay **flota de guerra** para dominar el agua (rivales vistos + 1, hasta 4; la fácil no la
  exige; si en 150 s no la hay, salen igualmente). Se reservan plazas de población para los transportes que faltan.
- **Recoger varados** (`rescatar`): una unidad militar o un sacerdote ocioso en otra zona que la de la base (desembarcado que no
  sigue el ataque, dejado en un islote) lo recoge un transporte libre (un rescate a la vez, 4 minutos como máximo) y lo lleva al
  muelle; si no se llega, se aparta 10 minutos a esa unidad.
- **Infiltrados**: con 1-3 soldados rivales dentro de la base y menos del 35 % de la fuerza del ejército, solo defienden los de
  casa; la reunión y la invasión siguen.
- **Los peces no cierran canales** (`game.c`, generador): no se pone un pez en una casilla de agua con tierra a los dos lados.
  El resto del mapa y los recursos salen igual (el generador consume los mismos números aleatorios).

**Regla de victoria por conquista sin bloqueos** (`reglas_caida` en `game.c`). Un jugador **sin ningún edificio** (las murallas no
cuentan) cae: **enseguida** si solo le quedan barcos de pesca, mercantes o transportes (ni luchan ni construyen), y **a los 180
s** si le quedan unidades (un aldeano escondido, tropa en un islote): es lo que tardaría en levantar otro edificio. Al caer, el
resto de sus unidades se rinden. Con un edificio en pie el contador vuelve a cero; el humano sin edificios ve el aviso
«¡Sin edificios! Levanta uno en 3 minutos o perderás». Se aplica a todas las partidas (no solo islas) y a todos los modos de
victoria; `W.pl[p].alive` y el final los decide el mismo `check_victory`.

**Diplomacia con el humano** (F3; `ia_responde`, `ia_pide`, `ia_tributo`, `ia_traicion` y `proponer_al_humano` en `ia.c`; el chat en
`game.c`/`ui_hud.c`):
- *Personalidad* (fija por jugador y semilla: belicosa, equilibrada o pacífica) y *dificultad* (fácil +0,6, normal 0, difícil
  -0,5, muy difícil -0,8) dan una puntuación base; se suma la *fuerza relativa* de quien pide (de -1,5 a +1,5, doble de la razón
  menos uno), +1,5 si hay un *enemigo común* (un tercero vivo, enemigo de los dos y no más débil que ella), hasta +2,5 por los
  *tributos recibidos* (1 por cada 200 llegados) y se resta 0,7 por cada *traición* recordada (hasta 2) y 4 durante los 15
  minutos siguientes a una. La paz (enemigo a neutral) necesita 0,4 y la alianza 2,0 y venir de la paz; en difícil y muy
  difícil, además, un enemigo común y algún tributo.
- *Responde en el chat* (avisos arriba a la izquierda): «Eres fuerte: acepto la paz», «Tus regalos cuentan: acepto la alianza»,
  «Eres demasiado débil para pedirme la paz», «Todavía no me fío: envíame un tributo», «Me traicionaste hace poco: no me fío
  de ti», «Primero hagamos las paces»...
- *Traición*: romper una paz o una alianza con la máquina la anota; responde «¡Traidor! No olvidaré esto», no acepta nada ni da
  tributo en 15 minutos y después sigue desconfiando.
- *Tributos y peticiones*: enviar tributo a la máquina suma a su confianza («Gracias por el tributo: lo recordaré»). El botón
  **Modo: pedir** de F3 le pide un tributo: lo envía (con el mismo 20 % del mercado) si es aliada, o neutral y le has enviado tributo,
  y le sobra (300, o 600 si es belicosa, por encima de lo pedido); no lo envía a un enemigo ni a quien la traicionó.
- *La máquina propone* (normal y más, pasados 5 minutos, cada 4 minutos por jugador): la paz si es más débil (menos del 70 %),
  si hay un enemigo común o si es pacífica y no es mucho más fuerte; la alianza si hay un enemigo común (y no es belicosa) o le
  has enviado 200 en tributos; y te pide un recurso que le falta si a ti te sobra. La propuesta sale en la fila del jugador en
  F3 con «Aceptar» y «Rechazar» (caduca a los 90 s). Si la traicionaste, no propone nada y te lo recuerda cada 5 minutos.
- Entre máquinas la diplomacia sigue como antes (`cmd_diplomacy`, la más fuerte acepta).
- AoEN no tiene tablas de traducción: los textos van en castellano como el resto de la interfaz, así que no hay nada que
  traducir.

**Medidas** (arnés de IA contra IA, 100x100, 2 jugadores, 60 minutos de juego como máximo; mapas de islas con los jugadores
separados): difícil contra fácil, **antes** (sin cambios, 10 semillas separadas): 6 terminan, 5 por conquista, el resto no
termina en una hora o gana por Maravilla tras 50 minutos; con solo la IA nueva y el generador viejo, 7 de 10 (5 por
conquista); **ahora**, con la IA y el generador nuevos (15 semillas separadas): **14 de 15 terminan por conquista**, de 12 a
27 minutos de juego (media 20), y la que falta (semilla 4) deja a un rival con un almacén y dos aldeanos en una isla que
la flota no llega a ver. Normal contra normal en 6 semillas: antes 0 terminaban, ahora 3 (las otras 3 siguen parejas a
los 60 minutos). Sin unidades en terreno ajeno en ningún caso, y la misma semilla da las mismas sumas del mundo.

**Pruebas** (`tests/h415_aoen_islas_diplomacia.py`; arnés `tests/aoen_ia.c`): `islas` (semillas con jugadores separados),
`caida` (`AOEN_IA_CAIDA=1|2|3`), `diplomacia` (`AOEN_IA_DIPLO=1`, guion del humano contra dos jugadores de la máquina),
`fuentes` y, aparte, `compat` (h389 ia/reglas/terreno y h398 pc/determinismo-pc). Variables nuevas del arnés:
`AOEN_IA_MAPA=1` (dibuja el mapa), `AOEN_IA_VOLCAR=segundos` (vuelca entidades a esa hora) y la línea `mapa separadas=N`.

## v8.5.5.2: el audio no depende de los FPS (D431)

**Antes.** (Desde el 2026-11-22 la SDL 2 del sistema ya tiene hilo de audio, D393; AoEN sigue con el suyo, que abre la tarjeta
directamente y no pasa por la SDL.) En el PC la SDL ya llamaba a la mezcla desde su hilo de audio (búfer de 1024 cuadros, 23 ms), pero en SaguiOS la
SDL no tenía hilo de audio: `sdl2_sagui.c` ejecuta la llamada de vuelta desde el hilo principal, en `SDL_PollEvent`,
`SDL_RenderPresent` y `SDL_Delay`, y solo mientras queden menos de 120 ms por tocar en el flujo del sistema. Con los cuadros
rápidos da igual; con un cuadro de más de ~100 ms la tarjeta se queda sin datos (cortes y silencios) y los efectos
disparados en un cuadro lento sonaban juntos o tarde. La música ya avanzaba por muestras mezcladas (reloj de audio), no por
cuadros; las simulaciones y animaciones no tocaban el audio, salvo el temporizador del ambiente (tiempo de simulación, con
`dt` limitado a 0,1 s) y los cerrojos `SDL_LockAudioDevice` que el hilo del juego tomaba al disparar un efecto o cambiar de pista.

**Ahora.**
- `mezcla.c/.h` (sin SDL): voces y cola de eventos de un productor (el juego) y un consumidor (el audio) sin cerrojos; el
  hilo de audio vacía la cola al empezar cada bloque. Los efectos suenan a su velocidad aunque el juego vaya a 3 fps; si la
  cola se llena (256 eventos) o no hay voz libre (24), el efecto nuevo se descarta, nunca bloquea.
- En SaguiOS, `audio.c` abre la tarjeta (`audio_abrir`) y un hilo propio (`SDL_CreateThread`) mezcla bloques de 1024 cuadros
  siempre que haya menos de lo que toca por tocar: la latencia del mezclador del kernel + 60 ms (100 ms con el dibujo por GPU), como mínimo 150 ms (D436; el
  flujo del kernel guarda 8192 cuadros, ~186 ms). Sin tarjeta, el mismo hilo
  mezcla y tira al ritmo del reloj. En el PC sigue la llamada de vuelta de la SDL, ahora con un búfer de 4096 cuadros (~93 ms).
- La música cambia de pista por un buzón sin cerrojos (`music.c`): el juego deja la pista, el audio la toma al empezar el
  bloque y devuelve la vieja por otro buzón para que la libere el hilo del juego (el de audio no llama a `free`).
  La pausa y las cargas del juego no paran el audio: la música sigue y los efectos terminan; no se repite ningún trozo.
- El ambiente cuenta tiempo real (`SDL_GetTicks`), no el de la simulación.

**Variables de prueba.** `AOEN_FPS_LENTO=MS` mete una espera de MS ms en cada cuadro (con `AOEN_FPS_OCUPADO=1`, un bucle que gasta
CPU en vez de dormir); `AOEN_AUDIO_WAV=ruta` graba lo que mezcla el hilo de audio (`AOEN_AUDIO_SEG`, 60 s por defecto) y al salir
escribe en el registro `[AOEN] audio: CUADROS cuadros en N bloques, E efectos, P perdidos, hueco máximo H ms, sin datos V veces`
(el hueco es el mayor tiempo entre dos mezclas; «sin datos», las veces que el flujo de AoEN se quedó vacío y el kernel metió
silencio, solo en SaguiOS), seguida de `[AOEN] audio: kernel: latencia L ms, C cortes de la tarjeta; por delante D ms; alta
prioridad sí/no` (y cada 10 s, si algo cambió, `[AOEN] audio: hasta ahora ...`).
`AOEN_SCENE=audio` es una escena sin partida (datos sintéticos): música de `AOEN_MUSIC` (el MIDI «open»), una alarma generada
por segundo y una parada de 400 ms a mitad. Prueba: `python3 tests/h431_aoen_audio.py [mezcla juego saguios gpu fuentes]`; `saguios` arranca la escena dentro de QEMU con la tarjeta HDA y el audio a un .wav (1 CPU sin freno, 1 CPU y 4 CPU con cuadros de 150 ms): «sin datos» 0, hueco máximo 40-100 ms, el .wav de un solo trozo y AoEN sale con código 0.

## v8.5.5.2r2: dibujo por la GPU, opcional (D436)

Pedido del mantenedor (2026-11-20, urgente el 2026-11-21): que AoEN pueda usar la GPU, **como opción**. El dibujo por la
CPU (varios núcleos, D393) sigue de serie.

- **Fase 1 (D432, v8.5.5.2, sirve a todos los juegos SDL):** presentar a pantalla completa sin volver a la RAM. Con
  `AOEN_RENDER=1` (o `render2d = 1`), el 3D encendido y a pantalla completa, AoEN sube su cuadro a una textura y la GPU lo
  lleva a la pantalla. En el Amilo no ganaba casi nada (14,8 fps contra 14,3): el cuadro lo seguía dibujando la CPU.
- **Fase 2 (D436, v8.5.5.2r2): la partida entera se dibuja por la GPU.** Opciones > Gráficos, «Dibujo por GPU (tarjetas con
  3D)», o `AOEN_GPU=1` (`dibujo_gpu = 1` en `aoen.cfg`). En SaguiOS hace falta el 3D encendido (`gpu3d encender` o una imagen
  con `--gpu3d=radeon`) y la **pantalla completa** (en ventana el cuadro volvería a la RAM: sigue por la CPU). Pide él solo el
  renderizador acelerado de la SDL; los menús siguen por la CPU (y se presentan como en la fase 1).
  - **Terreno HD**: malla de triángulos con las texturas HD y la luz de la niebla en los vértices; las celdas iguales se juntan
    por filas (cada triángulo cuenta en esta GPU). **Losetas** (terreno clásico): un rombo por casilla.
  - **Sprites** (unidades, edificios, árboles, recursos, proyectiles, fuego): atlas de 1024x1024 (hasta 12 páginas) con el color
    de jugador ya puesto en los que lo llevan, y una página de paso de 512x512 para los nuevos. Sombras, selección, barras de
    vida, partículas y día y noche, en el mismo orden que la CPU.
  - **Interfaz y minimapa**: los pinta la CPU en una capa transparente que se sube por franjas, solo cuando cambian.
  - **Vuelta a la CPU** con aviso («Dibujo por GPU desactivado: sigue por la CPU») si no hay 3D o el renderizador deja la GPU.
  - Diferencias con la CPU (`AOEN_COMPARAR=1` las mide): costa algo más suave, la onda del agua mueve toda el agua a la vez, y
    en el terreno clásico no hay transiciones ni agua animada. El modo «AoE original» no cambia.
  - Para medir: `AOEN_PERFIL=1 AOEN_BENCH=N` añade `(gpu: triángulos ... capa ... mostrar ...)` y `[AOEN] GPU por cuadro: N
    triángulos en L lotes, K KB subidos ...`; `AOEN_GPU_QUITAR=1|2|4` (sin terreno, sin lo de encima, sin la capa),
    `AOEN_GPU_PAGINAS=N`, `AOEN_GPU_TRAMO=N`; en el PC, `AOEN_GPU_FORZAR=1` acepta el renderizador por software (pruebas).

**Medido en el Amilo** (Radeon X1400, Core Duo T2400, 1024x768, terreno HD sin efectos, datos reales; detalle en D436):

| | CPU | GPU fase 1 | GPU fase 2 |
| --- | --- | --- | --- |
| Banco (cámara en vaivén) | 14,3 fps | 14,8 fps | 25-29 fps |
| Partida (cámara quieta) | 12-13 fps | 14 fps | 25-30 fps |

**HUD de rendimiento** (D436): **Ctrl+F** o Opciones > Gráficos («HUD de rendimiento»), apagado de serie (`hud_rendimiento`,
`AOEN_HUD=1`). Arriba a la izquierda, semitransparente: fps (actual y media) y ms por cuadro; CPU total, por núcleo y MHz; RAM
usada y libre del sistema y la de AoEN; GPU (cuadros y miles de triángulos por segundo del 3D, y cuánto espera AoEN a la GPU),
VRAM de la tarjeta y de la zona 3D; dibujo por GPU o CPU y presentación por la GPU (D432) o no; temperaturas de CPU y GPU; el
audio (alta prioridad, veces sin datos, hueco máximo, latencia y cortes del mezclador del kernel). Se
actualiza dos veces por segundo; lo que la máquina no tiene sale como «—».

**Sonido con el dibujo por GPU** (D436, 2026-11-21): petardeaba en el Amilo. Causas: tres lecturas del cuadro por la CPU al
empezar (~255 ms cada una sin interrupciones: la tarjeta adelantaba al mezclador del kernel y este subía su latencia a 160 ms)
y el adelanto fijo de 150 ms de AoEN, que desde entonces dejaba su flujo vacío en cada tic. Ahora el adelanto sigue a la
latencia del kernel, las esperas de la GPU ceden la CPU (`gpu3d_respirar`), la cola llena del R5xx solo espera sitio, y hay
**«Alta prioridad de audio»** en Opciones > Sonido (`audio_prioridad` en aoen.cfg: 1 sí, 0 no; sin tocarla, encendida con el
dibujo por GPU; `AOEN_AUDIO_PRIO=0/1`): el kernel deja pasar delante al hilo de audio mientras gaste poco (`PLAN_AUDIO`).
`SDL_SAGUI_GPU_TIEMPOS=1` escribe cada 5 s cuánto dura cada llamada al 3D (la más larga y cuántas pasan de 20 y de 80 ms).

## v8.5.7: Castillo, Pólvora, Torre de bombardeo y Galeón cañonero (D495)

Cuatro piezas de la Edad del Hierro, con arte libre propio (CC0) y, si el usuario los tiene, los gráficos de Age of Empires II.

| Pieza | Dónde | Coste | Qué hace |
|---|---|---|---|
| **Castillo** | aldeanos (Edad del Hierro) | 650 piedra, 120 s de obra, 2400 PV, 4x4 | dispara **tres flechas a la vez** a enemigos distintos (alcance 10, daño 9, cada 1,5 s; las mejoras de torres suben daño, alcance y cadencia); investiga **Pólvora** |
| **Pólvora** | Castillo (Hierro) | 400 comida + 300 oro, 60 s | desbloquea la Torre de bombardeo y el Galeón cañonero |
| **Torre de bombardeo** | aldeanos (Hierro, **requiere Pólvora**) | 50 madera + 100 oro + 150 piedra, 50 s, 450 PV, 2x2 | **bala de cañón** cada 4 s: alcance 3 a 11 (**alcance mínimo 3**: no daña lo que tiene pegado), daño 28 a unidades, **70 a edificios**, **x1,5 a barcos**, explosión pequeña (radio 1, mitad de daño; respeta «fuego amigo»); prefiere barcos, luego unidades y luego edificios; la Balística sube un 25 % |
| **Galeón cañonero** | Muelle (Hierro, **requiere Pólvora**) | 150 madera + 150 oro, 50 s, 230 PV | alcance 9, daño 22 (55 a edificios, x1,5 a barcos), cada 3 s, explosión de radio 0,9: el barco más fuerte del mar |

- **Número de tipos, tecnologías y partidas guardadas (fusión con D494 y D530, formato 9).** `E_CASTLE` y `E_BOMBARD` van tras `E_WONDER`, `E_GALLEON` tras `E_TRADECART` y
  `E_PEARL` (D494) sigue al final, tras `E_RELIC`. Tecnologías: `T_LOGISTICS` (26), `T_FISH_NETS` (27), `T_FISH_HULLS` (28), `T_GUNPOWDER` (29); `T_COUNT` = 30, y la
  máscara de `techs` (32 bits) tiene sitio para dos más. El **formato de partida es el 9** (`SAVE_VERSION`, `save.c`): 12 jugadores (`MAX_PLAYERS`) y este orden de tipos y
  tecnologías, un solo formato para las tres líneas de trabajo (D494, D495, D530). **Las partidas guardadas anteriores (formatos 4 a 8, de 8 jugadores) se rechazan**: el
  mantenedor decidió no mantener la compatibilidad, así que no hay tabla de conversión (`tipo_antiguo` y la corrección de bits del formato 7 se quitaron). Si otra rama añade tipos
  o tecnologías, basta con subir `SAVE_VERSION`.
- **Proyectil** (`shots` de tipo 4): bola de hierro en arco bajo con estela de humo, fogonazo en la boca (solo primitivas de relleno, igual por
  CPU y GPU) y la explosión de las piedras de catapulta. El disparo suena a **cañonazo generado** (`cannon_sound` en `audio.c`: golpe grave que
  baja de tono más ruido de pólvora), sin muestras de terceros.
- **IA** (`ia.c`): construye el **Castillo** en el Hierro (normal y difícil) cuando tiene 18 aldeanos y 650 de piedra (ahorra piedra para él y le
  manda 5 u 8 aldeanos a la obra), investiga **Pólvora** con las demás mejoras, levanta **torres de bombardeo** (normal 1, difícil 3; la primera junto al
  muelle si lo hay, las demás hacia el centro del mapa) y, con Pólvora, **galeones** en lugar de trirremes (cuentan como barcos de guerra en toda la
  lógica de flota). Rodea los castillos y los cañones rivales como las torres.
- **Interfaz:** botones de construcción con ayuda de coste, tamaño, PV y efecto; el que falta (Pólvora) sale en rojo («Necesitas la mejora Pólvora (en el
  Castillo)»); el Castillo lista Pólvora al seleccionarlo; el galeón sale entre las órdenes del Muelle con su aviso. Iconos: el propio dibujo.
- **Árbol:** Edad del Hierro -> Castillo -> Pólvora -> (Torre de bombardeo, Galeón cañonero).

### Gráficos libres (`arte.c`, `userland/juegos/aoen/arte/`)

| Pieza | Origen (OpenGameArt) | Autor | Licencia |
|---|---|---|---|
| Castillo | «Western-European Castle (Isometric 2.5D)» | feudalwars | **CC0** |
| Torre de bombardeo | «Medieval Wooden Guard Tower (Isometric 2.5D)» + cañón y estandarte dibujados por código | feudalwars | **CC0** |
| Galeón cañonero | «Pirate Ships - 3 Types with Multiple Angle Renders» (barco grande con cañones, 8 ángulos) | City Building Game Art (CityBuildingKit.com) | **CC0** |

Los PNG convertidos están en git (CC0, 215 KB) y van **dentro del ejecutable** (`.incbin`); `tools/aoen_arte_libre.sh` los rehace desde las descargas
con sumas SHA-256 fijas (`tools/aoen_arte_reducir.c` reduce, `tools/aoen_arte_libre.py` compone). **Paleta y escala de AoEN:** el castillo mide 4x4
casillas (252 px) y el cañón 2x2; al arrancar, `arte_iniciar` convierte cada píxel a la **paleta del juego** (la del original que haya cargado, `fb.pal`),
así que sombras de la niebla, GPU y recortes funcionan como con cualquier otro sprite. **Color del jugador:** estandartes dibujados en las torres del
castillo y en la de bombardeo, y las velas del galeón, con la convención «alfa 254 = color del jugador» que `arte.c` pasa a la rampa del jugador. Al morir,
el galeón se hunde. Las sombras proyectadas del dibujo original se quitan (el juego pinta las suyas).

### Camino privado: gráficos de Age of Empires II (opcional)

Si el usuario tiene **Age of Empires II + The Conquerors**, AoEN dibuja las tres piezas con sus sprites originales. **Nada de AoE II va a git, a las imágenes
públicas, a recortes ni a capturas versionadas**: solo se lee en tiempo de ejecución desde los datos del usuario y se convierte en memoria.
- **Dónde:** `AOEN_AOE2=<carpeta con graphics.drs e interfac.drs>` (`-` lo apaga) o `/jogos/AOE2/Data`. `tools/copiar_jogos.sh` copia `graphics.drs` e
  `interfac.drs` de `input_share/Age of Empires II/Data` (o `games/AOE2/Data`) a `/jogos/AOE2/Data` **solo en las imágenes privadas** (unos 140 MB: hace falta
  `JOGOS_MB` grande; `PRIV_JOGOS_MB` ya es 2048). No se copian sonidos, campañas ni vídeos: los sonidos de AoE II no se usan (el cañonazo es generado).
- **Ids** (`graphics.drs`): castillo 302, torre de bombardeo 2549, casco del galeón cañonero 4244 y sus velas 4245 (se componen en un solo sprite de 9 cuadros
  de 16 direcciones, como el casco de los trirremes del AoE I). Se reconocieron mirando los SLP de The Conquerors; si otra edición los numera distinto, el
  arte libre sigue valiendo (`arte=aoe2 parcial` en el registro dice cuántos se cargaron).
- **Conversión:** `slp_load2` decodifica el SLP de AoE II (sus órdenes de contorno 0x4E-0x7E no llevan colores: se saltan); cada cuadro se **reduce a 2/3**
  (la casilla de AoE II es de 96x48 y la de AoEN, de 64x32; el castillo queda en 253 px = 4 casillas), sus colores pasan a la **paleta de AoEN** y los píxeles
  del color del jugador de AoE II (rampa de 8 tonos, índices 16 x (jugador+1) + 0..7) pasan a la rampa de 16 tonos de AoEN.
- **Prueba** (solo en local; se salta sola sin los datos): `python3 tests/h389_aoen.py canon-aoe2`.

### Pruebas (D495)

`python3 tests/h495_castillo.py` (o `tests/h389_aoen.py canon canon-aoe2`): arnés del PC (`tests/aoen_ia.c`, `AOEN_IA_CANON=reglas|tiro|castillo|naval|guardar`):
costes y requisitos (sin Pólvora no hay torre ni galeón y no se gasta nada), proyectil, alcance mínimo, 70 de daño a edificios, alcance máximo, obras que no
disparan, tres flechas del castillo, galeón que hunde un trirreme, guardar y cargar (y el rechazo de las partidas de formatos anteriores),
la IA (`AOEN_IA_CANON_IA`: castillo, Pólvora, torres y galeones en 25 min) y el arte (`AOEN_IA_ARTE`); en SaguiOS con DRS sintéticos, la escena
`AOEN_ESCENA=canon` (captura `H389-40-canon`: arte libre y terreno sintético, sin datos originales). `h389 edificios` incluye ya el Castillo, la Pólvora y el galeón.

## Plan: gráficos propios de las unidades (solo documentado)

Decisión del mantenedor (2026-11-19): **sin trabajo previsto** en la 8.5.5.3; aquí solo el plan y el alcance.

- **Qué**: sustituir los gráficos de unidades «prestados» (los que se ven con los DRS del juego original del
  mantenedor) por gráficos propios o con licencia libre, para que AoEN se pueda jugar y publicar entero sin datos ajenos.
- **Alcance**: todas las unidades y sus animaciones (andar, atacar, morir; 8 direcciones), con la paleta y el tamaño de
  sprite que ya usa el motor; los edificios y el terreno ya tienen sustituto sintético (`tools/aoen_drs_sintetico.py`,
  `tools/aoen_texturas_sintetico.py`) y servirían de base.
- **Cómo** (cuando se haga): generados por código o dibujados, con licencia compatible con la GPL v3 (CC0/CC-BY o
  propios), anotados en `docs/terceros.md`; el motor no cambia (mismo formato de DRS).
- **Pruebas**: las de `h389` con los gráficos nuevos en vez de los sintéticos.

## Mapeo de gráficos de unidades (D442)

`render.c` (`unit_art_ids`, `unit_art_sup`) asocia cada unidad con sus SLP de GRAPHICS.DRS (quieta, andar, atacar, morir, cuerpo) y
`ui_comun.c` (`icono_unidad`) con su icono de INTERFAC.DRS 50730. Referencia: el `EMPIRES.DAT` del original. Los barcos se dibujan
como en el juego: casco + capas (`over`: vela 583 en el transporte; remos 694 y vela 584 en el trirreme); la pesca usa 697 al pescar.
Corregidos: barco de pesca (473; antes el casco del transporte), transporte (647+vela; antes 640), mercante (639; antes 648),
trirreme (con remos y vela), arquero (muerte/cuerpo), arquero en carro (andar 650), explorador (era el del arquero a caballo),
arquero a caballo (era el de caballería), espadachín corto, hoplita, falange, centurión, balista, catapultas, elefantes (andar,
muerte y cuerpo) y los iconos de barcos, elefantes, balista, caballo y carro mercante. Herramienta para comprobarlo con datos
reales: `python3 tools/aoen_hoja_sprites.py DATOS salida.png` (la salida va a un directorio privado, nunca a git).

## Proyectiles, daño en área y fe del sacerdote (D443)

La catapulta lanza una piedra (SLP 360; la pesada, de fuego, 461) en arco y deja el impacto del original (409); la balista, su virote
(242); los arqueros, la flecha de siempre. El daño en área (catapulta 1,3 y pesada 1,8 casillas, mitad de daño) solo alcanza a los
enemigos; `fuego_amigo` (`AOEN_FUEGO_AMIGO=1`) hace como el original y daña también a lo propio. El sacerdote necesita 10 s (5 con
Monoteísmo) tras cada conversión; una barra azul bajo su vida (seleccionado) enseña la recarga. `python3 tests/aoen_area.py`.
Revisión de gráficos con datos reales: `AOEN_SCENE=game AOEN_ESCENA=sprites AOEN_ESC_MODO=quieto|andar|atacar|morir|piedra
AOEN_VISTA=dx,dy AOEN_ZOOM=z AOEN_SHOT=...` (capturas privadas, nunca a git).

## Pruebas

`python3 tests/h389_aoen.py [generador licencia sin-datos con-datos efectos funciones ia interfaz presentacion reglas terreno edificios]` y, aparte, `bench`.
Varios núcleos: `python3 tests/h398_aoen_multinucleo.py [pc determinismo-pc tcc saguios]` y, aparte, `bench` (mejor con
`SAGUI_KVM=1`; `H398_CPUS="1,2,4"`).
Audio independiente de los FPS: `python3 tests/h431_aoen_audio.py [mezcla juego fuentes]`.
Dibujo por la GPU y HUD (D436): `python3 tests/h436_aoen_gpu.py [unidad fuentes std simulado]` y, aparte, `bench`.
Mapeo de gráficos: `python3 tests/aoen_sprites.py`; área y fe: `python3 tests/aoen_area.py`. Usan DRS sintéticos de
`tools/aoen_drs_sintetico.py`; nunca los reales.

- **Fuego amigo y carro mercante (D447, v8.5.5.2r2):** casilla «Fuego amigo» en la configuración (apagada de serie; se guarda con la
  partida, formato 6; las de formato 5 cargan con ella apagada) y carro mercante con carga y banda dorada sobre el gráfico del carro arquero.

## v8.5.5.3: multijugador en red local (D461)

**Qué es.** «Multijugador (red local)» en el menú principal: un anfitrión crea la sala, los demás la encuentran por difusión UDP (o
escriben su IP), cada uno elige civilización, color y equipo, el anfitrión añade plazas de la máquina, elige mapa y reglas (también el
fuego amigo) y empieza. Hasta 12 jugadores entre personas y máquina (D530). Todos simulan el mismo mundo (**lockstep**): solo viajan las
órdenes. Detalle del protocolo, de lo que rompía el determinismo y de las decisiones: D461 en `docs/decisoes.md`.

**Archivos:** `ordenes.c/.h` (cola de órdenes, formato de red, aplicación), `red.c/.h` (canal fiable sobre UDP, sala, lockstep,
suma de sincronía, volcado), `ui_red.c` (pantallas), `tests/aoen_red.c` (arnés del PC sin ventana), `tests/h461_aoen_multijugador.py`.

**Cómo se juega en dos máquinas** (la misma versión de AoEN y los mismos datos DRS en las dos; si son distintos el juego va igual,
porque la partida no usa los gráficos, pero conviene que sean los mismos):
1. En una: Multijugador > *Crear sala*. En la otra: Multijugador > la sala aparece sola (si no, IP del anfitrión > *Unirse por IP*; el
   puerto es el UDP 47811).
2. En la sala, cada uno elige lo suyo y pulsa *Estoy listo*; el anfitrión puede añadir plazas de la máquina (tipo «Máquina» y su
   dificultad), cerrar las que sobren, echar a alguien y cambiar el mapa. *Empezar partida* cuando todos estén listos.
3. En la partida: **Pausa** o F6 pausa a todos, **+** y **-** cambian la velocidad de todos, **Intro** abre el chat, **Menú** no detiene
   la partida. Si alguien se va o deja de contestar 10 s, su civilización pasa a la máquina y el resto sigue. Si se pierde al anfitrión,
   los demás siguen solos contra la máquina. Guardar y cargar no están disponibles en red.

**Variables de prueba:** `AOEN_RED_PERDIDA=%`, `AOEN_RED_RETARDO=ms`, `AOEN_RED_JITTER=ms` (en cada envío), `AOEN_RED_PUERTO` (el de la sala),
`AOEN_RED_MIPUERTO`, `AOEN_RED_BUSCAR=IP[:puerto],...` (búsqueda sin difusión), `AOEN_RED_RAPIDO=1` (sin esperar el reloj entre turnos),
`AOEN_RED_TIMEOUT=ms`, `AOEN_RED_FIJO=1` (el turno no se adapta a la latencia), `AOEN_RED_FALLA=turno` y `AOEN_RED_FALLA_JUG=n` (provoca una
desincronización en ese jugador), `AOEN_RED_VOLCADO=carpeta` (dónde se escriben los `desinc-j*-t*.txt`), `AOEN_RED_AUTO=anf,turnos[,ias]` y
`AOEN_RED_AUTO=cli,turnos` (guion que pasa por las pantallas de verdad).

**Pruebas** (`python3 tests/h461_aoen_multijugador.py [pc] [fuentes] [qemu]`):
- *PC* (`aoen_red.c`: varias copias del motor sin ventana por UDP en 127.0.0.1, con órdenes al azar por los `cmd_*` normales): 2 personas
  + 1 máquina y 3 personas + 2 máquinas (150 turnos, **misma suma en cada turno**; un cliente con `AOEN_HILOS=1`), con pérdida del 10 %
  y retardo de 25 ms (+-15) en cada sentido, un jugador que se va (su civilización acaba en la máquina y los que quedan siguen con la misma suma),
  una desincronización provocada (detectada en el turno exacto, grupo de jugadores señalado y volcados escritos), pausa común, velocidad
  común, búsqueda por difusión, chat, el anfitrión que desaparece y fuego amigo.
- *QEMU*: dos SaguiOS unidos por sockets UDP de QEMU; uno crea la sala por las pantallas, el otro la encuentra por difusión, entran, juegan
  con órdenes guionadas y acaban con la misma suma.

**Pendiente:** retomar tras un corte breve, espectadores, guardar y cargar en red, SaguiOS contra el PC (medido: misma evolución pero sumas
distintas por los bits de los float de la x87 frente a SSE; ver D461), probarlo en dos portátiles reales.

## Banco de perlas y mejoras del Muelle (D494, v8.5.7)

- **Banco de perlas** (recurso marino, oro): 10 000 de oro por banco. Solo lo recogen los **barcos de pesca**, a un **80 %** de la velocidad con que pescan
  (`tasa_recoleccion()` en `game.c`: 0,64 por segundo sin mejoras, contra 0,8 de los peces). **Cuatro barcos a la vez como mucho** por banco: el quinto
  busca otro banco a menos de 18 casillas con sitio o espera junto a él. Se entrega en el Muelle. La carga del barco es comida o oro: al cambiar de recurso se
  pierde. Al vaciarse, el banco desaparece como un pez. Gráfico propio (ostras con perla y destellos, `perla_banco_dibujar()` en `render.c`); la ficha enseña el
  icono de oro, «Banco de perlas» y el oro que queda.
- **Generador** (islas, continentes y costa, cuando el muelle tiene mar): 2 bancos por jugador (3 desde 200x200), el primero a unas 24 casillas del inicio y el
  segundo a unas 34, en mar abierto y en la masa de agua del muelle del jugador; los mapas sin agua no los llevan. **Con hasta 12 jugadores (D530)** se reparten por vueltas
  (el banco cercano de todos y luego el lejano) y la distancia mínima a los inicios se adapta a lo juntos que estén (entre 14 y 20 casillas), de modo que con 100x100 y 12 inicios
  todos tienen mar y casi todos sus dos bancos.
- **Mejoras del Muelle** (se suman; valen para peces y perlas): **Redes de lino trenzado** (Bronce, 150 de comida y 100 de madera, 40 s): recogida +20 % y
  velocidad +10 %; **Cascos de cedro y buzos de apnea** (Hierro, 250 de comida, 150 de madera y 100 de oro, 50 s, requiere las Redes): recogida +25 % y
  velocidad +15 %. Iconos propios en el botón y en el aviso de mejora terminada.
- **La máquina** manda a los pesqueros a las perlas cuando le falta oro (menos de 250) y vuelve a los peces si le sobra (1000) y falta comida; investiga las dos
  mejoras si tiene al menos un barco de pesca.
- **Guardado:** formato 9 (sección del Castillo); las partidas de formatos anteriores, de 8 jugadores, no cargan.
- **Pruebas:** `python3 tests/h494_aoen_perlas.py [calculos generador ia guardar saguios]` (arnés `tests/aoen_perlas.c`; la parte `saguios` usa la escena
  `AOEN_ESCENA=perlas` y los guiones `AOEN_PRUEBA=perlas` y `AOEN_PRUEBA=muelle`; capturas H494-1 a H494-3, con gráficos sintéticos y propios). Sin datos del
  juego original.

## v8.5.8: 12 jugadores, «Tamaño real → 768» y muros por arrastre (D530)

- **Hasta 12 jugadores** (`MAX_PLAYERS` = 12). Colores: los 8 de los datos originales (rampas de la paleta) y **4 propios, generados**
  (violeta, rosa, lima y granate) con el brillo de la rampa del jugador 1 y guardados detrás de la paleta (`PAL_N` = 320; `poff_color`
  en `aoen.h`; `rampas_extra` en `render.c`); la configuración reparte los 12 colores sin repetir. Con más de 8 jugadores el mapa se
  sube al menos a 100x100 (anillo de inicios de 0,35 del lado: 18 casillas mínimo entre dos inicios) y el menú sube el tamaño al
  añadir el noveno. IA, equipos, diplomacia, marcador, minimapa, guardado y red (lockstep, plazas de la sala) usan `MAX_PLAYERS`.
  Medido en el PC (host, 100x100, 300 s de juego con 12 IA normales): unos 0,03 ms por tic.
  Pendiente: el panel de diplomacia con 11 filas pide una pantalla de al menos 768 de alto.
- **Adaptación de D494 y D495 a 12 jugadores (rama `v8.5.8-aoen-12`).** Formato de partida **9** (un solo formato; las de 8 jugadores no cargan), color 11 **lima** en lugar de blanco
  (el blanco se confundía con el gris: distancia CIELAB de 18 frente a 31,6 del peor par actual), bancos de perlas repartidos por vueltas, `NENL` de la red (enlaces del anfitrión)
  igual a `MAX_PLAYERS`, y pruebas con 12 jugadores: `aoen_area.py` (colores y estandartes/velas de los tres elementos nuevos), `h494` (generador, máquina con perlas, guardado),
  `h389` (la máquina con Castillo, Pólvora, bombardas y galeones) y `h461` (10 personas + 2 de la máquina por red, misma suma). El camino con los sprites de AoE II recolorea 9 a 12 con las rampas de AoEN
  (el SLP solo trae 8 colores): el color de jugador se marca al convertir y se pinta con `poff_color`, igual que el arte libre.
- **Muros por arrastre** (`muros.c`, `cmd_muro` en `game.c`, `OP_MURO` en la red): con *Muralla* elegida, pulsar y arrastrar traza la
  línea (`muro_trazar`: recta a lo largo de un eje cuando uno de los lados es el doble del otro, si no diagonal en escalera con casilla
  de enlace, hasta 160 tramos); vista previa con cada casilla en verde o rojo y, junto al ratón, «N tramos · C de piedra». Al soltar se
  crea un edificio de una casilla por tramo (5 de piedra cada uno, en obra) y los aldeanos elegidos se reparten a lo largo de la línea;
  cuando uno acaba un tramo pasa al sin terminar más cercano (`muro_siguiente`). Los tramos ocupados se saltan sin cobrarlos y, si falta
  piedra, se hacen los que se puedan pagar. **Arte propio** (`muro_dibujar`): bloques de piedra clara con juntas, cuerpo recto continuo
  entre vecinos y **pilar** (con remate del color del jugador) solo donde hay extremo, esquina, T, cruz o tramo aislado; las torres
  propias también enlazan. La clase de pieza sale de los vecinos (`muro_vecinos`, `muro_clase`). El registro dice `muro: jugador J, N
  tramos de M ...` y, al acabar el último, `muro terminado: N piezas (aisladas, extremos, rectas, esquinas, T, cruces)`.
- **Pruebas:** `python3 tests/h530_aoen_muros_12.py [pc] [fuentes] [qemu]` (`tests/aoen_muros.c` en el PC; la parte QEMU usa
  `AOEN_PRUEBA=muro`, `AOEN_PLAYERS=12` y `AOEN_DIBUJO=768` en un escritorio de 1920x1080; capturas `H530-1..3`).

## Editor de mapas (D644)

Menú principal → **Editor de mapas**. Se pinta el terreno (hierba, arena, agua, agua honda) con pinceles de 1x1 a 9x9, se ponen
árboles, oro, piedra, bayas, peces, perlas, reliquias, caballos y elefantes, y los inicios de los jugadores (hasta 12; clic cerca
de uno lo quita). **Guardar** deja el mapa en una de 12 ranuras (`mapas/mapaN.aoenmap`, junto a `saves/`). **Jugar** lo guarda y
abre la configuración con ese mapa; también se elige allí en «Tipo», tras los tipos generados. En la partida cada inicio recibe
solo su centro urbano y sus aldeanos: los recursos son los que puso el mapa. Los mapas editados no se ofrecen en la red local.

Controles: clic o arrastre pinta, rueda acerca, flechas/WASD o los bordes mueven la cámara, Ctrl+S guarda, Esc sale. En Android
un dedo pinta y dos mueven y acercan; Atrás sale.

Prueba: `python3 tests/h638_aoen_mapas.py`; guion de interfaz `AOEN_SCENE=editor AOEN_PRUEBA=editor`.

### Editor de escenarios (D644 ampliada)

El editor se acerca al de escenarios de los juegos del género (la idea, no su arte ni sus textos). La barra de abajo tiene cuatro
pestañas:

- **Terreno:** hierba, arena, agua, agua honda, **Bosque** (árboles con claros y una densidad distinta, del 55 al 90 %, en cada
  trazo), **Costa** (el agua honda a menos de tres casillas de tierra pasa a poco honda: una orilla de dos casillas para pescar y
  atracar) y la goma, con pinceles de 1x1 a 9x9.
- **Recursos:** árbol, oro, piedra, bayas, peces, perlas, reliquia, caballos, elefante y la goma.
- **Jugadores:** el botón Inicio (uno por jugador; el 1 es el humano) y, por jugador, civilización, **edad inicial** y recursos
  iniciales (comida, madera, oro, piedra). «La del menú» / «menú» deja que decida la configuración de la partida.
- **Unidades:** se elige jugador y tipo (todos los edificios, incluida la muralla —que se arrastra—, y todas las unidades; los
  animales salvajes son de la pestaña Recursos) y se pone con un clic, ya hecho y sin coste. Validación: los edificios en tierra
  libre (el muelle, en la orilla), los barcos en el agua y el resto en tierra. La goma de esta pestaña quita unidades y edificios
  de jugadores.

Además: en **Nuevo**, «Partir de» puede ser «Generado»: se elige tipo (los seis del generador), tamaño, número de inicios y semilla,
y se genera con el mismo generador del juego (`world_new`); se quedan el terreno, los recursos y los animales salvajes, se quitan
las unidades y edificios de los jugadores y sus posiciones de inicio pasan a ser los inicios del editor (misma semilla, mismo
mapa). El **nombre** del mapa es un campo de texto arriba a la izquierda (clic, se escribe, Intro termina; en Android sale el
teclado en pantalla). **Deshacer** (botón y Ctrl+Z): 24 pasos; un trazo de pincel, de pulsar a soltar, es un paso, y también lo
son los cambios de los selectores de jugador. Quitar un inicio quita las unidades y edificios de ese jugador y los siguientes
suben un puesto.

**Formato versión 2** (`AOENMAP1`, campo `version` = 2; la versión 1 se sigue leyendo): tras la cabecera va `MapaEsc` (por jugador
civilización, edad y recursos, con -1 donde manda la configuración, y el número de entidades con dueño) y, al final del fichero,
las entidades con dueño (`MapaObjD`: tipo, jugador, posición). Orden: cabecera, `MapaEsc`, terreno, variantes, objetos sin dueño,
entidades con dueño. Los jugadores son tantos como inicios.

**Al jugar el escenario** (`world_new`): el escenario fija la civilización de cada jugador (en la configuración se ve «(mapa)» y no
se puede cambiar), su edad y sus recursos iniciales (la bonificación de recursos de la civilización se suma como siempre; donde el
escenario no fija nada, valen los de la configuración). **Un jugador con unidades o edificios en el escenario empieza solo con ellos**
(no recibe el centro urbano y los aldeanos estándar ni se despeja su inicio): quien hace el mapa decide si le pone centro urbano.
Un jugador sin entidades fijadas recibe el inicio estándar, como en los mapas de la versión 1. Con ese diseño un jugador sin
centro urbano ni aldeanos puede perder en seguida; la cámara empieza en su primera entidad. Los edificios del escenario salen
terminados.

Pruebas: `python3 tests/h638_aoen_mapas.py` cubre en el PC, sin datos del juego, el mapa generado como base, el nombre, deshacer
(24 pasos), los pinceles de bosque y costa, el formato 2 con las unidades de un jugador que aparecen al empezar la partida y la
lectura de la versión 1. Guion de interfaz con los datos: `AOEN_SCENE=editor AOEN_PRUEBA=editor2` (genera, nombra, configura al
jugador 2, pone unidades, un bosque, deshace, guarda y juega).
