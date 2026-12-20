<!-- categoria: Conoce SaguiOS/Sistemas operativos; orden: 14; titulo: Anexo, cómo se programa una GPU de verdad -->
# Anexo, cómo se programa una GPU de verdad

[Español](anexo-gpu.md) · [Português](anexo-gpu_PT.md) · [English](anexo-gpu_EN.md)

> El capítulo 11 explica qué hace una GPU por el escritorio y por los juegos. Este anexo baja un piso: qué hay dentro, cómo le habla el
> driver (órdenes en un anillo, vallas, microcódigo, una tabla de páginas propia, relojes) y por qué, a veces, la CPU gana. Todos los
> ejemplos son del código de SaguiOS. Parte del código vive todavía en la rama de trabajo `v8.5.9r3-gcn3d` (D608 y D618, **experimental**,
> probado en un único portátil real): las citas a esos ficheros llevan número de línea de esa rama.

## 1. Qué hay dentro de una GPU

Una GPU no es «un procesador gráfico»: es una placa (o un trozo del chip de una APU) con **varios motores** que trabajan a la vez y se
reparten el trabajo, cada uno con su propia cola de órdenes:

- **Motor de copia (DMA, en AMD el SDMA).** Mueve bloques de memoria, rellena rectángulos, escribe una palabra. No sabe dibujar, pero
  copia a varios GB/s sin gastar CPU. Es lo que usa el 2D de SaguiOS en las Radeon GCN (`kernel/dispositivos/gcn_sdma.c:165-176`).
- **Motor gráfico (GFX).** Ejecuta triángulos y sombreadores. En AMD lo lleva el **CP** (*command processor*), un microcontrolador que lee
  paquetes y los reparte a la tubería. Las órdenes se llaman paquetes **PM4** (`kernel/inc/gcn_pm4.h:22-24`).
- **Motor de cómputo.** El MEC de AMD, para programas que no dibujan nada. SaguiOS no lo usa: el microcódigo del MEC (256 KB) no se carga
  (D618).
- **Controlador de pantalla (DCE en AMD).** Lee el framebuffer de la memoria y genera la señal de vídeo, sin que ni el SDMA ni el CP
  intervengan. Un driver tiene que saber **qué** controlador está mostrando **qué** superficie antes de escribir sobre ella:
  `gcn_sdma_crtc_mostra` compara tamaño, formato, paso y dirección con lo que la BIOS dejó puesto (`kernel/dispositivos/gcn_sdma.c:56-68`).

**Por qué la CPU no «llama a funciones» de la GPU.** Una llamada a función salta a código que corre en el mismo procesador y comparte su
pila. La GPU es otro procesador, con otro juego de instrucciones y a otra velocidad; la CPU no puede esperarla parada en cada operación.
La forma de hablar es la del capítulo 9: la CPU **escribe órdenes en memoria** y **avisa** con un registro (E/S proyectada en memoria,
MMIO); la GPU las lee por su cuenta (DMA) y, cuando termina, deja una marca. Es un sistema de colas entre dos procesadores, no una llamada.

**La memoria.** Una GPU de sobremesa lleva su propia **VRAM** (memoria de vídeo) y la CPU solo la ve por una ventana del bus (el BAR 0 del
PCI). Una APU (CPU y GPU en el mismo chip, como el portátil de las pruebas) no tiene memoria aparte: la BIOS **roba** un trozo de la RAM
(512 MB en el HP EliteBook 745 G3) y la GPU lo trata como su VRAM (D608, punto 6). Para la GPU esa memoria tiene direcciones propias, las
del **controlador de memoria** (MC): no son las físicas de la CPU. En el 745 G3 la «VRAM» del MC empieza en `0xF4_0000_0000`, mientras que
la CPU ve esa misma memoria robada en la física `0xA000_0000` (D618). Traducir entre los dos mundos es parte del trabajo del driver.

## 2. Anillos de órdenes y vallas

El método universal es un **anillo** (búfer circular) en memoria con dos punteros, y cada uno tiene **un solo escritor**:

- `wptr` (puntero de escritura): lo mueve la **CPU**, que es la productora; lo escribe en un registro de la GPU para avisar.
- `rptr` (puntero de lectura): lo mueve la **GPU**, que es la consumidora, y se lo deja a la CPU en un registro o, mejor, en memoria.

```
   ring (circular, N words)
   +----+----+----+----+----+----+----+----+----+----+
   | P0 | P0 | P0 | P1 | P1 | .. | .. | .. | .. | .. |
   +----+----+----+----+----+----+----+----+----+----+
          ^                   ^
          |                   |
        rptr                wptr
       (GPU)               (CPU)

   CPU:  free = (rptr - wptr - 1) & (N - 1)
         ring[wptr] = word;  wptr = (wptr + 1) & (N - 1)
         NOP ... NOP;  barrier;  WPTR register = wptr
   GPU:  while (rptr != wptr) { run packet; rptr++ }
         FENCE packet: memory[addr] = seq
```

La CPU hace cuatro cosas: mira cuánto hay libre, escribe el paquete en `ring[wptr]` y avanza `wptr`, rellena con `NOP` hasta la alineación,
y pone una barrera de escritura antes de escribir el registro `WPTR`: es el «timbre». La GPU lee paquetes mientras `rptr != wptr`, ejecuta
cada uno y avanza `rptr`. La valla es un paquete más: al llegar a él, el motor escribe un número en memoria.

Esto es el productor y consumidor del capítulo 7 (apartado 1.8), pero **sin semáforos ni cerrojos**: con un único productor y un único
consumidor, y cada puntero con un solo escritor, no hay condición de carrera. La CPU ve un `rptr` que puede estar **atrasado** (la GPU ya
avanzó, pero la CPU no lo ha vuelto a leer), y eso solo la hace prudente: cree que hay menos sitio del que hay. Como el puntero solo
crece, un valor viejo es siempre una **cota por abajo** y es seguro. Así lo aprovecha SaguiOS para no pagar una lectura cara por paquete
(`kernel/dispositivos/acel_gcn_sdma.c:218-221`).

El código real, sin comentarios (`kernel/dispositivos/acel_gcn_sdma.c:275-295`):

```
static uint32_t rptr_lido(void)
{
    uint32_t b = rptr_registro ? rd(SDMA_RB_RPTR) : ler_ctrl(CTRL_RPTR);
    return (b >> 2) & (RING_DW - 1);
}
static uint32_t livre(void) { return (rptr_lido() - wptr - 1) & (RING_DW - 1); }

static void emitir(uint32_t v)
{
    ring[wptr] = v;
    wptr = (wptr + 1) & (RING_DW - 1);
    if (livre_anel) livre_anel--;
}

static void submeter(void)
{
    while (wptr & (SDMA_ALINHA_DW - 1)) emitir(SDMA_NOP);
    hdp_vaciar();
    wr(SDMA_RB_WPTR, wptr << 2);
}
```

Tres detalles que son sistemas operativos puros:

- **El anillo es de tamaño potencia de 2** y los índices se enmascaran (`& (RING_DW - 1)`) en lugar de usar `%`. El anillo del SDMA ocupa
  64 KB, es decir 16 384 palabras (D608, punto 4). Se deja **una palabra siempre libre** (`- 1`) para distinguir «vacío» de «lleno».
- **`hdp_vaciar()` es una barrera.** La CPU escribe el anillo por una vía con combinación de escritura (el HDP, la «vía de datos del
  anfitrión» de la GPU; apartado 4); si no vaciara las escrituras pendientes antes de tocar `wptr`, la GPU podría ver el puntero nuevo y leer
  un anillo viejo. Es el mismo problema de orden de
  memoria del capítulo 7, entre dos procesadores distintos.
- **`rptr` por memoria.** El motor escribe su puntero de lectura en una página de control nuestra (`RPTR_WRITEBACK`, D608) porque leer el
  registro por el bus cuesta un vaciado y una lectura sin caché, de 1 a 2 us (comentario en `kernel/dispositivos/acel_gcn_sdma.c:218-220`).

### 2.1 La valla

¿Cómo sabe la CPU que la GPU terminó? **No lo sabe:** pone una **valla** (*fence*) en el anillo, un paquete que, al ejecutarse, escribe un
número en una dirección de memoria. Cuando ese número aparece, todo lo anterior ha terminado. Es un semáforo que levanta el hardware
(`kernel/dispositivos/gcn_sdma.c:199-207` es el paquete; la espera, `kernel/dispositivos/acel_gcn_sdma.c:334-346`):

```
static bool esperar_valla(uint32_t ms)
{
    uint32_t p[SDMA_PKT_VALLA_DW];
    seq++;
    if (!pacote(p, sdma_pkt_valla(p, mc64(mc_ctrl + CTRL_VALLA * 4), seq))) return false;
    submeter();
    acel_prazo_t pz;
    acel_prazo(&pz, ms);
    while (ler_ctrl(CTRL_VALLA) != seq)
        if (acel_prazo_esgotado(&pz)) { diagnostico("tiempo agotado esperando la valla"); return false; }
    pendente = false;
    return true;
}
```

Es una espera ocupada (capítulo 7, 1.10) con **plazo**: nada de lo que esperaría el kernel a una GPU puede ser infinito, porque una GPU
colgada no avisa (no hay interrupciones en este driver: capítulo 9, «sondeo»). Un número creciente (`seq`) en lugar de un booleano evita
confundir la valla de ahora con la de antes, igual que una marca de tiempo.

**La valla del motor gráfico es más sutil.** En la tubería 3D hay trabajo a medias en muchas etapas y cachés de escritura. El paquete PM4
`EVENT_WRITE_EOP` con `CACHE_FLUSH_AND_INV_TS` escribe el número solo cuando todo lo anterior **terminó y sus cachés se vaciaron a memoria**
(`kernel/dispositivos/gcn_pm4.c:116-126`): si la CPU leyera la imagen justo después de una valla que no vaciara cachés, vería píxeles viejos.

**Los paquetes** son palabras con una cabecera que dice qué orden es y cuánto mide. En el SDMA, el código de la operación va en los 8 bits
bajos, un subcódigo en los siguientes y datos extra en los 16 altos (`SDMA_CABECA`, `kernel/inc/gcn_sdma.h:91`); un `COPY` lineal ocupa 7
palabras (cabecera, bytes, orden de bytes, origen de 64 bits y destino de 64 bits). En PM4 la cabecera lleva un tipo 3 en los 2 bits
altos, la operación en los bits 8 a 15 y el número de palabras en los 14 siguientes (`GCN_PM4`, `kernel/inc/gcn_pm4.h:23`). Cada familia
tiene su propio formato: por eso hay un driver por familia (capítulo 11).

## 3. Microcódigo y firmware

Los motores no son circuitos fijos: el SDMA y el CP son **microcontroladores** (en AMD, «F32») que ejecutan un programa interno, el
**microcódigo**, que interpreta los paquetes del anillo. Ese programa lo carga **el driver** al arrancar, porque así se puede corregir un fallo del motor o ampliarlo repartiendo un fichero nuevo, sin cambiar la placa. Sin él, el anillo se queda sin leer: el motor
«no lee el anillo» (mensaje de la prueba, `kernel/dispositivos/acel_gcn_sdma.c:662-666`).

La carga directa de SaguiOS (D608, punto 3) es: parar el motor (`HALT`), escribir 0 en `SDMA0_UCODE_ADDR`, volcar el programa palabra a
palabra por `SDMA0_UCODE_DATA`, escribir la versión en `ADDR` y arrancar. Como en el arranque (capítulo 2), hay que traerlo de algún sitio antes de que todo esté en marcha: sale del **ramdisk**, que ya está en
memoria cuando arranca el 2D, sin esperar al sistema de archivos (D608, punto 2).

**Nunca se carga a ciegas un fichero que va a ejecutar un procesador con acceso a la memoria.** Antes de tocar la tarjeta, el kernel
analiza la cabecera de 48 bytes (`kernel/dispositivos/gcn_sdma.c:83-115`): el tamaño dicho debe ser el del fichero; la versión de cabecera
la esperada; el bloque de hardware (IP) debe ser el del SDMA de esa familia y no otro; el microcódigo debe ser de palabras enteras y
quedar **dentro** del fichero (un desplazamiento que se sale permitiría leer memoria ajena). Y después, tamaño y **CRC-32** del fichero
entero contra una tabla (`kernel/dispositivos/gcn_sdma.c:134-150`): `carrizo_sdma.bin` mide 10 624 bytes y su CRC-32 es `0xC438A53C`; uno
distinto no se carga. El CRC-32 es el de zlib, calculado bit a bit (`kernel/dispositivos/gcn_sdma.c:70-78`); el campo `crc32` de la
cabecera de AMD no es ese y no se usa para validar.

**Licencia.** Esos `.bin` son de *linux-firmware* y no son software libre: `LICENSE.amdgpu` permite redistribuirlos **solo en binario, sin
cambios y con el aviso**, y prohíbe la ingeniería inversa. Por eso viven aparte (`firmware/amdgpu/`), se bajan con un guion que comprueba
sus SHA-256, no entran en la imagen con `SEM_FIRMWARE=1` y están registrados en `docs/terceros.md` (D073). Sin firmware, el 2D de esas
tarjetas dice que falta y copia la CPU: **el sistema funciona igual, más lento**.

## 4. Memoria: VRAM, memoria robada y la GART

### 4.1 Leer de la VRAM es lentísimo

La CPU ve la VRAM por una ventana del bus. Esa memoria no puede cachearse como la RAM (la GPU escribe en ella sin avisar a la CPU), así que
se mapea **sin caché** o con **combinación de escritura** (WC, `kernel/mem/wc.c:4-8`, D057):

- **Escribir** con WC es rápido: la CPU junta las escrituras en un búfer de 64 bytes y manda la línea entera de una vez.
- **Leer** no tiene arreglo: cada lectura es un viaje de ida y vuelta por el bus, de una palabra cada vez, y la CPU espera la respuesta.

Los números medidos en el 745 G3 (D618, resultados del 2026-12-03) lo dicen mejor que cualquier explicación: traer un cuadro de la
pantalla a la RAM del programa (la «vuelta») costó **521 us por la GPU y 141 ms por la CPU**, unas 270 veces más; el volcado en sentido
contrario (RAM a pantalla, que la CPU hace escribiendo) fue **464 us por la GPU y 394 us por la CPU**, casi empatado. La asimetría es
toda la lección: una CPU escribe en la VRAM a ~5 GB/s y casi no la puede leer. Por eso un sistema gráfico dibuja en un búfer de atrás en la
RAM y solo **copia** a la pantalla (capítulo 11, apartado 1.8), y por eso la lectura de la VRAM se deja a la GPU cuando se puede.

### 4.2 La GART: una tabla de páginas para la GPU

Para que la GPU copie **de o a la RAM del sistema** (el búfer de atrás, el cuadro de un programa) tiene que poder direccionarla. Pero la
RAM del PC está troceada en páginas de 4 KB dispersas (capítulo 6): no existe un trozo contiguo de varios megas. La solución es la misma
que la de la CPU: una **tabla de páginas**. La **GART** (*graphics address remapping table*) es la tabla de páginas del motor gráfico:
una ventana de direcciones del MC en la que cada página se traduce a una página física cualquiera de la RAM.

```
  GPU address (MC)                       table (in stolen memory)               system RAM
  +-----------------------+            +-----+--------------------+
  | 0xFF_0000_0000 + i*4K |--- i ----->| PTE | phys page | V S N L E |-----> 4 KB page
  +-----------------------+            +-----+--------------------+          (anywhere)
        64 MB window                     16384 entries of 8 bytes
        (16384 pages)                    flat table, no second level

   i = (address - base) >> 12
   V valid, S system memory, N snoop, L read, E write
```

A la izquierda, la dirección que usa la GPU (una ventana del MC); en el centro, la tabla, con una entrada de 8 bytes por página; a la derecha,
la página de 4 KB de la RAM del sistema, que puede estar en cualquier sitio. El índice es `i = (dirección - base) >> 12`, y los cinco bits de
la entrada son: válida (V), memoria del sistema (S), *snoop* (N), lectura (L) y escritura (E).

Los números son los del 745 G3 (D618, r3a): ventana de 64 MB en el MC `0xFF_0000_0000` (16 384 páginas), tabla plana de 128 KB en la memoria
robada (`PAGE_TABLE_DEPTH` 0, un solo nivel; compárese con los dos niveles de x86 del capítulo 6, que existen porque el espacio es mucho
mayor). Una entrada es la dirección física más cinco bits (`kernel/dispositivos/gcn_gart.c:41-45`):

```
uint64_t gcn_gart_pte(uint64_t fis, bool escrita)
{
    if (!fis || (fis & 0xFFFu) || (fis >> 40)) return 0;
    return fis | GCN_PTE_VALIDA | GCN_PTE_SISTEMA | GCN_PTE_SNOOP | GCN_PTE_LER | (escrita ? GCN_PTE_ESCREVER : 0u);
}
```

Una página no alineada, nula o por encima de 40 bits **no produce entrada** (devuelve 0). El bit *snoop* hace que la GPU consulte la caché de
la CPU al leer o escribir esa página: así la CPU no tiene que vaciar su caché antes de que la GPU lea lo que acaba de escribir (el mismo
problema de coherencia que el DMA del capítulo 9). La ventana, la tabla y las entradas se activan con 14 registros en un orden fijo y, al
apagar, se restauran en el orden inverso (`kernel/dispositivos/gcn_gart.c:104-143`).

**Antes de la GART de las GCN hubo la de las Radeon R5xx** (D387, `kernel/dispositivos/acel_radeon.c:255-290`): la misma idea con una
ventana de 16 MB (4096 páginas) y una tabla de 16 KB en la VRAM. La diferencia importante es el uso: allí la GPU solo **lee** de la RAM (el
volcado del búfer de atrás), y solo la «vuelta» (D391) abre páginas con escritura, durante una orden y no más.

### 4.3 Fallos de página y la TLB de la GPU

Qué pasa si la GPU toca una página que **no está en la tabla**: en la CPU, una excepción y el kernel decide (capítulo 6, 1.4). Una GPU en
mitad de una tubería no puede pararse y reanudarse con tanta facilidad (hay miles de hilos en vuelo), así que un driver sencillo evita el
fallo por construcción: **todas las páginas que la orden va a usar están mapeadas antes de enviarla** y siguen ahí hasta que la valla
confirma que acabó. En SaguiOS se añade una red de seguridad: el contexto 0 de la memoria virtual de la GPU activa `RANGE_PROTECTION_FAULT_ENABLE_DEFAULT` y
toda entrada no usada apunta a una **página de relleno de solo lectura** (apartado 8): un acceso perdido lee basura conocida y nunca
escribe en ningún sitio.

**La TLB.** La GPU guarda traducciones en su propia TLB (capítulo 6, 1.3), y **no se entera** de que el kernel cambió la tabla. Tras
cambiar entradas hay que **invalidarla**: en las GCN, `VM_INVALIDATE_REQUEST` y un vaciado del HDP (D618); en las R5xx, activar y
desactivar un bit de control, y Linux lo hace **dos veces** por un fallo del hardware (`kernel/dispositivos/acel_radeon.c:405-414`). Además, hay que
asegurar que las escrituras de la tabla ya llegaron a memoria antes de invalidar: `gart_vaciar` relee la última entrada para empujarlas
(`kernel/dispositivos/acel_radeon.c:503-509`). Es la misma disciplina que el `invlpg` de la CPU, con dos procesadores.

## 5. Relojes y energía

Un motor gráfico moderno tiene una escalera de **estados de rendimiento** (reloj y tensión del motor, SCLK en AMD): en reposo está en el
más bajo para gastar poco y enfriarse. Una **unidad de gestión de energía**, el **SMU** en las APU de AMD, es otro microcontrolador con
un buzón: el driver le manda mensajes («sube el suelo del reloj», «enciende el DPM») y el SMU cambia relojes y tensiones, comprobando
la temperatura.

SaguiOS lo hace con seis mensajes únicamente (`GetFeatureStatus`, `GetMaxSclkLevel`, `SetSclkSoftMin`, `SetSclkSoftMax`,
`EnableAllSmuFeatures` y `DisableAllSmuFeatures`), con un plazo para cada respuesta y una regla: **si un mensaje no contesta, no se manda
ninguno más** en ese arranque (D618, r3b). Esto es el modelo de drivers del capítulo 9 otra vez: hablar con un dispositivo que puede no
contestar, con plazo y con vuelta atrás.

**Por qué una GPU con el reloj al mínimo pierde con la CPU.** La BIOS del 745 G3 deja el DPM de la SCLK apagado y en el nivel 0. La medida común del 2D dio unos **815 us por la GPU frente a unos 340 us por la CPU**. Subiendo la SCLK del nivel 0 al 5 (394 us en cambiar) la copia de la autoprueba
pasó de **813 a 569 us**, y el motor ganó velocidad (relleno de 8,6 a 10,5 GB/s; valla vacía de 10,4 a 4,8 us). Pero:

- **la CPU siguió ganando** (342 us): el coste de cada paquete no es de reloj de pantalla, es del bus (apartado 6); y
- **la temperatura en reposo subió de unos 50-57 °C a 74-75 °C**, cuando el límite que se fijó para la CPU es 82 °C y el equipo es un
  portátil que debe ahorrar batería.

Así que **un reloj fijo al máximo no vale**. La decisión (D618) fue una política: `kconfig smu_gcn=libre` enciende el DPM y deja que el SMU
suba solo con la carga, y un suelo alto solo mientras haya trabajo 3D. Es el mismo problema que el de la CPU del capítulo 12 (apartado 1.13)
y que el de la planificación del capítulo 5: subir el reloj cuando hay trabajo y bajarlo cuando no. En las Radeon R5xx el equivalente es un
**gobernador** de `kernel/gui/gpu_energia.c:4-11` (D399): cada 100 ms sube un estado si el 3D o el 2D trabajan sin parar durante 300 ms,
baja uno tras 2 s en reposo y no cambia dos veces en menos de 1 s, para que la histéresis evite el parpadeo entre estados.

## 6. ¿Cuándo compensa la GPU?

En 2D, a menudo **no**. Cada paquete que se manda a la GPU tiene un coste fijo: escribirlo, avisar con el `wptr`, que el motor lo busque, lo
ejecute y escriba la valla. En el 745 G3, una valla sola cuesta unos 10,6 us y 44 filas copiadas por una subventana tardaron 65 us (D618,
punto de partida), aunque el motor copia a ~4,5 GB/s. Una CPU moderna escribe en la VRAM por WC a ~5 GB/s **sin coste fijo**. Un cálculo:

```
  fixed_cost x speed = 10.6 us x 4.5 GB/s = 47.7 KB
```

Es un criterio grosero: mientras la copia no pase de unos 48 KB, el coste fijo domina el tiempo total y la CPU, que no lo tiene, suele
ganar (el ejercicio 5 hace la cuenta exacta). Las copias del escritorio (un botón, un cursor, una línea de texto) suelen quedar debajo.

**La autoprueba común** hace dos cosas **antes de dar el acelerador por bueno** (`kernel/gui/acel2d.c:1232-1242`): la primera, que la GPU dé **los mismos píxeles** que la CPU en muchas órdenes (D195; la completa lanza 160 al azar); la segunda, que **compense**:

```
lenta = us_gpu_boot > us_cpu_boot + us_cpu_boot / 2;
```

`comparar_velocidade` (`kernel/gui/acel2d.c:829-909`) hace 8 copias por la GPU y las mismas por la CPU (escribir el rectángulo con la
copia rápida) y compara los tiempos. Si la GPU es más de un 50 % más lenta, se queda la CPU y se anota el motivo (`[ACEL2D] velocidad: ...
la GPU es mas lenta, se queda la CPU`). No es una lista de tarjetas: es una **medida en la máquina de verdad**, porque lo mismo dará distinto
en una máquina virtual con KVM, en una APU y en una dedicada. La decisión D244 añade que una tarjeta *no confirmada* pasa la autoprueba
completa antes de usarse. Intel Gen9 (D434, medido en la D438) es otro ejemplo: el 2D por el blitter funciona y **iguala** a la CPU en la autoprueba, pero 8
copias de 1912x44 tardan 4782 us frente a 191-208 us de la CPU, y la capa decide sola quedarse con la CPU. Y aunque las copias pequeñas pierdan, el motor puede quedarse solo para el volcado y la vuelta, donde sí gana (D618).

Lo que sí compensa es lo **grande y lo que la CPU no puede hacer bien**: el volcado de pantalla entera, la vuelta del cuadro (el apartado
4.1), el 3D (capítulo 11, donde guardar los vértices en la GPU pasó la escena del mundo de 46 a 206 cuadros por segundo en la D457) y los sombreadores.

## 7. Los sombreadores vistos desde el driver

Un sombreador (capítulo 11, 1.10) es un programa que corre **en la GPU**, con su propio juego de instrucciones. El driver tiene que
**generar código máquina** para ese procesador, como un ensamblador (anexo de ensamblador x86 en este curso), pero para la ISA de
GCN. El codificador es `kernel/dispositivos/gcn_isa.c:1-137`. Por ejemplo, una instrucción tipo SOPP (control, sin operandos de datos) es una
palabra de 32 bits: un prefijo fijo `0xBF8`, la operación en los bits 16 a 22 y un número de 16 bits (`kernel/dispositivos/gcn_isa.c:31-39`):

```
static bool sopp(gcn_isa_t *b, uint32_t op, uint32_t simm16)
{
    if (simm16 > 0xFFFFu) return falha(b);
    return emitir(b, 0xBF800000u | op << 16 | simm16, SEM_W1, false, 0);
}

bool gcn_s_endpgm(gcn_isa_t *b) { return sopp(b, 0x01u, 0); }
```

`s_endpgm` («fin del programa») es la operación 1 y da la palabra `0xBF810000`: todo sombreador acaba así (ver `kernel/dispositivos/gcn_isa.c:120`).
Otros formatos (VOP2, VOP3, SMEM, MUBUF, MIMG) son de 32 o 64 bits, más una constante literal opcional: la longitud la manda el formato,
como en el x86 del anexo de ensamblador, solo que aquí no hay prefijos que decodificar.

**¿Cómo se sabe que el codificador es correcto sin una GPU delante?** El oráculo es un compilador ya existente: la prueba
`tests/gcn3d_unidad.c:546-559` (rama r3) compara el codificador **byte a byte** con 44 casos de las pruebas de ensamblador de **LLVM 17** (para
`s_endpgm`, `00 00 81 bf`, en little-endian). Es una **prueba diferencial**: dos implementaciones independientes (LLVM y la nuestra) tienen que
dar lo mismo. Los dos sombreadores del triángulo de prueba (un VS de 10 palabras y un PS de 12) acaban igual. Después, las autopruebas de
SaguiGL (D490, D491, D518) comparan lo que dibuja la GPU con lo que dibuja la CPU, para los sombreadores de verdad.

## 8. Seguridad: una GPU es un dispositivo DMA

Una GPU con acceso a la memoria es un **dispositivo DMA** (capítulo 9, 1.3) que **no obedece a los permisos de la CPU**: lee y escribe por
direcciones físicas, sin pasar por modo usuario ni por el MMU de los procesos. Si un programa consigue que una orden diga «copia aquí»,
y «aquí» es el kernel, la GPU escribe donde la CPU no le dejaría (capítulo 12, principios de diseño seguro). En un PC moderno lo evita una **IOMMU**
(VT-d de Intel, AMD-Vi), que traduce y filtra las direcciones de cada dispositivo. **SaguiOS no usa IOMMU**: la protección es del driver, y
se basa en estas reglas, que se pueden leer en el código:

- **Nada antes de comprobar.** Antes de escribir un registro, D608 (punto 8) comprueba el modelo exacto, el microcódigo, los BAR, que el
  MMIO responda, qué controlador muestra la pantalla y que la memoria virtual esté apagada. Toda espera tiene plazo.
- **Todo dentro de la VRAM, comprobado.** En el 2D por el SDMA, todas las direcciones están comprobadas dentro de la «VRAM» del MC y por
  debajo de 4 GB (D608, puntos 6 y 7): una dirección mal calculada no puede salir a la RAM del sistema. En las tarjetas dedicadas el
  *bus mastering* del PCI se apaga mientras el SDMA es nuestro.
- **La GART planificada.** `gcn_gart_planejar` rechaza cualquier plan donde la GART caiga dentro de la VRAM, la tabla no esté dentro de la
  VRAM alineada, o la página de los fallos no valga (`kernel/dispositivos/gcn_gart.c:47-71`).
- **Toda la tabla, de entrada, a una página de relleno de solo lectura** (D618), que es también la de los fallos. Un acceso perdido lee una
  basura conocida y **no escribe en ningún sitio**; solo las páginas del programa que acaban de ser comprobadas se abren, **con escritura
  solo en la región de la vuelta** y solo mientras dura la orden (después vuelven al relleno).
- **Prueba antes de dar escritura.** Antes de apuntar nada con escritura, el SDMA copia 64 bytes de la página de relleno por la GART a la
  página de control; si no son los esperados, la GART se suelta y todo sigue por la CPU (D618).
- **Una limitación que se reconoce.** La GART de las R5xx **no mira** los bits de lectura y escritura de las entradas (Linux tampoco
  enciende la comprobación): una entrada «solo de lectura» sigue siendo escribible por el motor. Lo que no se usa se deja apuntando a la
  página de relleno, y el motor 2D solo lee de la ventana (`kernel/dispositivos/acel_radeon.c:499-502`). Es un ejemplo de por qué «el
  hardware dice que protege» no basta.
- **Sin vuelta atrás, no se toca.** Un CP colgado no se recupera sin un reinicio del bloque (`GRBM_SOFT_RESET`) que el driver **no usa nunca**:
  si algo va mal, el CP se para, el 3D se apaga y todo sigue por la CPU. Antes de cambiar relojes, el driver lee los de la BIOS: sin ellos
  no hay vuelta y no se cambia nada (D399).

## 9. Experimentos en SaguiOS

Casi todo lo de este anexo se puede mirar sin una Radeon, con el registro del kernel:

1. **`acel2d`** (sin argumentos): qué acelerador se usa y por qué, o por qué se usa la CPU. **`acel2d probar --detalle`** (como
   administrador) repite la autoprueba completa y vuelca copias sueltas de varios tamaños con el tiempo de cada una por la GPU y por la
   CPU: es la curva del apartado 6. Después, **`dmesg | grep ACEL2D`** muestra las líneas `velocidad: ... GPU ... us, CPU ... us` y
   `autoprueba ...`.
2. **`kconfig`** (sin argumentos) lista las opciones del kernel que se guardan y valen al reiniciar, entre ellas `gpu_energia` (`bios`,
   `bajo`, `alto`, `auto`, `dinamico`) que fija la política del apartado 5.
3. **En QEMU**, con la misma imagen: `./run_in_qemu.sh --gpu std`, `--gpu virtio` y `--gpu vmware` (la opción está en `run_in_qemu.sh`).
   Cada una es una GPU virtual distinta: `vmware` tiene un acelerador 2D (`kernel/dispositivos/acel_vmware.c`) y `virtio` un driver de pantalla de virtio-gpu, con 3D por VirGL si la máquina lo negocia (capítulo 11, D472 y D473). Compara lo que dice `acel2d` (y qué líneas `[ACEL2D]` salen en `dmesg`) con `std`, con `vmware` y con `virtio`.
4. Una GPU virtual **no tiene los problemas de este anexo** (no hay VRAM lenta, ni SMU, ni microcódigo), y esa es la lección: lo que de
   verdad hay que programar en una Radeon, QEMU no lo emula.

## 10. Ejercicios

1. (Anillo) Un anillo de 16 384 palabras tiene `wptr = 100` y `rptr = 95`. ¿Cuántas palabras libres calcula `livre()`? Repítelo con
   `wptr = 5` y `rptr = 10`.
2. (Valla) El driver manda tres copias y una valla con `seq = 7`. Una lectura de la página de control devuelve 6. ¿Qué se sabe de cada
   copia? ¿Y si devolviera 7?
3. (Orden de memoria) ¿Qué falla si `submeter()` no llamara a `hdp_vaciar()` antes de escribir `wptr`?
4. (Paginación) Una GART de 64 MB con páginas de 4 KB: ¿cuántas entradas? Con 8 bytes por entrada, ¿cuánto ocupa la tabla? Compárala con la
   tabla de páginas de x86 de 32 bits para 4 GB (capítulo 6, 1.8).
5. (Punto de equilibrio) Una copia por la GPU tiene un coste fijo de 10 us y después copia a 8 GB/s; la CPU copia a 5 GB/s sin coste fijo. ¿A partir de qué tamaño gana la GPU? (Pista: iguala los tiempos; 1 GB/s son 1000 bytes por us.) ¿Y si la GPU copiara a 4 GB/s?
6. (Lectura de la VRAM) Supón que la vuelta mueve un cuadro de 1024 x 768 x 4 bytes (capítulo 11, 1.6). Con los 521 us de la GPU y los 141
   ms de la CPU del apartado 4.1, ¿qué velocidad media sale en cada caso? ¿Qué dice eso de leer una pantalla pixel a pixel desde la CPU?
7. (Energía, en SaguiOS) Mira `acel2d energia` (relojes, temperatura o «sin sensor») y `kconfig`. Explica con tus palabras por
   qué un reloj de GPU fijo al máximo no es una buena política por defecto, y qué dos magnitudes hay que equilibrar.

## 11. Soluciones

1. `livre()` es `(rptr - wptr - 1) & 16383`. Con `wptr = 100` y `rptr = 95`: `(95 - 100 - 1) & 16383` = `-6 & 16383` = **16 378** libres
   (casi todo: el anillo está casi vacío, la GPU está solo 5 palabras por detrás de la CPU). Con `wptr = 5` y `rptr = 10`:
   `(10 - 5 - 1) & 16383` = **4** libres: la CPU ha dado casi la vuelta y la GPU aún no ha leído lo que viene.
2. Con 6: la valla 7 **aún no se ejecutó**, y como las órdenes de un anillo se ejecutan en orden, las tres copias **pueden estar a medias
   o sin empezar**: no se sabe cuáles; hay que esperar. Con 7: **las tres terminaron** (y todo lo anterior).
3. La CPU escribe el anillo por una ventana con combinación de escritura: algunas palabras pueden seguir en el búfer de combinación cuando
   el registro `wptr` ya llegó a la GPU. La GPU lee entonces posiciones del anillo con datos **viejos** (basura o paquetes antiguos) y
   ejecuta órdenes que nadie escribió. La barrera ordena: primero los paquetes, después el aviso.
4. 64 MB / 4 KB = **16 384 entradas**; a 8 bytes, **128 KB**. La tabla x86 de 32 bits para 4 GB: 2^20 entradas de 4 bytes = **4 MB** por
   proceso (capítulo 6, 1.8). La GART es 32 veces más pequeña: cubre solo una ventana de 64 MB y es **una** para todo el motor.
5. Con T en bytes, la GPU tarda `10 + T/8000` us y la CPU `T/5000` us. Igualando: `T (1/5000 - 1/8000) = 10`, es decir `T x 3/40000 = 10`
   y `T` = **133 333 bytes** (unos 130 KB): por encima, gana la GPU. Si la GPU copiara a 4 GB/s (más despacio que la CPU), el paréntesis
   `1/5000 - 1/4000` sale negativo y **no hay solución**: la GPU nunca ganaría. El coste fijo decide el tamaño mínimo, pero es la **velocidad
   de régimen** la que decide si la GPU ganará algún día.
6. Cuadro: 1024 x 768 x 4 = **3 145 728 bytes** (3 MB). GPU: 3 MB / 521 us = unos **6 GB/s**. CPU: 3 MB / 141 ms = unos **22 MB/s**. Leer
   una pantalla de la VRAM con la CPU va unas 270 veces más despacio que por la GPU, y 22 MB/s es una lectura de **una palabra a la vez** con
   un viaje por el bus cada vez. Moraleja: la CPU **escribe** a la VRAM y la **GPU** la lee.
7. La política depende de dos magnitudes: **rendimiento** (reloj alto, menos tiempo por orden) y **temperatura y batería** (reloj alto,
   más calor y consumo en reposo). SaguiOS midió 50-57 °C a 74-75 °C en reposo con la SCLK al máximo y, por eso, deja el reloj al SMU
   (política dinámica) y solo pide un suelo alto mientras haya 3D.
