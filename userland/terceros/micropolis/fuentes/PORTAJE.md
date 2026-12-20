# Micropolis C — Port del motor a C puro con cliente SDL2

Port a **C puro** del motor de simulación de Micropolis (MicropolisCore, GPL),
con cliente gráfico en **C + SDL2** e interfaz **en español**.

---

## 1. Por qué este enfoque

El motor original son ~25.000 líneas de C++ repartidas en tres módulos:

| Módulo | Contenido | Líneas |
|---|---|---|
| `MicropolisEngine` | Simulación, zonas, escáneres, presupuesto, herramientas | ~11.000 |
| `CellEngine` | Autómata celular (calor/fuego), tablas de reglas | ~12.000 |
| `TileEngine` | Render de tiles con Cairo | ~1.100 |

más un cliente **Python 2 + GTK/Cairo** y otro **C#**. El binding Python usa
`PyString_*` / `PyInt_*` y `print` statements: es Python 2 exclusivamente y no
compila en Python 3. La ruta web (`turbogears` + OpenLaszlo/Flash) depende de
tecnologías que ya no existen en soporte.

El port en C elimina esa dependencia y fija el ancho de los tipos, que en el
original es la fuente de varios defectos (ver §6).

## 2. Regla de paridad

El port no es una reimplementación: es una **traducción con paridad bit a bit**.
Reglas:

1. **Mismo orden y número de llamadas al PRNG.** El `LCG` de `random.cpp` se
   reproduce exactamente; cualquier reordenación cambia la ciudad entera.
2. **Anchos de tipo fijos.** El original usa `long`/`Quad`/`UQuad`
   (`data_types.h`). Eso es correcto solo en LP32. Aquí todo es
   `<stdint.h>`: `Quad` → `int32_t`, `UQuad` → `uint32_t`.
3. **Se conservan los *quirks* del upstream**, no se "arreglan": la caída de
   caso `DIR2_NORTH_EAST` → `DIR2_EAST` en `Position::move()`, el `break`
   mal colocado en `DIR2_SOUTH_WEST`, la comparación `> WOODS` de
   `clearUnnatural()`, etc. Cada uno lleva un comentario que lo explica.
4. **El harness diferencial es el juez.** El motor original se compila con
   `-m32` (donde `long` sí mide 4 bytes) y ambos motores se comparan con
   huellas FNV-1a del estado. Si las huellas difieren, el port no vale.

## 3. Estructura

```
micropolis-c/
├── include/
│   ├── mp_types.h        tipos de ancho fijo + constantes de tiles
│   ├── mp_sim.h          API del motor (frontera estable) + estado completo
│   ├── mp_ui.h           API del cliente SDL2
│   ├── mp_anim.h         animación de tiles
│   ├── mp_budget.h       presupuesto de la ciudad
│   ├── mp_connect.h      carreteras, vías, líneas eléctricas y reparación
│   ├── mp_disaster.h     desastres (fuego, inundación, terremoto, monstruo…)
│   ├── mp_evaluate.h     evaluación de la ciudad (puntuación y quejas)
│   ├── mp_fileio.h       guardar y cargar ciudad, cargar escenarios
│   ├── mp_generate.h     generación de terreno
│   ├── mp_message.h      avisos al jugador, crecimiento y escenarios
│   ├── mp_power.h        red eléctrica (escaneo y pila de posiciones)
│   ├── mp_scan.h         escáneres de densidad, contaminación y crimen
│   ├── mp_simulate.h     núcleo de la simulación (válvulas, censo, impuestos)
│   ├── mp_tool.h         herramientas del jugador y efectos (ToolEffects)
│   ├── mp_traffic.h      módulo público de tráfico (makeTraffic y pila)
│   ├── mp_update.h       cabeceras de la interfaz (fondos, fecha, válvulas)
│   ├── mp_util.h         utilidades (coordenadas, límites, tablas)
│   └── mp_zone.h         desarrollo de zonas
├── src/core/             MOTOR (C puro, sin dependencias de SDL)
│   ├── mp_rand.c         PRNG (bit-exacto)
│   ├── mp_map.c          mapas por bloques (Map<DATA,BLKSIZE>)
│   ├── mp_pos.c          posiciones y movimientos
│   ├── mp_sim.c          estado, ciclo de vida, máquina de 16 fases
│   ├── mp_generate.c     terreno: islas, ríos, lagos, árboles
│   ├── mp_scan.c         escáneres
│   ├── mp_zone.c         zonas
│   ├── mp_evaluate.c     evaluación: puntuación, problemas y votos
│   ├── mp_budget.c       presupuesto y reparto de fondos
│   ├── mp_update.c       doUpdateHeads() y ayudantes
│   ├── mp_tool.c         herramientas del jugador (21 + 2 de extensión)
│   ├── mp_connect.c      laying de carreteras, vías y electricidad
│   ├── mp_power.c        red eléctrica y pila de posiciones
│   ├── mp_traffic.c      tráfico (makeTraffic, tryGo, tryDrive…)
│   ├── mp_message.c      avisos, crecimiento y puntuación de escenarios
│   ├── mp_simulate.c     núcleo de simulate.cpp (fases y efectos por tile)
│   ├── mp_disaster.c     desastres
│   ├── mp_fileio.c       guardar/cargar ciudad y cargar escenarios
│   ├── mp_anim.c         animación de tiles
│   ├── mp_util.c         utilidades
│   └── mp_hash.c         huella de estado
├── src/ui/               CLIENTE (C + SDL2)
│   ├── main.c            bucle principal, cámara, entrada, herramientas
│   ├── render.c          render del atlas, panel y barra de estado
│   └── strings_es.c      todos los textos de la interfaz
├── tests/
│   ├── diff_test.c       lado C del harness diferencial (13 secciones)
│   ├── ref_main.cpp      lado C++ (referencia)
│   ├── test_powergrid.c  pruebas unitarias de la capa base
│   ├── eval_probe.cpp    sonda de caracterización de los quirks de evaluate.cpp
│   ├── scen_probe.c/.cpp sonda tile a tile del mapa de un escenario
│   ├── scen_cols.c/.cpp  traza fila a fila del barrido del mapa
│   └── sim11_probe.c     sonda del ciclo completo de 16 fases
├── tools/
│   ├── verify.sh         verificación completa (paridad + cliente headless)
│   ├── verify_tileset.py verificación del atlas de tiles
│   ├── gen_state.py      genera include/mp_state.inc desde micropolis.h
│   ├── gen_anim_table.py genera include/mp_anim_table.inc desde animate.cpp
│   ├── extract_members.py inventario de miembros de la clase C++
│   ├── patch_ref_evaluate.py  parche de la referencia (problemTable[PROBNUM])
│   ├── patch_ref_random.py    parche de la referencia (semilla del reloj)
│   ├── check_fileio.sh   sección 13: guardar, cargar y los 8 escenarios
│   ├── scen_diff.sh      diff tile a tile del mapa de un escenario
│   ├── scen_cols_diff.sh primera fila divergente del barrido
│   ├── compare_city_file.sh   diff byte a byte del fichero de ciudad
│   ├── check_determinism13.sh  determinismo de la sección 13
│   ├── parity.sh         paridad del motor contra la referencia
│   └── (diagnóstico)     asan_o2.sh, asan_parity.sh, check_sim11.sh,
│                         debug_parity.sh, determinism.sh, dump_header.sh,
│                         eval_probe.sh, flaky_check.sh, fp_check.sh,
│                         isolate_crash.sh, ref_selfdiff.sh,
│                         trace_divergence.sh
├── Makefile              motor + cliente
├── Makefile.ref          referencia C++ con -m32
└── Dockerfile            gcc + SDL2 + multilib
```

**El motor no depende de SDL.** `src/core` compila sin nada gráfico, así que
el mismo motor sirve para el cliente de escritorio, para un servidor, o para
un banco de pruebas headless. El núcleo son **21 módulos** y unas **11.900
líneas** de C propio.

### Código generado, no escrito a mano

Dos ficheros del estado se **generan** desde el original, para no arrastrar a
mano 162 campos y 1024 entradas de tabla:

| Fichero | Origen | Generador |
|---|---|---|
| `include/mp_state.inc` | `micropolis.h` (clase `Micropolis`) | `tools/gen_state.py` |
| `include/mp_anim_table.inc` | `animate.cpp` (`animatedTiles[]`) | `tools/gen_anim_table.py` |

El generador de estado traduce `short`→`int16_t`, `Quad`→`int32_t`,
`bool`→`int`, etc., y convierte `camelCase` a `snake_case`. Si algún día
cambia el original, se regenera y el port queda alineado.

## 4. Compilar y ejecutar

```bash
# Build completo (motor + cliente SDL2 + referencia C++)
docker build -t micropolis-c -f micropolis-c/Dockerfile .

# Build nativo (si tienes gcc y SDL2)
cd micropolis-c && make

# Cliente
./build/micropolis-c --tiles ../laszlo/micropolis/resources/images/tiles/micropolis_tiles.png

# Cliente con un escenario y una captura (sin pantalla)
SDL_VIDEODRIVER=dummy ./build/micropolis-c --tiles ../laszlo/.../micropolis_tiles.png \
    --scenario 6 --frames 3 --screenshot /tmp/scen6.png

# Prueba de humo del cliente (herramientas, bulldozer, guardar/cargar)
./build/micropolis-c --selftest

# Paridad contra la referencia C++
make -f Makefile.ref && ./build/mp_ref 12345 > ref.txt
make && ./build/mp_diff_test 12345 > c.txt
diff ref.txt c.txt && echo "PARIDAD OK"

# Sección 13: guardar, cargar y los ocho escenarios
sh tools/check_fileio.sh 12345
```

## 5. Assets

El tileset clásico **sí** está en el repo:

```
laszlo/micropolis/resources/images/tiles/micropolis_tiles.png   (512x512)
laszlo/micropolis/resources/images/tiles/micropolis_tile_0000.png ... 1023.png
```

El atlas son 1024 celdas de 16×16 en rejilla de 32×32: el tile N vive en la
celda `(N % 32, N / 32)`. `tools/verify_tileset.py` lo comprueba comparando
el atlas contra los 1024 PNG sueltos (**verificado: coincide en los 1024**).

El motor C indexa los tiles por número (0..1023), igual que el original
(`LOMASK = 0x3ff`, `TILE_COUNT = 1024`).

### Estado actual

| Elemento | Estado |
|---|---|
| Motor (`src/core`) | **21 módulos, 11.911 líneas** de C puro, sin SDL |
| Cabeceras (`include`) | 4.307 líneas |
| Cliente (`src/ui`) | 1.136 líneas (C + SDL2, interfaz en español) |
| Harness (`tests`) | 6.590 líneas (13 secciones) |
| Paridad bit a bit | 4 semillas + 13 secciones + los 8 escenarios: **idéntico** |
| Verificación | `tools/verify.sh` → **"RESULTADO: todo correcto."** |

## 6. Defectos del original que el port debe evitar o replicar

Detectados al revisar el C++ (ver informe de revisión). El port los corrige
en los casos donde el comportamiento correcto es inequívoco, y los replica
documentados donde el upstream es "la referencia".

| # | Ubicación | Problema | Decisión en el port |
|---|---|---|---|
| 1 | `tileengine.cpp:730` | `*(long*)destPixel = *(long*)sourcePixel` copia 8 bytes sobre píxeles de 4 → corrupción de heap en LP64 | El port copia 4 bytes exactos |
| 2 | `cellengine.h:116` | `typedef long QUAD` (8 bytes en LP64) rompe el stride de la memoria de pantalla | `uint32_t` fijo |
| 3 | `cellengine.cpp:593,651` | `y1 = yy + ww` usa el ancho donde iba la altura → desbordamiento | Corregido al portar |
| 4 | `cellengine.cpp:528` | `yy -= hangout` donde debía ser `+=` | Corregido al portar |
| 5 | `cellengine.cpp:1852` | `(Byte)last >> 3` trunca antes de desplazar | Corregido al portar |
| 6 | `cellengine.cpp:919` | `delete [] rule` sin respetar `ruleStatic` → `delete[]` sobre `.rodata` | Corregido al portar |
| 7 | `cellengine.cpp:853` | Cabecera de tablas de reglas leída con `*(long*)` → falla en LP64 | Lectura de 32 bits fijos |
| 8 | `animate.cpp:135` | `animatedTiles[621] = 852` (debería ser 621): el tile industrial 621 se dibuja como otro | Corregido al portar |
| 9 | `fileio.cpp:266-293` | `*(Quad*)` sobre buffer `short*`: desalineación y aliasing estricto | `memcpy` a 32 bits |
| 10 | `power.cpp:165` | Stack eléctrico acotado a 3000; el exceso se **descarta en silencio** → zonas sin luz | A documentar; el port avisa en vez de perder corriente |
| 11 | `random.cpp:104` | `range++` sobre `short` desborda; `getRandom(-1)` → división por cero | El port protege el caso degenerado |
| 12 | `utilities.cpp:250` | `isalnum()` con `char` negativo → UB | `unsigned char` en el port |

### 6.1 Quirks replicados en `evaluate.cpp`, `budget.cpp` y `update.cpp`

Estos tres módulos se han portado tal cual: el upstream es la referencia y
sus rarezas se reproducen **documentadas**, no "arregladas".

#### (a) Lectura fuera de límites de `problemTable[PROBNUM]` / `problemVotes[PROBNUM]`

`voteProblems()` (evaluate.cpp:278) recorre los problemas con el comparador

```cpp
if (problem > PROBNUM) { problem = 0; }        // evaluate.cpp:293
```

El comparador es `>` y **no** `>=`, así que `problem` llega a valer `PROBNUM`
(10) y se lee `problemTable[10]` de un array de `PROBNUM` (10) elementos.
También se escribe `problemVotes[10]`.

En la clase C++ los dos arrays son contiguos:

```cpp
short problemVotes[PROBNUM];                   // micropolis.h:1649
short problemOrder[CVP_PROBLEM_COMPLAINTS];    // micropolis.h:1657
```

de modo que `&problemVotes[10] == &problemOrder[0]`: el voto extra acaba en
`problemOrder[0]`, que la fase posterior de ordenación (`doProblems`)
sobrescribe.

**Decisión del port:** `problem_votes` tiene `MP_PROBNUM + 1` (11) elementos
y el índice 10 se mantiene a 0 de forma explícita. `problem_votes` y
`problem_order` son campos separados de `MpSim` (no hay solapamiento), así
que el valor del índice 10 de `problem_votes` **no** corrompe
`problem_order`: es una diferencia sin efecto observable, porque el upstream
lo sobrescribe después. Lo que sí importa —y por eso el array tiene 11
elementos— es que la *lectura* del índice 10 de la tabla se haga (y devuelva
0), porque de ella depende el bucle de votos.

> **CORRECCIÓN (2025-12-08): el upstream NO es determinista.**
>
> La caracterización inicial (`tests/eval_probe.cpp`) concluyó que el valor
> leído «resulta ser 0 en la práctica». **Era falso en el motor real**: en
> `cityEvaluation()` el array `problemTable` es una variable **local**, así que
> `problemTable[10]` lee **basura de pila**, cuyo contenido depende de lo que
> hubiera antes en esa zona de la pila.
>
> Ese valor decide si el voto se cuenta (`getRandom(300) < problemTable[10]`),
> y por tanto **cuántas iteraciones da el bucle** y **cuántos valores consume
> del PRNG**. Medido: la referencia C++ daba **salidas distintas en 10 de cada
> 25 ejecuciones** (semilla 777), mientras que el port C era siempre
> idéntico (usa `calloc`).
>
> La divergencia se manifestaba en el frame 1497 de la sección 11 del harness:
> el hash del mapa y todos los contadores coincidían, pero **solo** cambiaba
> `next_random`. Eso localizó el origen en la lectura fuera de rango.
>
> **Solución aplicada:** `tools/patch_ref_evaluate.py` parchea **una copia** del
> `evaluate.cpp` del upstream (en `build/refsrc/`, el árbol original no se
> toca) para que `problemTable` tenga `PROBNUM + 1` elementos inicializados a
> cero. Así la referencia lee el **mismo valor (0)** que el port, mantiene el
> recorrido de 11 posiciones y vuelve a ser determinista.
> El `Makefile.ref` compila esa copia parcheada en lugar del original.
>
> El port, al fijar el índice 10 a 0, es la versión **determinista** de este
> comportamiento indefinido: es la única decisión posible para un motor que
> tiene que dar el mismo resultado en cada ejecución.

#### (a-bis) `newPtr(HISTORY_LENGTH)` reserva BYTES, no elementos

`initMapArrays()` (allocate.cpp:89-95) reserva los historiales así:

```cpp
resHist = (short *)newPtr(HISTORY_LENGTH);      // HISTORY_LENGTH = 480
```

y `newPtr()` (stubs.cpp:186) es `malloc(size)` **en bytes**. Cada historial
ocupa por tanto 480 bytes = **240 `short`**, no 480 elementos, aunque el código
los trate como si tuvieran 480 posiciones.

No hay consecuencia observable: `initSimMemory()` (simulate.cpp:393) pone a
cero los índices 0..239, que son **exactamente** todos los elementos
reservados, y `take120Census()` solo lee índices 120..238. El port reserva 480
elementos (`calloc`), es decir, el doble: más memoria, mismo comportamiento, y
además sin basura de heap.

Este detalle es la causa de que un `memset` de 480 `short` sobre el historial de
la referencia **desborde el heap** (480 bytes reales) y provoque un
`SIGSEGV` intermitente: la trampa de la sección 11.

#### (b) Alineación de la coma flotante: `-msse2 -mfpmath=sse`

`evaluate.cpp` es el primer módulo con aritmética `float`. Con `-m32`, gcc
usa por defecto la pila x87 (80 bits de precisión extendida), mientras que
el port en C (64 bits) usa SSE (32/64 bits): los dos motores harían la misma
operación con distinta precisión y las comparaciones bit a bit fallarían por
un ulp.

Por eso `Makefile.ref` compila la referencia con `-msse2 -mfpmath=sse`, y
por eso el port usa `float` **exactamente** donde el original usa `float`
(`float SM`, `float TM`, `float r` en `getUnemployment()`) y `double` donde
el original mezcla literales doubles (`0.85`, `10.0001`, `2.4`).

#### (c) Corrección de `mp_sim_init()`: `init()` → `simInit()` → `initWillStuff()`

`mp_sim_init()` no reproducía el estado de `new Micropolis()`. La cadena de
llamadas del original es:

```
Micropolis::Micropolis()  ->  init()            (micropolis.cpp:108)
                          ->  simInit()         (micropolis.cpp:755, main.cpp:135)
                          ->  initWillStuff()   (initialize.cpp:76)
```

`initWillStuff()` deja valores que el port no reproducía: `roadEffect = 32`,
`policeEffect = 1000`, `fireEffect = 1000`, `cityScore = 500`, `cityPop = -1`,
`resLast = comLast = indLast = -999999`, `roadFund = policeFund = fireFund = 0`,
`valveFlag = true`, `disasterEvent = SC_NONE`, `taxFlag = false`, limpia 12
mapas (los que `init()` deja sucios son `tempMap1`, `tempMap2` y `tempMap3`),
llama a `randomlySeedRandom()` y termina con `doUpdateHeads()`.

Además, `simInit()` llama a `initFundingLevel()` (los tres porcentajes a
`1.0` y `mustDrawBudget = 1`) y, al final, a `setFunds(5000)` +
`setGameLevelFunds(LEVEL_EASY)` (fondos = 20000) + `setSpeed(0)`.

El port ahora reproduce la cadena completa, **incluido el `doUpdateHeads()`
final**, que es lo que deja `cityTimeLast = 12`, `cityYear = 1901`,
`cityYearLast = 1901`, `resLast = comLast = indLast = 0`, `valveFlag = false`
y `mustUpdateOptions = false`. La sección 7.0 del harness diferencial
imprime 72 campos del estado inicial en ambos motores y los compara campo a
campo.

**Nota:** `initWillStuff()` deja `cityTimeLast = cityYearLast =
cityMonthLast = -1` y `resLast = comLast = indLast = -999999`, pero el
`doUpdateHeads()` que hace a continuación los sobreescribe. Esos valores
"intermedios" no son observables en el estado final.

### 6.2 Extensión del port: herramientas de iglesia y hospital

El upstream **no tiene** herramientas de iglesia ni de hospital: su enum
`EditingTool` (micropolis.h:721) llega a `TOOL_FOREST` y nada más, aunque el
motor sí sabe procesar sus tiles (`zone.cpp: doHospitalChurch()`, que atiende
los tiles de hospital 405-413 y de iglesia 414-422).

Como el alcance acordado del port incluye ambas, `MpEditingTool` las añade
**después** de `MP_TOOL_COUNT` para no alterar ningún valor del original:

```c
MP_TOOL_COUNT,       /**< 20: igual que el TOOL_COUNT del original. */
MP_TOOL_FIRST = MP_TOOL_RESIDENTIAL,
MP_TOOL_LAST  = MP_TOOL_FOREST,

/* --- Extensión del port: NO existen en el upstream. --- */
MP_TOOL_CHURCH  = 21, /**< 21: iglesia de 3x3. */
MP_TOOL_HOSPITAL = 22 /**< 22: hospital de 3x3. */
```

Los valores de las dos herramientas de la extensión son **explícitos a
propósito**: en C el enumerador siguiente continúa desde el último valor
asignado, y como aquí los últimos valores explícitos son `MP_TOOL_FIRST` (0) y
`MP_TOOL_LAST` (19), sin asignarlos la enumeración habría dado 20 y 21 —los
índices del relleno de `gCostOf`/`gToolSize`— en vez de 21 y 22. Con los valores
implícitos, la iglesia salía **gratis** (leía el 0 de relleno de `gCostOf`) y
el hospital costaba 500 por error (leía el coste de la iglesia).

Las tablas `gCostOf` y `gToolSize` heredan los 20 valores originales más el 0
de relleno del índice 20, y añaden dos entradas más para la extensión (coste
500, el mismo que la comisaría y la central de bomberos, que son los
edificios de servicios del upstream; tamaño 3×3).

**Consecuencia para la verificación**: la iglesia y el hospital **no se pueden
comparar** contra la referencia C++, porque el original no las tiene. En el
harness se comprueban solo en el lado C, con un prefijo de línea propio
(`toolext_`) y un comentario que lo explica. Sus líneas van a la **STDERR**,
no a la stdout: el harness diferencial compara la stdout byte a byte entre
los dos motores, así que escribirlas en la salida comparada haría fallar la
paridad aunque el motor portado fuera idéntico al original.

### 6.3 Quirks replicados en `power.cpp`, `message.cpp` y `disasters.cpp`

Los tres módulos se han portado tal cual: el upstream es la referencia y sus
rarezas se reproducen **documentadas**, no "arregladas".

#### (a) `pushPowerStack()` DESCARTA el elemento en silencio (power.cpp:163)

```cpp
void Micropolis::pushPowerStack(const Position &pos)
{
    if (powerStackPointer < (POWER_STACK_SIZE - 2)) {   // power.cpp:165
        powerStackPointer++;
        powerStackXY[powerStackPointer] = pos;
    }
}
```

La pila eléctrica está acotada a `POWER_STACK_SIZE = (WORLD_W * WORLD_H) / 4 =
3000` entradas. Cuando está llena, el `if` no tiene `else`: **el elemento se
pierde sin ningún aviso**, y las zonas que dependían de él se quedan sin luz.

Es el defecto nº 10 de la tabla de §6. El port lo **replica tal cual** (es lo
que exige la paridad bit a bit) y lo deja escrito en el código:

```c
if (sim->power_stack_pointer < (MP_POWER_STACK_SIZE - 2)) {
    sim->power_stack_pointer++;
    sim->power_stack_xy[sim->power_stack_pointer] = *pos;
}
```

La implementación de la pila es **única** y vive en `src/core/mp_power.c`
(`mp_push_power_stack()` / `mp_pull_power_stack()`): `zone.cpp` la usa a
través de `mp_push_power_stack()`, igual que en el original, donde
`doSpecialZone()` apila las centrales en la misma pila que consume
`doPowerScan()`. Antes de este lote el helper era un `static` de `mp_zone.c` y
las dos copias podían desincronizarse.

#### (b) `pullPowerStack()` devuelve el índice `+1` (power.cpp:177)

```cpp
Position Micropolis::pullPowerStack()
{
    assert(powerStackPointer > 0);
    powerStackPointer--;
    return powerStackXY[powerStackPointer + 1];       // power.cpp:181
}
```

El puntero apunta al elemento de **cima**, así que tras decrementarlo el
elemento que se extrae es el siguiente: de ahí el `+1`. Parece un error pero es
el comportamiento del original, y el port lo reproduce sin cambiarlo.

#### (c) `doPowerScan()` aborta el escaneo si falta corriente (power.cpp:115)

```cpp
if (numPower > maxPower) {
    sendMessage(MESSAGE_NOT_ENOUGH_POWER);
    return;                                            // power.cpp:136
}
```

`maxPower = coalPowerPop * 700 + nuclearPowerPop * 2000`. Cuando la corriente
consumida (`numPower`, que cuenta **tiles**, no vatios) supera la disponible,
el motor avisa y **abandona el escaneo**: el mapa `powerGridMap` queda a
medias y las zonas que no se han recorrido siguen sin luz. También se
replican el recorrido en profundidad por la pila, el `anyDir` que solo se mueve
si es distinto de `DIR2_INVALID`, el bucle `dir = DIR2_BEGIN; while (dir <
DIR2_END && conNum < 2)` con `dir = increment90(dir)`, y el
`powerGridMap.clear()` inicial.

#### (d) `sendMessage()` es un callback PURO (message.cpp:380)

```cpp
void Micropolis::sendMessage(short mesgNum, short x, short y,
                             bool picture, bool important)
{
    callback("update", "sdddbb", "message",            // message.cpp:382
        (int)mesgNum, (int)x, (int)y,
        picture ? 1 : 0, important ? 1 : 0);
}
```

`sendMessage()` **no muta el estado del motor ni consume PRNG**: solo avisa a la
interfaz. Por eso:

- `mp_send_message()` en el port no toca ningún campo de `MpSim`. Lleva un
  **contador simple** (número de avisos enviados y número del último) que
  existe **solo para el harness diferencial**, de modo que la secuencia de
  avisos se pueda comparar con la referencia C++ (que los captura con un
  `callbackHook`). No es una cola de mensajes ni un sistema de avisos.
- `doAutoGoto()`, `doLoseGame()` y `doWinGame()` son no-ops documentados.
- `doMakeSound()` (message.cpp:397) **sí consume PRNG** (hasta tres
  `getRandom(5)` para el aviso de tráfico, en una cadena `if / else if /
  else if`). Como el número de llamadas es observable, `mp_make_sound()`
  reproduce las llamadas aunque el sonido no se toque. En el upstream
  `doMakeSound()` no lo llama nadie dentro del motor, así que el consumo de
  PRNG es cero en la práctica.

`sendMessages()` (message.cpp:77) es un `switch (cityTime & 63)` con 19 ramas
(casos 1, 5, 10, 14, 18, 22, 26, 28, 30, 32, 35, 42, 45, 48, 51, 54, 57, 60
y 63). Las tres ramas de topes de crecimiento (26, 28 y 30) tienen un `else`
que pone el tope a 0. `checkGrowth()` (message.cpp:240) solo actúa cuando
`(cityTime & 3) == 0` y **no menciona** el paso a clase VILLAGE.

`doScenarioScore()` (message.cpp:303) puntúa según la **clase de la ciudad**
(Dullsville, San Francisco y Hamburgo exigen `cityClass >= CC_METROPOLIS`), el
tráfico (Berna: `< 80`), la puntuación (Tokyo, Boston y Rio: `> 500`) o el
crimen (Detroit: `< 60`). El enunciado del lote describía Dullsville en
términos de `cityYes > 50` y `cityScore > 500`, pero el upstream usa la clase
de la ciudad: el port replica **el upstream**.

Los números de aviso (`enum MpMessageNumber` en `include/mp_types.h`) son una
copia literal de `text.h:96-146`, con los mismos valores, porque el número
viaja con el original y lo usan `sendMessages()` y `doScenarioScore()`.

#### (e) `doFlood()` (disasters.cpp:375)

El resto de `disasters.cpp` **sigue sin portar**: este lote solo trae
`doFlood()`, que es lo que la sección 9 del harness compara. Lo replicado:

- La tirada `getRandom16() & 7` (12,5 %) se hace **siempre**, para cada uno de
  los cuatro vecinos, tanto si el vecino está dentro del mapa como si no: el
  consumo de PRNG es independiente del terreno.
- El tile inundado es `FLOOD + getRandom(2)`, y `getRandom(2)` es **inclusivo**
  (0, 1 o 2), así que el resultado puede ser FLOOD, FLOOD+1 o FLOOD+2.
- Cuando la inundación ha terminado (`floodCount == 0`), el tile central se
  convierte en DIRT con un 1/16 de probabilidad (`getRandom16() & 15`).
- `fireZone()` (disasters.cpp:393) **sigue sin portar** (vive en
  `simulate.cpp`): en el port la llamada queda documentada como
  `/* PENDIENTE: fireZone() (simulate.cpp) */` y el resto del flujo (consumo de
  PRNG y valor final del tile) es exactamente el del original.

### 6.4 Quirks replicados en `simulate.cpp` (núcleo)

El núcleo de `simulate.cpp` está portado en `src/core/mp_simulate.c`
(`include/mp_simulate.h`). El **núcleo** son trece funciones —
`doNilPower()`, `decTrafficMap()`, `decRateOfGrowthMap()`,
`initSimMemory()`, `simLoadInit()`, `setCommonInits()`, `setValves()`,
`clearCensus()`, `take10Census()`, `take120Census()`, `collectTax()`,
`updateFundEffects()` y `randomRubble()`.

**También están portados** `doSimInit()`, `mapScan()` y los efectos por tile
(`doRoad`, `doRail`, `doRadTile`, `doBridge`, `getBoatDistance`, `doFire`,
`fireZone`, `doSpecialZone`, `drawStadium`, `doAirport`, `doMeltdown`,
`generateTrain`, `generateShip`…), que son el objeto de §6.5.

#### (a) BUG de `setValves()`: el recorte industrial se asigna a `resRatio` (simulate.cpp:644)

```cpp
resRatio = min(resRatio, resRatioMax);   // simulate.cpp:642
comRatio = min(comRatio, comRatioMax);   // simulate.cpp:643
resRatio = min(indRatio, indRatioMax);   // simulate.cpp:644  <-- BUG
```

La tercera línea debería ser `indRatio = min(indRatio, indRatioMax);`. Tal
como está, **la razón industrial nunca se recorta** y **`resRatio` recibe el
recorte de `indRatio`**, de modo que la válvula residencial la manda la
razón industrial y no la residencial.

El port **replica el bug exactamente**. Si se "arregla", el port deja de ser
bit-exacto con el original y el harness diferencial falla. Está escrito así
en `mp_simulate.c`:

```c
res_ratio = MP_MIN(res_ratio, res_ratio_max);
com_ratio = MP_MIN(com_ratio, com_ratio_max);

/* QUIRK (simulate.cpp:644): BUG DEL UPSTREAM. ... */
res_ratio = MP_MIN(ind_ratio, ind_ratio_max);
```

En el harness (sección 10.1, caso `valve0`, con la ciudad vacía) se ve el
efecto: la razón residencial valdría `1.3` (el valor por defecto) → `(1.3 - 1)
* 600 = 180`, pero la válvula residencial acaba en **600**, que es lo que
produce la razón industrial recortada a 2.

#### (b) `setValves()` escribe en `miscHist` los índices 1..7 y 10..17

No escribe el 8 ni el 9, y `miscHist[1] = (short)externalMarket` trunca a 16
bits (6.75 → 6) y `miscHist[16] = (short)cityClass` trunca la clase de
ciudad. Son los índices que se reimprimen en la sección 10.1 del harness.

#### (c) `setValves()`: `totalPopLast` antes de recalcular y truncamientos

```cpp
totalPopLast = totalPop;                                     // simulate.cpp:594
totalPop = (short)(normalizedResPop + comPop + indPop);       // simulate.cpp:595
```

`totalPopLast` guarda el valor **anterior** y `totalPop` se trunca a 16 bits
(100 residentes + 50 comerciales + 40 industriales → `normalizedResPop = 12.5` →
`totalPop = 102`).

#### (d) La tabla de impuestos puede quedar fuera de rango

`short z = min((short)(cityTax + gameLevel), taxMax);` (simulate.cpp:647) con
`taxMax = 20` y una tabla de 21 elementos. Si `cityTax + gameLevel` desborda
a negativo, `z` es negativo y el upstream **lee fuera de la tabla**
(comportamiento indefinido). En el port el índice se acota al rango válido de
la tabla y la diferencia queda documentada; con los valores que produce la
interfaz (`cityTax` entre 0 y 20) la diferencia **no se produce nunca**.

#### (e) Los rangos de las válvulas no son todos 2000

`RES_VALVE_RANGE = 2000`, `COM_VALVE_RANGE = 1500` e `IND_VALVE_RANGE = 1500`
(micropolis.h:259-261). El port los define en `include/mp_types.h`
(`MP_RES_VALVE_RANGE`, `MP_COM_VALVE_RANGE`, `MP_IND_VALVE_RANGE`).

#### (f) `collectTax()` mezcla `Quad` y `float` (simulate.cpp:866-869)

```cpp
policeFund = (long)policeStationPop * 100;
fireFund   = (long)fireStationPop * 100;
roadFund   = (long)((roadTotal + (railTotal * 2)) * RLevels[gameLevel]);
taxFund    = (long)((((Quad)totalPop * landValueAverage) / 120) * cityTax * FLevels[gameLevel]);
```

El orden importa: `((totalPop * landValueAverage) / 120)` es aritmética
**entera de 32 bits** (`Quad` es `long`, 32 bits con `-m32`), `* cityTax`
también es entera, y **solo** la multiplicación final por `FLevels[gameLevel]`
(`float`) es en coma flotante, con truncado al convertir a entero. En `roadFund`
la suma `roadTotal + railTotal * 2` es entera y se convierte a `float` **antes**
de multiplicar por `RLevels[gameLevel]`. El port reproduce las dos mezclas
exactamente; en la aritmética entera de 32 bits el producto se calcula en
`uint32_t` para que el desbordamiento esté definido y dé los mismos bits que
el `long` de 32 bits del original.

`collectTax()` empieza con `cashFlow = 0` y hace `z = cityTaxAverage / 48;
cityTaxAverage = 0;` antes de nada (el valor de `z` no se usa: el propio
upstream lo admite con un `@todo`). Si `totalPop > 0` hace
`cashFlow = (short)(taxFund - (policeFund + fireFund + roadFund))` y llama a
`doBudget()`, que reparte el presupuesto y **mueve el dinero**.

#### (g) `clearCensus()` no limpia los mapas de efecto (simulate.cpp:674)

```cpp
fireStationMap.clear();
//fireStationEffectMap.clear(); // Added in rev293   <-- simulate.cpp:699
policeStationMap.clear();
//policeStationEffectMap.clear(); // Added in rev293  <-- simulate.cpp:701
```

Los dos mapas de efecto están **comentados** en el upstream: `clearCensus()`
limpia `fireStationMap` y `policeStationMap` y **no** sus copias de efecto. El
port lo replica y el harness lo comprueba imprimiendo el hash de los cuatro
mapas tras el limpiado (los de efecto conservan su contenido).

Además, `clearCensus()` **no** pone a cero `totalPop` ni `totalZonePop`: solo
los 20 contadores de población, edificios y zonas, más
`powerStackPointer = 0` ("Reset before Mapscan"). El harness lo hace visible:
tras `clearCensus()` el `total_pop` sigue valiendo lo que valía.

#### (h) `take10Census()` / `take120Census()`: los máximos se calculan durante el desplazamiento

```cpp
for (x = 118; x >= 0; x--) {            // simulate.cpp:724
    resHist10Max = max(resHist10Max, resHist[x]);   // se calcula ANTES de desplazar
    ...
    resHist[x + 1] = resHist[x];
```

`take120Census()` usa `for (x = 238; x >= 120; x--)` (simulate.cpp:801). Los
historiales tienen 480 muestras, pero `initSimMemory()` solo limpia las 240
primeras.

En `take10Census()`: `crimeRamp += (crimeAverage - crimeRamp) / 4` es división
**entera** (simulate.cpp:747), `crimeHist[0] = min(crimeRamp, (short)255)` y
`x = (cashFlow / 20) + 128` con `moneyHist[0] = clamp(x, 0, 255)`. Los topes
de hospital e iglesia comparan con `resPopScaled = resPop >> 8` y
`faithfulPop = resPopScaled + faith`.

#### (i) `initSimMemory()` (simulate.cpp:389)

Llama a `setCommonInits()`, pone los historiales a cero **excepto
`moneyHist[x] = 128`** (y solo las 240 primeras muestras), y al final
`powerStackPointer = 0; doPowerScan(); newPower = true; initSimLoad = 0;`.
También `externalMarket = 6.0` y `disasterEvent = SC_NONE; scoreType =
SC_NONE;`.

#### (j) `decTrafficMap()` recorre el MUNDO y `decRateOfGrowthMap()` los BLOQUES

`trafficDensityMap` es un `Map<Byte, 2>`: el recorrido va en **coordenadas de
mundo** (`worldGet`/`worldSet`) dando saltos de 2 en 2. `rateOfGrowthMap` es un
`Map<short, 8>`: el recorrido va en **coordenadas de bloque**
(`get`/`set`), es decir 15 x 13 bloques. `decRateOfGrowthMap()` usa
`clamp(z, (short)-200, (short)200)`, de modo que el truncamento a 16 bits
importa.

#### (k) `updateFundEffects()` (simulate.cpp:894)

```cpp
roadEffect = (short)((float)roadEffect * (float)roadSpend / (float)roadFund);
```

El producto y el cociente son en `float` (con `-msse2 -mfpmath=sse` la
referencia y el port evalúan en precisión simple) y el resultado se **trunca a
`short`** antes de guardarlo en el `Quad` que es `roadEffect`. Solo se
recalcula si el fondo correspondiente es `> 0`. Al final, `mustDrawBudget = 1`.

#### (l) `randomRubble()` (micropolis.h:2327)

```cpp
return (RUBBLE + (getRandom16() & 3)) | BULLBIT;
```

Es la única de las trece funciones que **consume PRNG**, así que el harness la
compara con la semilla fija: ocho llamadas seguidas y el estado final del
generador.

### 6.5 Quirks replicados en los efectos por tile (`simulate.cpp`) y en `traffic.cpp`

#### (a) `getBoatDistance()` necesita la posición del barco

`getBoatDistance()` (simulate.cpp:1250) recorre la lista de sprites buscando un
barco y devuelve la distancia Manhattan entre su punto «caliente» y el centro
del tile:

```cpp
int mx = pos.posX * 16 + 8;
int my = pos.posY * 16 + 8;
sprDist = absoluteValue(sprite->x + sprite->xHot - mx)
        + absoluteValue(sprite->y + sprite->yHot - my);
```

El port no tiene sprites, pero modela la **existencia y la posición** del
barco (`ship_sprite_active`, `ship_sprite_x`, `ship_sprite_y` en `MpSim`),
porque el resultado **es observable**: en `doBridge()` (simulate.cpp:1192) la
comparación

```cpp
if (getBoatDistance(pos) < 300 || (!(getRandom16() & 7))) {
```

cortocircuita el `getRandom16() & 7`: con un barco cerca **no** se consume
PRNG y sin barco **sí**. Con la distancia siempre a 99999 (lo que se hacía
antes) el puerto consumía un dado de más por cada puente cercano al puerto.

El punto caliente del barco es `(x * 16 + 1, y * 16)`: `makeShipHere()`
(sprite.cpp:1900) crea el sprite en `(x << 4) - 47` y el sprite del barco tiene
`xHot = 48` e `yHot = 0` (sprite.cpp:163-170).

#### (b) La EXISTENCIA de un sprite es observable: consume PRNG

El sistema de sprites **no está portado**, pero su *existencia* sí es observable,
porque `getSprite(tipo)` acorta un `&&` y con ello cambia el número de tiradas
del PRNG:

```cpp
SimSprite *Micropolis::getSprite(int type) {
    SimSprite *sprite = globalSprites[type];
    if (sprite == NULL || sprite->frame == 0) return NULL;   // sprite.cpp:333
    return sprite;
}
```

Y `initSprite()` da `frame != 0` al sprite recién creado (tren: `frame = 1`,
sprite.cpp:159; barco: `frame = 3/7/5/1`, sprite.cpp:172-178; monstruo y
tornado: `frame = 10/7/4/1`, sprite.cpp:198-205).

La clave es que **el motor nunca actualiza los sprites**: `moveObjects()`
(sprite.cpp:548), que es lo único que mueve y borra sprites, lo llama el
*front-end* (`main.cpp:412` y `main.cpp:422`), no el motor. Por tanto, dentro
del motor un sprite creado ya no se borra nunca y `getSprite()` deja de
devolver NULL **para siempre**.

Casos donde esto cambia el consumo de PRNG (replicados con cuatro banderas en
`MpSim`: `train_sprite_active`, `ship_sprite_active`, `monster_sprite_active`
y `tornado_sprite_active`):

| Sitio | Upstream | Efecto |
|---|---|---|
| `generateTrain()` (sprite.cpp:1833) | `totalPop > 20 && getSprite(SPRITE_TRAIN) == NULL && getRandom(25) == 0` | Tras crear el **primer** tren, las vías siguientes **ya no** consumen `getRandom(25)` |
| `doSpecialZone()` (simulate.cpp:1594) | `if (powerOn && getSprite(SPRITE_SHIP) == NULL) generateShip();` | Tras crear el **primer** barco, `generateShip()` ya no se llama y sus cuatro `getRandom16() & 3` dejan de consumirse |
| `makeMonster()` (sprite.cpp:1912) | `if (sprite != NULL) { ...; return; }` | El segundo monstruo **no** consume PRNG ni envía el aviso |
| `makeTornado()` (sprite.cpp:1991) | `if (sprite != NULL) { sprite->count = 200; return; }` | El segundo tornado **no** consume PRNG ni envía el aviso |

Este detalle es el que hacía divergir los escenarios 6 (Detroit), 7 (Boston) y
8 (Río): son las ciudades con vías férreas y población suficiente
(`totalPop > 20`), y el puerto consumía un `getRandom(25)` de más por cada vía.

#### (c) `generateShip()` tira cuatro dados; `generatePlane()` y `generateCopter()` no

Solo `generateShip()` (sprite.cpp:1853) tira del dado: cuatro veces
`getRandom16() & 3` para elegir por dónde aparece el barco. `makeShipHere()`
crea el sprite y no consume azar. `generatePlane()` y `generateCopter()` no
consumen PRNG en absoluto (pero sí crean su sprite, lo que bloquea al
siguiente avión o helicóptero: irrelevante para el PRNG).

#### (d) `doFire()` no propaga el fuego a las zonas sin `BURNBIT`

`doFire()` (simulate.cpp:1280) intenta encender los cuatro vecinos: la tirada
`getRandom16() & 7` se hace **siempre**, tanto si el vecino está dentro del
mapa como si no (consumo de PRNG independiente del terreno). Si el vecino tiene
`BURNBIT` y es una zona, se llama a `fireZone()` y luego se le pone un tile de
fuego.

#### (e) `fireZone()` reduce el crecimiento y hace la zona aplastable

`fireZone()` (simulate.cpp:1343) baja el `rateOfGrowthMap` en 20 (acotado a
±200) y pone `BULLBIT` en los tiles de la zona con valor ≥ `ROADBASE`. El
tamaño del rectángulo depende del tipo de zona: 2×2 para las normales, 4×4 para
las especiales y 5×5 para el aeropuerto (`PORTBASE`).

#### (f) `doSpecialZone()` solo reacciona al tile CENTRO de cada edificio

`doSpecialZone()` (simulate.cpp:1431) se llama desde `doZone()` para los tiles
del rango `PORTBASE < tile < CHURCH1BASE`, y su `switch` solo tiene casos para
los tiles **centro** (`POWERPLANT`, `NUCLEAR`, `FIRESTATION`, `POLICESTATION`,
`STADIUM`, `FULLSTADIUM`, `AIRPORT`, `PORT`). Los_FLAG`, `BURNBIT` y `CONDBIT`
de los tiles que dibuja (`coalSmoke()`, `drawStadium()`, el radar del
aeropuerto) se replican tal cual.

El meltdown nuclear (`doMeltdown()`) usa la tabla `meltdownTable[3] = {30000,
20000, 10000}` indexada por `gameLevel`; el upstream no comprueba el rango y el
port acota el índice a 0..2 (mismo valor para los niveles válidos).

#### (g) `drawStadium()` dibuja 4×4 tiles y pone `ZONEBIT | PWRBIT` en el centro

`drawStadium()` (simulate.cpp:1610) escribe `z - 5` .. `z - 1` en un
rectángulo 4×4 (de `center - 1` a `center + 2`) con `BNCNBIT`, y marca el
centro con `ZONEBIT | PWRBIT`. El upstream escribe **sin comprobar los
límites**; el port los comprueba (mismo resultado dentro del mapa).

#### (h) `traffic.cpp`: la pila de posiciones y el cortocircuito de `tryGo()`

- `makeTraffic()` devuelve **-1** si no hay carretera en el perímetro, **0** si
  hay carretera pero no se encuentra camino, y **1** si el tráfico es correcto.
- `tryGo()` (traffic.cpp:344) tira `getRandom16() & 3` para elegir entre varias
  salidas, pero si la casilla sorteada no es válida **avanza a la siguiente**
  (`directions[i] == DIR2_INVALID` → `i = (i + 1) & 3`). Como el dado tiene 4
  valores y hay 4 direcciones, el bucle siempre termina.
- `tryDrive()` apila la posición **cada dos pasos** (`if (dist & 1)`), de modo
  que la pila contiene la mitad de las posiciones recorridas.
- En un callejón sin salida, `tryDrive()` hace `dist += 3` (penalización) y
  retrocede en la pila; si el puntero de pila llega a cero, se rinde y devuelve
  0.
- `addToTrafficDensityMap()` suma 50 por posición visitada, satura en 240 y
  guarda las coordenadas extremas del tráfico denso.

Las pilas (`curMapStackXY` y `powerStackXY`) son **miembros de la clase
`Micropolis`** en el original, así que en el port viven en `MpSim` (no como
`static` de fichero, que las compartiría entre instancias).

### 6.6 Quirks replicados en `fileio.cpp` (guardar/cargar ciudad y escenarios)

#### (a) El formato de fichero intercambia los bytes de cada `short`

El upstream define `IS_INTEL 1` **incondicionalmente** (micropolis.h:116), así que
las macros `SWAP_SHORTS` / `HALF_SWAP_LONGS` de `fileio.cpp:75-150` están
activas en cualquier plataforma:

- `load_short()` (fileio.cpp:161) intercambia los bytes de cada `short` leído.
- `save_short()` (fileio.cpp:184) intercambia los bytes de cada `short`
  escrito, y los vuelve a intercambiar para dejar el buffer en orden nativo.
- `HALF_SWAP_LONGS()` (fileio.cpp:113) intercambia las **dos mitades de 16
  bits** de un `long` de 32 bits (no los bytes). Se usa en los valores sueltos
  de la cabecera y del pie (fondos, `cityTime`, porcentajes de presupuesto…),
  no en los historiales.

En disco, por tanto, los `short` van en **big-endian** y los `long` con las
mitades de 16 bits intercambiadas. El port lo replica bit a bit en
`src/core/mp_fileio.c` (`mp_swap_shorts()`, `mp_half_swap_long()`), y la
sección 13.1 del harness lo verifica comparando el hash del fichero guardado.

#### (b) Los historiales no se inicializan al cargar

`initMapArrays()` (allocate.cpp:75-96) reserva los historiales con `newPtr()`
— es decir, `malloc()` sin limpiar — y `initSimMemory()` solo los pone a cero
cuando `initSimLoad == 2` (ciudad nueva). Al cargar una ciudad o un escenario
(`initSimLoad == 1`) los historiales conservan **basura de heap**.

Eso hace que el fichero guardado dependa del contenido previo de la memoria y
que dos ejecuciones den ficheros distintos. El upstream es no determinista
aquí; el port y la referencia del harness se ponen de acuerdo **poniendo a
cero** los siete historiales antes de generar el mapa
(`ref_zero_histories()` en `tests/ref_main.cpp`, y el equivalente en el lado
C). Es la única desviación knowingly del port en esta sección, y está
documentada en el propio harness.

#### (c) `randomlySeedRandom()` siembra con el reloj

`Micropolis::randomlySeedRandom()` (random.cpp:155-164) siembra el PRNG con
`gettimeofday()` / `GetTickCount()`. La llama `initWillStuff()`, y tanto
`loadFile()` como `loadScenario()` llaman a `initWillStuff()`: cargar un
escenario dejaba el motor **no determinista**.

Decisión del port: `mp_randomly_seed_random()` (src/core/mp_rand.c) usa una
semilla fija (`MP_FIXED_RANDOM_SEED`, 0) para que el motor sea reproducible;
la semilla real la elige el cliente con `mp_generate_map(seed)`. Para que la
referencia sea comparable, `tools/patch_ref_random.py` parchea una **copia**
de `random.cpp` en `build/refsrc/` para que use `seedRandom(0)`. El árbol del
upstream no se toca.



| Módulo C++ | Líneas | Estado |
|---|---|---|
| `random.cpp` | 148 | ✅ Portado y verificado bit a bit |
| `map_type.h` (Map) | 170 | ✅ Portado |
| `position.cpp` | 197 | ✅ Portado (quirks incluidos) |
| `allocate.cpp` | 133 | ✅ Portado |
| `generate.cpp` (terreno) | 612 | ✅ Portado y verificado bit a bit |
| `scan.cpp` | 504 | ✅ Portado y verificado bit a bit |
| `zone.cpp` | 823 | ✅ Portado y verificado bit a bit |
| `animate.cpp` | 219 | ✅ Portado (tabla generada) |
| `simulate.cpp` (fases) | 1340 | ✅ Portado y verificado bit a bit (ciclo completo de 16 fases) |
| `evaluate.cpp` | 469 | ✅ Portado y verificado bit a bit |
| `budget.cpp` | 241 | ✅ Portado y verificado bit a bit |
| `update.cpp` (cabeceras) | 155 | ✅ Portado y verificado bit a bit |
| `connect.cpp` | 602 | ✅ Portado y verificado bit a bit |
| `traffic.cpp` | 411 | ✅ Portado y verificado bit a bit (`src/core/mp_traffic.c`) |
| `power.cpp` | 185 | ✅ Portado y verificado bit a bit |
| `disasters.cpp` | 339 | ✅ Portado y verificado bit a bit (sección 12 del harness) |
| `message.cpp` | 473 | ✅ Portado y verificado bit a bit |
| `tool.cpp` | 1289 | ✅ Portado y verificado bit a bit |
| `fileio.cpp` | 523 | ✅ Portado y verificado bit a bit (sección 13: ida y vuelta + 8 escenarios) |
| `cellengine.cpp` | 4776 | ⬜ Pendiente |
| `sprite.cpp` | 1588 | ⬜ No portado (lo mueve el front-end original). El motor solo necesita modelar la **existencia** de los sprites, porque es observable (§6.5) |
| `CellEngine` (ruletables) | 6565 | ⬜ Pendiente (datos) |
| **Cliente SDL2** (`src/ui`) | 1136 | ✅ Herramientas, bulldozer, escenarios, guardar/cargar, HUD en español |

### Verificación ejecutada

`tools/verify.sh` (dentro del contenedor) ejecuta las seis comprobaciones:

1. **Pruebas unitarias** de los mapas por bloques (`make unit`).
2. **Atlas de tiles**: los 1024 PNG sueltos coinciden con el atlas.
3. **Paridad bit a bit** en 4 semillas (12345, 777, 20240101, 42): coinciden
   la secuencia del PRNG, `get_random` en rango, el **hash de los 12.000 tiles
   del mapa generado**, los 15 contadores de estado, los **6 mapas de
   densidad** y el **desarrollo de una zona** (hash del mapa tras `doZone`,
   vecindario 3×3 y población). La **sección 7** añade el estado inicial
   (72 campos), `evalInit()`, `cityEvaluation()` sin población, la ruta
   manual de evaluación (puntuación, votos, orden de problemas y estado del
   PRNG) y tres escenarios de presupuesto (financiación completa, fondos
   insuficientes y petición desde el menú). La **sección 8** (herramientas
   del jugador) y la **sección 9** (red eléctrica, avisos, escenarios e
   inundaciones) se detallan más abajo. La **sección 10** (núcleo de
   `simulate.cpp`: válvulas de demanda, censo, impuestos y financiación,
   decaimiento de tráfico y de crecimiento, memoria de simulación, carga de
   ciudad y escombros aleatorios) se detalla más abajo también. La
   **sección 13** (guardar, cargar y los ocho escenarios) se detalla más abajo.
4. **Cliente SDL2** arranca en headless y genera una captura del render.
5. **Prueba de humo del cliente** (`--selftest`): coloca una carretera y una
   zona con la API del ratón, pasa el bulldozer y guarda y recarga la ciudad.
6. **Escenario desde la línea de comandos**: `--scenario 6` carga Detroit y
   genera su captura.

Estado actual: **todo correcto**.

### Sección 8 del harness: herramientas del jugador

La sección 8 compara el comportamiento de `tool.cpp` y `connect.cpp` entre el
port y la referencia. Cada bloque usa un simulador **nuevo** (las
herramientas modifican el mapa, los fondos y el PRNG) con el terreno
determinista de la semilla, `total_funds = 50000` y la herramienta aplicada en
la casilla (60, 50). De cada caso se imprime el **resultado**, los **fondos**,
el **hash de los 12.000 tiles** y el estado del **PRNG** (`next_random`), que
es lo que detecta el consumo de azar de `putDownPark()` (su `getRandom(4)` es
INCLUSIVO, tool.cpp:246).

| Caso | Qué ejercita |
|---|---|
| `tool_*` (20 herramientas) | Una prueba por herramienta del upstream, sobre el terreno generado: `residential`, `commercial`, `industrial`, `firestation`, `policestation`, `query`, `wire`, `bulldozer`, `railroad`, `road`, `stadium`, `park`, `seaport`, `coalpower`, `nuclearpower`, `airport`, `network`, `water`, `land`, `forest`. |
| `clean_*` (10 edificios) | Los mismos edificios sobre **terreno limpio**: es lo único que ejercita de verdad `putBuilding()` (tool.cpp:609), el bit `ZONEBIT` del centro, el `ANIMBIT` de la central nuclear (tool.cpp:1249) y `checkBorder()` (tool.cpp:567). Sin esta limpieza, las herramientas de edificio devuelven siempre `TOOLRESULT_NEED_BULLDOZE`. |
| `drag_road` | `toolDrag()` (tool.cpp:1516) en el caso general: los dos ejes cambian y se reparten los sub-pasos (`numSubsteps = min(dx, dy)`). |
| `drag_rail` | `toolDrag()` en el camino horizontal. |
| `drag_wire` | `toolDrag()` en el camino vertical. |
| `bulldozer_zone` | `zonePlop()` + `doTool(BULLDOZER)`: `checkSize()`, `checkBigZone()`, `putRubble()` y el consumo de PRNG de los escombros. |
| `bulldozer_road` | `layDoze()` (connect.cpp:211) sobre una carretera: el tile pasa a DIRT y cuesta 1. |
| `bulldozer_bridge` | La rama del agua de `layDoze()`: un puente se convierte en RIVER. |
| `road_bridge` | La rama del agua de `layRoad()` (connect.cpp:272): con una carretera al lado se construye un puente vertical (VBRIDGE) y cuesta 50 en vez de 10. |
| `needbulldoze_zone`, `needbulldoze_airport` | El caso `TOOLRESULT_NEED_BULLDOZE`: el solar se ensucia con un tile de carretera (66), que no es DIRT y que `tally()` (tool.cpp:527) no puede nivelar. |
| `nomoney_road` | El camino `TOOLRESULT_NO_MONEY` (-2) de `modifyIfEnoughFunding()` (tool.cpp:144): el mapa no se modifica. |

Las líneas `toolext_church_*` y `toolext_hospital_*` (extensión del port) van a
la **stderr** y solo las imprime el lado C: ver §6.2.

### Sección 9 del harness: red eléctrica, avisos, escenarios e inundaciones

La sección 9 compara los tres módulos portados en este lote. Los dos lados
imprimen **exactamente las mismas líneas**, en el mismo orden y con el mismo
formato.

| Prueba | Qué ejercita | Líneas |
|---|---|---|
| `power_*` | `doPowerScan()` (power.cpp:115): se limpian los solares de una central de carbón y otra nuclear, se colocan con `doTool()` y se pasan por `doZone()` (que es lo que incrementa `coalPowerPop`/`nuclearPowerPop` y las apila en la pila eléctrica), y luego se escanea la red. Se imprime el hash de `powerGridMap`, las dos poblaciones, el puntero de la pila, los fondos, el estado del PRNG y los avisos emitidos. | 8 |
| `msg_t*` | `sendMessages()` (message.cpp:77) con `cityTime` = 3, 17, 33 y 49: los cuatro valores que pide el enunciado. Ninguno cae en una rama del `switch (cityTime & 63)`, así que comprueban el resto del módulo (el cálculo de `totalZonePop`, el bloque de escenario y `checkGrowth()`). | 36 |
| `msg_case*` | Barrido por las **19 ramas** del `switch (cityTime & 63)`: casos 1, 5, 10, 14, 18, 22, 26, 28, 30, 32, 35, 42, 45, 48, 51, 54, 57, 60 y 63. Cada rama se dispara con su propio montaje (zonas a cero o 60 residentes en zonas) y se imprime el número de aviso emitido, los topes de crecimiento y `cityPopLast` (que revela qué ramas han ejecutado `checkGrowth()`). | 76 |
| `msg_growth*` | `checkGrowth()` (message.cpp:240) con `cityTime` = 4, 32 y 48 (los que cumplen `(cityTime & 3) == 0`): cambio de clase de ciudad → aviso `MESSAGE_REACHED_CITY` (36) **una sola vez**; la segunda llamada ya no avisa porque `categoryLast` coincide. | 15 |
| `msg_else*` | Las ramas `else` de los topes de crecimiento (casos 26, 28 y 30) con las condiciones **falsas**: el tope se pone a 0 y no hay aviso. | 12 |
| `score_*` | `doScenarioScore()` (message.cpp:303) para los ocho escenarios: Dullsville (ganado y perdido), San Francisco (ganado y perdido), Hamburgo, Berna, Tokio, Detroit, Boston y Rio. Se imprime el aviso emitido (47 = ganado, 48 = perdido) y el estado (`cityScore`, `cityYes`, `cityClass`). | 50 |
| `flood3*`, `flood0*`, `flood3x*` | `doFlood()` (disasters.cpp:375): inundación en curso (1 llamada), inundación terminada (16 llamadas, que ejecutan la rama del 1/16) e inundación en curso con un vecino de cada tipo inundable (tierra, quemable y bosque; 8 llamadas). Se imprime el hash del mapa, el estado del PRNG y los cinco tiles implicados. | 9 |

**Avisos: cómo se comparan.** `sendMessage()` es un callback puro, así que en
la referencia headless el aviso se pierde (`callbackHook` es NULL). Para poder
comparar la **secuencia** de avisos, el lado C++ instala un `callbackHook`
propio que captura los `callback("update", "sdddbb", "message", ...)` y el
lado C lleva un contador simple equivalente (`mp_message_log_count()` /
`mp_message_log_last()`). No se añade ningún campo a `MpSim`: el upstream no
guarda estado de los avisos.

**`message_number` no se imprime.** El campo `messageNumber` existe en la
clase `Micropolis` (micropolis.h:2530) pero el upstream **nunca lo escribe**:
su valor es indeterminado en la referencia, así que no se puede comparar y no
aparece en ninguna de las dos salidas.

### Sección 10 del harness: núcleo de la simulación (`simulate.cpp`)

La sección 10 compara las trece funciones portadas de `simulate.cpp`. Cada
bloque usa un simulador **nuevo**, porque estas funciones mutan el estado (y
`setValves()` lee el historial del mes anterior, que `take10Census()` desplaza).
Los dos lados imprimen **exactamente las mismas líneas**, en el mismo orden y
con el mismo formato.

| Prueba | Qué ejercita | Líneas |
|---|---|---|
| `valve0`..`valve3` | `setValves()` (simulate.cpp:546) con cuatro ciudades: vacía (0/0/0), pequeña (100/50/40), mediana (1000/800/600) y grande (8000/4000/3000). Cada caso cambia el nivel de juego, el impuesto y los topes de crecimiento (`resCap`/`comCap`/`indCap`), y escribe el historial del mes anterior. Se imprimen las tres válvulas, `totalPop` y `totalPopLast`, los topes, `valveFlag`, el mercado exterior (patrón de bits de `float`) y los 13 índices de `miscHist` que escribe la función (1..7 y 12..17). Aquí se ve el **bug de `simulate.cpp:644`**: la válvula residencial la manda la razón industrial. | 92 |
| `census0`, `census1` | `clearCensus()` (simulate.cpp:674), `take10Census()` (simulate.cpp:712) y `take120Census()` (simulate.cpp:789). Se llenan los contadores, los mapas de bomberos y policía **y sus mapas de efecto** antes de limpiar, y se imprime el hash de los cuatro mapas después: los dos mapas de efecto **conservan** su contenido (el upstream tiene sus `clear()` comentados). Se imprimen los 20 contadores que se ponen a cero, `totalPop` (que **no** se pone a cero), el puntero de la pila, las muestras de las gráficas, los topes de hospital e iglesia y las rampas de crimen y contaminación. | 80 |
| `tax0`, `tax1` | `collectTax()` (simulate.cpp:838) y `updateFundEffects()` (simulate.cpp:894). El primer caso es una ciudad con poblacion (se reparten impuestos y presupuesto: `doBudget()` mueve el dinero) y el segundo una ciudad vacía (la rama "no vive nadie aquí", que solo reinicia los efectos). Se imprimen los cuatro fondos, el flujo de caja, los valores de financiación y los efectos antes y después de `updateFundEffects()`. | 30 |
| `decay_*` | `decTrafficMap()` (simulate.cpp:327) y `decRateOfGrowthMap()` (simulate.cpp:359) sobre los mapas llenos con un patrón que cubre todas las ramas (0, ≤ 24, > 200, y el recorte a ±200). Se imprime el hash de los dos mapas. | 2 |
| `initsim_*` | `initSimMemory()` (simulate.cpp:389): los historiales (que se limpian **excepto** `moneyHist = 128`, y solo las 240 primeras muestras), las rampas, la población, las válvulas, los topes, el mercado exterior, el evento de desastre, el puntero de la pila, `initSimLoad` y `newPower`. | 23 |
| `load_*` | `simLoadInit()` (simulate.cpp:426): se rellena a mano `miscHist` (en la referencia C++ se reserva con `malloc` y su contenido inicial es indeterminado) y se comprueba la restauración de las poblaciones, las válvulas, los promedios, el nivel de juego, la clase de ciudad, la puntuación, el impuesto medio, los efectos, el escenario (con sus esperas) y el mapa de la red eléctrica. | 28 |
| `rubble*` | `randomRubble()` (micropolis.h:2327): ocho escombros aleatorios con la semilla fija y el estado final del PRNG. | 9 |

**Historiales indeterminados en la referencia C++.** Los historiales se
reservan con `malloc` (`Micropolis::newPtr()`, stubs.cpp:186), de modo que su
contenido inicial es **indeterminado** en la referencia. La sección 10 rellena
a mano las 240 muestras que leen `take10Census()` (índices 0..118) y
`take120Census()` (120..238) en los dos lados; sin eso la comparación no sería
reproducible.

> Matiz: `newPtr(HISTORY_LENGTH)` reserva **bytes**, así que en la referencia
> cada historial tiene 240 `short`, no 480 (ver §6.1(a-bis)). `initSimMemory()`
> pone a cero los 240, es decir, **todo** el array: no queda basura. El
> relleno manual de la sección 10 es por tanto redundante pero inofensivo.

### Sección 11 del harness: el CICLO COMPLETO de simulación

La sección 11 es la prueba de fuego del port: construye una ciudad pequeña y
ejecuta el **ciclo real de 16 fases** (`simFrame()` → `simulate()`) durante
**8000 frames = 550 meses** de tiempo de juego, y compara el mapa de tiles,
los **13 mapas** de la simulación, **36 contadores** de estado, el estado del
**PRNG** y la **secuencia de avisos**.

Con una sola sección se ejercitan de golpe: `mapScan()`, `doRoad()`,
`doRail()`, `doRadTile()`, `doBridge()`, `doFire()`, `fireZone()`, `doZone()`,
`doSpecialZone()`, `setValves()`, `clearCensus()`, `take10Census()`,
`take120Census()`, `collectTax()`, `cityEvaluation()`, `decTrafficMap()`,
`decRateOfGrowthMap()`, `sendMessages()`, `doPowerScan()`,
`pollutionTerrainLandValueScan()`, `crimeScan()`, `populationDensityScan()` y
`fireAnalysis()`.

**Ciudad de prueba.** 8 zonas (5 residenciales, 2 comerciales, 1 industrial), una
central de carbón, un cuerpo de bomberos, una comisaría y un estadio, sobre un
solar despejado. Tres detalles del upstream condicionan el trazado:

1. **Las carreteras NO conducen electricidad.** El upstream solo pone `CONDBIT`
   en las líneas de alta tensión (connect.cpp:321-535), de modo que sin líneas
   la red no llega a ninguna zona y `doResidential()` no desarrolla nada
   (`zscore = -500` sin corriente, zone.cpp:568).
2. **La intersección de carreteras (tile 76) rompe la red.** `connect.cpp` no
   tiene caso para ese tile, así que la línea no se puede colocar ahí y la red
   queda partida en dos.
3. **Las zonas necesitan carretera adyacente** (`findPerimeterRoad()`), y esa
   carretera tiene que ser *la misma* fila que la línea eléctrica.

**Desastres desactivados en la sección 11.** `doDisasters()` (disasters.cpp:82)
consume PRNG, así que en la sección 11 se pone `enable_disasters = false` en los
dos lados para aislar el resto del ciclo. `disasters.cpp` **sí** está portado
(ver la sección 12), pero se deja desactivado aquí a propósito.

**Traza por frame.** Con la variable de entorno `MP_SIM_TRACE=1` los dos
binarios imprimen, frame a frame, el hash del mapa, los contadores de
población, el estado del PRNG y el hash de los 13 mapas. Con eso se localizó
el bug de la lectura fuera de rango (ver §6.1(a)): la divergencia se
manifestaba en el **frame 1497**, con todos los hashes idénticos y **solo**
`next_random` distinto — la firma de un consumo de PRNG distinto.

Herramientas de diagnóstico:

| Script | Para qué |
|---|---|
| `tools/check_sim11.sh [semilla...]` | Compara la sección 11 contra la referencia. |
| `tools/flaky_check.sh [semilla] [n]` | Repite la comparación n veces para detectar comportamiento no determinista. |
| `tools/determinism.sh <binario> [semilla] [n]` | Comprueba que un binario da la misma salida n veces. |
| `tools/ref_selfdiff.sh [semilla]` | Compara dos ejecuciones de la referencia y localiza el primer frame que difiere. |
| `tools/trace_divergence.sh [semilla]` | Localiza el primer frame en el que el port difiere de la referencia. |

### Sección 12 del harness: desastres

La sección 12 dispara **cada desastre por separado** sobre un simulador nuevo
(los desastres modifican el mapa, el PRNG y el contador de inundación), con el
terreno determinista de la semilla y el PRNG reiniciado a la misma semilla. Se
imprime el hash del mapa, el estado del PRNG, el contador de inundación y la
secuencia de avisos.

| Caso | Qué ejercita |
|---|---|
| `dis_setfire` | `setFire()` (disasters.cpp:275): dos tiradas y encendido condicional. |
| `dis_makefire` | `makeFire()` (disasters.cpp:294): hasta 40 intentos con dos tiradas cada uno. |
| `dis_earthquake` | `makeEarthquake()` (disasters.cpp:247): `strength` candidatos y 3/4 escombros + 1/4 fuego. |
| `dis_flood` | `makeFlood()` (disasters.cpp:336): inunda **un** tile y pone `floodCount = 30`. |
| `dis_firebombs` | `makeFireBombs()` (disasters.cpp:233) y `fireBomb()` (disasters.cpp:223). |
| `dis_monster` | `makeMonster()` (sprite.cpp:1912): 300 intentos buscando un río. |
| `dis_tornado` | `makeTornado()` (sprite.cpp:1991). |
| `dis_disasters` | `doDisasters()` (disasters.cpp:82): el despachador con su tabla de probabilidades. |
| `disc_1`..`disc_8` | `scenarioDisaster()` (disasters.cpp:148) para los ocho escenarios. |

Para que el terremoto y los incendios tengan tiles que destruir, el test
rellena un rectángulo de 40×40 con tiles residenciales (`RESBASE + 1`): el
terreno generado no tiene ninguna zona y `vulnerable()` (disasters.cpp:320)
solo acepta tiles entre `RESBASE` y `LASTZONE` que no sean centro de zona.

### Sección 13 del harness: guardar, cargar y los ocho escenarios

La sección 13 exercise `fileio.cpp` (`mp_save_file()`, `mp_load_file()`,
`mp_load_scenario()`):

- **13.1 Ida y vuelta**: se guarda la ciudad, se compara el **hash del
  fichero** y se vuelve a cargar; se comprueban 24 valores (hash del mapa,
  fondos, tiempo de ciudad, impuesto, velocidad, los tres porcentajes de
  presupuesto, las opciones, el escenario y las seis primeras muestras de los
  historiales). El fichero ocupa 27120 bytes exactos.
- **13.2 Los ocho escenarios**: se carga cada `snro.NNN` (Dullsville, San
  Francisco, Hamburgo, Berna, Tokio, Detroit, Boston y Río) y se imprime el
  hash del mapa, el estado del PRNG, los fondos, el tiempo de ciudad, el
  escenario, el impuesto, el nivel, la velocidad y `initSimLoad`.

Esta sección destapó **cuatro bugs reales** del port, todos documentados:

1. El **orden de bytes** del formato de fichero (ver §6.6(a)).
2. Los **historiales sin inicializar** al cargar (ver §6.6(b)).
3. La **semilla del reloj** en `randomlySeedRandom()` (ver §6.6(c)).
4. La **existencia de los sprites** (tren, barco, monstruo y tornado) como
   puerta del PRNG (ver §6.5(b)) y la **posición del barco**, que decide si
   `doBridge()` consume un dado (ver §6.5(a)).

Los tres primeros afectaban a la sección 13.1; el cuarto hacía divergir los
escenarios 6, 7 y 8 (las ciudades con vías férreas, puerto y población
suficiente).

Herramientas de diagnóstico añadidas para esta sección:

| Script | Qué hace |
|---|---|
| `tools/check_fileio.sh [semilla]` | Ejecuta la sección 13 completa y compara. |
| `tools/compare_city_file.sh` | Diff byte a byte del fichero de ciudad. |
| `tools/check_determinism13.sh [semilla]` | Comprueba que la sección 13 es determinista. |
| `tools/scen_diff.sh <escenario> [n]` | Vuelca el mapa del escenario tile a tile (RAW y FIN) y lista los que divergen. |
| `tools/scen_cols_diff.sh <escenario>` | Traza el barrido del mapa **fila a fila** con las funciones reales del motor y localiza la primera fila divergente. |

### Trampa: compilar mientras otro proceso escribe los mismos ficheros

Durante el port de `zone.cpp` se produjo un fallo muy confuso: el motor en C
devolvía valores distintos de la referencia en puntos donde el port era
correcto. La causa era una **condición de carrera**: el worker que portaba
`zone.cpp` escribía en `include/mp_sim.h` mientras el proceso principal
compilaba y ejecutaba las pruebas. Como `MpMap` (y `MpSim`) viven en las
cabeceras, un cambio a medio escribir deja los `.o` compilados contra un
**layout de struct distinto** → al enlazar, accesos a campos desplazados →
valores absurdos y fallos de segmentación en sitios inexplicables.

Dos contramedidas ya aplicadas:

- El Makefile genera las dependencias de cabeceras (`-MMD -MP`), de modo que
  un cambio en `mp_sim.h` recompila todo lo que lo incluye.
- `tools/verify.sh` empieza con `make clean`, de modo que nunca se enlazan
  objetos de una versión anterior de las cabeceras.

Regla operativa: **no compilar ni ejecutar pruebas mientras un worker está
escribiendo en `include/` o en `src/core/`**. Se compila, se verifica y se
cierra el worker antes de volver a medir.

### Orden de port recomendado

1. `generate.cpp` (terreno) — lo que se ve al arrancar. ✅
2. `scan.cpp` + `zone.cpp` — el corazón del crecimiento de la ciudad. ✅
3. `evaluate.cpp` + `budget.cpp` — paneles y economía. ✅
4. `connect.cpp` — carreteras, vías y electricidad. ✅
5. `power.cpp` + `traffic.cpp` — red eléctrica y tráfico. ✅
6. `tool.cpp` — las herramientas del jugador. ✅
7. `fileio.cpp` — guardar y cargar ciudad. ✅ (sección 13)
8. `message.cpp` + `disasters.cpp` — avisos y desastres. ✅ (sección 12)
9. `cellengine.cpp` — autómata celular (calor, fuego).
10. `sprite.cpp` + `animate.cpp` — animación de tiles y sprites. (`animate.cpp` ✅
    con la tabla generada; `sprite.cpp` no se porta: el motor solo modela la
    *existencia* de los sprites, que es lo observable: ver §6.5)
11. `simulate.cpp` — núcleo de la simulación. ✅ (secciones 10 y 11)

Cada módulo entra con su entrada en el harness diferencial: primero la
paridad, después la funcionalidad.

## 8. Interfaz

Todos los textos están en `src/ui/strings_es.c`. Los locales que trae el
repositorio son solo `en`, `de` y `sv` (`micropolis-java/strings/`); el
español es nuevo.

El cliente (`src/ui/`) habla **solo** con la API pública del motor
(`include/mp_*.h`): nunca toca el estado interno de la simulación.

### Controles

| Entrada | Acción |
|---|---|
| Flechas | Mover la cámara |
| Rueda / `+` `-` | Zoom (1..8) |
| Clic izquierdo | Usar la herramienta seleccionada |
| Clic derecho | Bulldozer (igual que en el original) |
| Arrastrar con el botón izquierdo | Trazar una línea de carretera, vía o línea eléctrica |
| `1`..`9`, `0` y letras | Elegir herramienta (ver la paleta del panel) |
| Mayús + `1`..`8` | Cargar el escenario correspondiente (Dullsville..Río) |
| `Espacio` | Pausar / reanudar la simulación |
| `F1` | Ayuda |
| `F2` / `F3` | Guardar / cargar la ciudad (`--city`) |
| `F4` o `N` | Ciudad nueva con el terreno generado (`--seed`) |
| `Esc` | Salir |

Opciones de la línea de comandos: `--tiles`, `--font`, `--seed`, `--frames`,
`--screenshot`, `--scenario`, `--city`, `--scenarios`, `--selftest`.

### Lo que ya funciona

- Render del mapa con el atlas de 1024 tiles, cámara con zoom y recorte.
- Barra de estado: fecha, fondos, población y velocidad.
- Panel lateral: paleta de herramientas (con la activa resaltada), demanda
  R/C/I, poblaciones y la ficha del tile consultado.
- Colocación de herramientas y bulldozer con el ratón, con arrastre.
- Carga de los ocho escenarios, guardado y cargado de ciudad.
- `--selftest`: prueba de humo sin ventana que coloca una carretera, una zona,
  pasa el bulldozer y guarda y recarga la ciudad.

### Lo que falta

- Ventana de presupuesto (el motor ya calcula impuestos y fondos: falta el
  panel).
- Ventana de evaluación con el historial y los problemas de la ciudad.
- Animación de sprites (el motor no porta `sprite.cpp`: solo se modela la
  existencia de los sprites, que es lo observable; ver §6.5).

## 9. Licencia

El código original es GPL (Micropolis/Open Source City, EA/Maxis). El port
debe conservar la GPL y los avisos de copyright originales.
