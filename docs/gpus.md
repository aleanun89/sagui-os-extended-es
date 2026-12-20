# Soporte de tarjetas gráficas (GPU) por versión

Estado a 2026-11-16 (v8.0; 3dfx, Mach64 y S3, v8.3.3; Radeon de la v8.3 completadas, D357; Intel Gen7-Gen8, v8.5.2). **Leyenda:** ✅ funciona y probado · 🟡 hecho, falta confirmarlo en hardware real ·
🔧 en desarrollo · 📅 planificado · 💡 idea, sin versión · — no previsto. El 3D por software (SaguiGL) funciona en **todas** las tarjetas.

**SaguiGL 2.0 (OpenGL ES 2.0, v8.5.7, D475, `docs/saguigl2.md`):** la fase 1 (por la CPU) funciona en **todas** las tarjetas.
Por la GPU, por fases (Discusión #51): VirGL (QEMU y Proxmox) ✅ (D480), X1400 (R5xx) 🟡 **probado en el Amilo** (D490, D678, 2026-12-20: es20ext 106/0, glmark2 32, autoprueba 10 de 11 escenas; el `discard` va por la CPU; sigue apagado de serie), HD 4500 (R7xx) ✅ **probado en el dv7** (D491: es20conf 156/0 por la GPU, glmark2 482; 2026-11-26), UHD 620 (Gen9) 📅,
HD 7600M (Evergreen) 📅, HD 4000 (Gen7) y Xe 📅 (en Xe, D500 deja primero gpu3d v1-v3, EXPERIMENTAL; el traductor de ES 2.0 después de probarlo en el portátil `8086:9a49`); cada una con su traductor de la representación intermedia común.

## Lo que hay hoy y lo que viene

| Familia (ejemplos) | Imagen (pantalla) | 2D acelerado | 3D por GPU | Vulkan | Máquina de prueba |
| --- | --- | --- | --- | --- | --- |
| **Cualquier GPU** con VESA (BIOS) o GOP (UEFI) | ✅ VBE desde siempre; GOP desde v8.0 | — (copia por la CPU, optimizada) | — (SaguiGL por software) | — | todas |
| **QEMU estándar** (Bochs/BGA) | ✅ cambio de resolución en caliente | — | — | — | QEMU |
| **virtio-gpu** (`-device virtio-gpu-pci`, `-vga virtio`, pantalla `virtio` de Proxmox) | ✅ **v8.5.6.1 (D472)**: driver 2D sin VBE, presentación por TRANSFER_TO_HOST_2D + RESOURCE_FLUSH de las zonas cambiadas, cambio de resolución en caliente hasta 2560x1600 | — (la CPU escribe el respaldo; la «aceleración» es la presentación por rectángulos) | 🔧 **VirGL (D473, v8.5.6.1)**: negociado, capsets, contexto, recursos 3D, `SUBMIT_3D` con vallas y autoprueba del triángulo **BIEN con virglrenderer** (`virtio-vga-gl`, WSLg); ✅ **backend de `gpu3d` (D474)**: `gpu3d_virgl` (v1 y presentar D432) elegido solo con VIRGL negociado, autoprueba común BIEN, `sgldemo -g` igual que el software y el paisaje de 640x480 unas 10 veces más rápido (TCG); ✅ **OpenGL ES 2.0 por VirGL (D480, v8.5.7)**: gpu3d v4 + traductor RI a TGSI, `es20conf` 156/0 y escenas como la CPU, 3 a 270 veces más rápido (TCG); ✅ **D675 (v9.x)**: líneas por la GPU, dibujos en lotes y VBO residentes (Luanti 20 -> 54 cuadros/s); falta v2/v3 y probarlo en Proxmox; Mesa `virgl` en la v8.6 | — | QEMU, Proxmox |
| **VMware SVGA II** (VMware, `-device vmware-svga`) | ✅ | ✅ v7.2 (D195) | — | — | QEMU/VMware |
| **Intel Gen3** GMA 900/950, 3100 (945, G33) | ✅ | ✅ v7.2, blitter (D195) | 🔧 **v8.3** (D285); etapas, robustez y RAM en el GTT en v8.5.2 (D358) | — | portátiles con 945 |
| **Intel Gen4-Gen5** GM45, HD de 1.ª gen. Core (Ironlake) | ✅ | ✅ v7.2, blitter (D195) | 📅 v11 (111) | — | Toshiba L635 (Gen5) |
| **Intel Gen6** HD 2000/3000 (Sandy Bridge) | ✅ | ✅ v7.2, blitter por BCS (D195) | 📅 v11 (111) | — | Lenovo G470 |
| **Intel Gen7** HD 2500/4000 (Ivy Bridge), Gen7.5 HD 4200-5200 (Haswell) | ✅ (VESA/GOP) | 🟡 **v8.5.2**, blitter por el anillo BCS heredado, con VESA y con GOP (D359), sin probar en hardware | 📅 v11 (111) | 📅 v11, hasvk (64 bits) | **Toshiba L850** (HD 4000, `8086:0166`) |
| **Intel Gen8** HD 5300-6300, Iris 6100 (Broadwell) | ✅ (VESA/GOP) | 🟡 **v8.5.2**, blitter por el anillo BCS heredado (D359), sin probar en hardware | 📅 v11 (111) | 📅 v11, ANV (64 bits) | (ninguna) |
| **Intel Gen9-Gen12** Skylake…Alder Lake (HD/UHD 6xx, Iris Xe) | ✅ (GOP) | 🟡 v8.5.5.3: **2D por execlists** (D434; Skylake a Comet Lake, Ice Lake, Tiger/Rocket/Alder Lake con lista exacta), **sin probar en hardware**; si no arranca, la CPU con el motivo (antes, la CPU por D359); **v8.5.8 (D531): también con la pantalla y las BAR por encima de 4 GB (PAE, D510) y con el puntero del CSB de Gen11+ de la página de estado (el arreglo del 3D de D500); RP0 también en Gen12; para probar en el portátil i5-1135G7 `8086:9a49`** | ✅ **v8.5.5.3: 3D de Gen9** (D438, `gpu3d_intel9`: RCS por execlists, cauce sin VS, sombreadores de píxeles propios en la ISA de las EU; Skylake a Comet Lake), **probado en el Dell UHD 620 `8086:3ea0`** (8 de 8, `sgldemo -g` BIEN); **D448 (lotes, RAM con caché, RP0): 27069 puntos (antes 1951-2219), cubo de 320x240 4285 fps (antes 287; software 2857), paisaje 70-75 fps (antes 30; software 25), 4,46 M triángulos/s, 953 Mpx/s con mezcla, leer el cuadro 17 µs (antes 1,6 ms)**; el 2D gana 6,5 veces con la GPU en RP0 pero sigue por debajo de la CPU; **2D asíncrono (D434, 2026-11-22): RP0 también para el 2D (gobernador común `intel_rps.c`), vaciado solo entre órdenes dependientes, anillo en WC y solape resuelto por el blitter: 60 copias 48,7 → 4,9 ms (CPU 2,9), rellenos 2 veces más rápidos que la CPU; las copias siguen en la CPU y el motor queda para el volcado del búfer de atrás (probado en el Dell, igual que la CPU; a mano con `acel2d volcado encender`)**; **gpu3d v3 (D457, 2026-11-22): sombreador de vértices propio, autoprueba v3 BIEN (0 píxeles distintos en las 3 escenas), `es11demo` mundo 119 → 1666 fps, Brumacanto vista 64 en ventana 28,9 → 84,9 fps y a pantalla completa 13,8 → 30,6; revisado por `depurador-drivers` el 2026-11-22 (paquetes contra Mesa, mundo 1875 fps, Brumacanto 88,7 / 42,4 fps)**; **gpu3d v2 (D453): 17 de 18 capacidades pasan en el Dell (4 unidades con COMBINE y DOT3, esténcil, prueba alfa, tijera, máscaras, Z, mezcla ampliada/aparte/resta, lógica, niebla, espejo, NPOT y, desde la revisión del 2026-11-21, mipmaps: faltaba Vector Mask Enable en `3DSTATE_PS`); `es11demo` lightmap 3750 fps (software 74), partículas 2307-2500 (46), sombra 3333-3750 (194); NPOT con mipmaps sin prueba propia (por software); sin cubos, DXT ni destino en textura**; el resto de Gen9 sin probar; apagado hasta `gpu3d probar` (**D630: la UHD 620 `8086:3ea0` y la Iris Xe `8086:9a49`, confirmadas, se encienden solas con el primer uso**); **v8.5.8: 3D de Gen12 (Tiger, Rocket y Alder Lake; D500) con el mismo driver, EXPERIMENTAL: gpu3d v1-v3 (instrucciones con SWSB, tanda y workarounds de Tiger Lake; `h500`), probado en el portátil i5-1135G7 Iris Xe `8086:9a49` (2026-11-28, BAR por encima de 4 GB con D510): autoprueba 8 de 8, 35 265 puntos, 4,58 M triángulos/s, `es11demo` lightmap 3333 / partículas 2727 / sombra 3750 / mundo 1500 fps; el resto de Gen12 sin probar; apagado hasta `gpu3d probar`**; Gen11 aún no arranca; modos de pantalla 📅 v11 (111) | 📅 v11, ANV (64 bits) | **mini PC i3-1220P** (Gen12, 0x46A6/0x46A8); **portátil UHD 620** (Gen9.5, `8086:3ea0`, UEFI); **portátil i5-1135G7** (Gen12, Iris Xe `8086:9a49`, BAR por encima de 4 GB) |
| **Radeon R100/R200** Radeon 7000-9250, Mobility (RV100-RV280) | ✅ (VESA) | 🟡 motor 2D clásico por registros (`acel_radeon.c`, generación 0), **sin probar en hardware** | — (objetivo: solo 2D, mantenedor 2026-11-27) | — | (ninguna) |
| **Radeon R300/R400** 9500-9800, X300-X850 (R300, RV350/RV370, RV410, R420/R423/R430) | ✅ (VESA) | 🟡 motor 2D clásico (`acel_radeon.c`, generación 1) con su caché de destino y la GART del puente PCIe, **sin probar en hardware** | 📅 objetivo (sin versión): ampliar el `gpu3d` de la R5xx (misma familia 3D que el `r300` de Mesa: el sombreador de vértices casi igual, el de píxeles más simple); ES 1.1 seguro, ES 2.0 si los sombreadores dan | — | quizá una del mantenedor |
| **Radeon R5xx** X1300-X1950 (Mobility X1400) | ✅ | ✅ v7.2, **confirmado en el Amilo** (X1400, 2026-11-18: 176 órdenes iguales a la CPU, 34 veces más rápido; issue #3, D386) | ✅ **v8.3** (D287), **autoprueba superada en el Amilo** (X1400, 2026-11-18: 8 de 8, 348 mil triángulos/s, puntuación 2504) tras D386 (zona detrás de todas las superficies y el cero del programa de vértices); sigue apagado hasta `gpu3d encender`; diagnóstico por etapas (D357); 🟡 **gpu3d v2 (D426, v8.5.5.2)**: **en el Amilo (2026-11-20) colgaba el CP; corregido** (vaciar las cachés antes de esperar al cambiar el formato del vértice): la X1400 anuncia v2 con **una unidad**, prueba alfa, tijera, máscaras, Z, mezcla separada, lógica, espejo, anisótropo, DXT y destino textura; combinar con varias unidades, DOT3 y niebla fallan sus pruebas en la máquina, y esténcil/LIMPAR2 se quitaron (rayas en «sombra» de es11demo): van por software; sin NPOT con repetición, mipmaps ni cubos; 🔧 **OpenGL ES 2.0 por la GPU (D490, v8.5.7)**: gpu3d v4 con los sombreadores traducidos de la RI al PVS y al US (sin control de flujo en la máquina: bucles desenrollados e IF a selecciones), texturas con mipmaps y cubos, esténcil de dos caras, FBO; autoprueba escena a escena que manda a la CPU lo que no cuadre; validado con un simulador en el PC (90 de 95 programas de es20conf, es20demo, es20ext y glmark2); 🟡 **probado en el Amilo (D678, 2026-12-20)**: ya no cuelga al matar un programa 3D con la vigía encendida, texturas NPOT por la GPU como Mesa (repetición en el sombreador, sin mipmaps), las condiciones por la GPU (glmark2 `conditionals` 8 → 36 cuadros/s; total 29 → 32), Luanti devtest 0,8-1,7 → 2,4-3,4 cuadros/s; **el `discard` (TEXKILL) no descarta nada en la máquina** y va por la CPU; sigue apagado de serie | — | Fujitsu Amilo |
| **Radeon R6xx/R7xx** HD 2000-4000 (HD 4530/4550) | ✅ | ✅ v7.4, motor DMA (D223, D246); **confirmado en el dv7** (D402); R6xx solo con `--acel2d=radeon` | ✅ **R7xx probado en el dv7** (D402, v8.5.5: 8 pruebas BIEN, 5 min de `sgldemo` sin fallos; traer el cuadro limita a ~50 fps en 320x240); sigue apagado hasta `gpu3d probar`/`gpu3d encender`; GART y vuelta del cuadro por CP_DMA (D406): **probada en el dv7** (945 fps frente a 50, 15.000 cuadros) y, desde la v8.5.5, **encendida sola** con el 3D en la RV710 `1002:9553` (`gpu3d encender sin-gtt` la evita); R6xx sin probar (D357); 🟡 **gpu3d v2 (D426, v8.5.5.2)**: 4 unidades con COMBINE/DOT3 (sombreador generado, caché en la VRAM), esténcil, prueba alfa, tijera, máscaras, mezcla separada, lógica, niebla, NPOT, espejo, anisótropo, DXT, destino textura; anuncia solo lo que pasa sus pruebas en la máquina; sin mipmaps ni cubos; ✅ **gpu3d v3 (D457, v8.5.5.3)**: la GPU guarda y transforma los vértices, probado en el dv7 (`es11demo` «mundo» ×10, Brumacanto ×2-4); 🔧 **OpenGL ES 2.0 por la GPU (gpu3d v4, D491, v8.5.7)**: traductor RI -> R600/R700 y v4 en el driver, 92 programas (es20conf, es20demo, es20ext, glmark2) iguales a la CPU en el simulador; **probado en el dv7** (RV710, 2026-11-26: es20conf 156/0 con 80 dibujos por la GPU, glmark2 482, `GL_RENDERER` «SaguiGL 2.0 (Radeon R7xx)»); R6xx sin probar; solo con `inicio 28ffc 40` | — | **HP dv7** |
| **Radeon Evergreen/NI** HD 5000-6000 (Cedar…Hemlock, Barts, Turks, Caicos, Cayman; sin las APU) | ✅ (VESA/GOP) | 🟡 **v8.3**, motor DMA (D286); ✅ **HD 7600M Turks `1002:6840` confirmada en v8.5.5.1** (VRAM del MC por encima de 4 GB, D408): copias x7, rellenos x3,8; el resto sin probar en hardware | 🔧 **v8.5.5.2** (D427): driver `gpu3d_evergreen` (CP con microcódigo, sombreadores de Evergreen, VRAM del MC de 40 bits) para Cedar…Hemlock, Barts, Turks y Caicos (Cayman no: VLIW4); apagado hasta `gpu3d probar`/`gpu3d encender`; en prueba en la HD 7600M del Toshiba | — | Toshiba L635 (Mobility HD 5000, `1002:68e0`); Toshiba con HD 7600M (`1002:6840`) |
| **Radeon GCN 1.0** HD 7700-7900, R7 240/250, R9 270/280 (Tahiti, Pitcairn, Cape Verde, Oland) | ✅ (VESA/GOP) | 🟡 **v8.5.2**, motor DMA sin microcódigo (D360), sin probar en hardware | 📅 v11 (110) | 📅 v11, RADV (64 bits) (108) | **Radeon R9 270X del mantenedor** (Pitcairn/Curacao) |
| **Radeon GCN 1.1-1.2** HD 7790, R7 260, R9 290/390 (Bonaire, Hawaii), R9 285/380, Fury (Tonga, Fiji) y las APU Kaveri, Kabini, Mullins, **Carrizo**, Stoney (Radeon R2-R7 integradas) | ✅ (VESA/GOP) | 🟡 **v8.5.9r2, 2D por SDMA, sin probar en hardware** (D608): SDMA v2/v3 con el microcódigo de linux-firmware cargado del ramdisk, apagado hasta pasar la autoprueba; `kconfig sdma_gcn=no` lo apaga. ✅ **v8.5.9r3a probado en el 745 G3** (D618): GART del contexto 0 para el volcado y la vuelta por el SDMA (`acel2d volcado encender`); 🟡 SCLK por el SMU (`kconfig smu_gcn=libre`, apagado de serie; `alto` calienta). 📅 Pantalla nativa por DCE 8/11 (más adelante) | 🔨 **v8.5.9r3c en curso** (D618): anillo GFX con su prueba (`kconfig gfx_gcn=anillo`, apagado de serie), ✅ **en marcha en el 745 G3** (D629, 2026-12-08); ✅ **primer triángulo dibujado por la GPU en el 745 G3** (autoprueba `kconfig gfx_gcn=triangulo`, D634, 2026-12-08: VS y PS propios, 2016 píxeles comprobados leyendo la memoria); ✅ **v8.5.9r5, probado en el 745 G3** (D638, 2026-12-08): 3D de base (vértices de un búfer, textura, Z, mezcla, alfa, niebla) y backend `gpu3d_gcn` para SaguiGL (gpu3d v1 y v2 con una unidad de textura), con `kconfig gfx_gcn=3d`: escena de la autoprueba y las 8 pruebas comunes bien, paisaje de sgldemo 7 → 37 fps, Cube 8 → 150-195 fps; ✅ **v8.5.9r6, gpu3d v3 (D640) y 3D DE SERIE en Carrizo `1002:9874`** (`gfx_gcn` automático = `3d`; `kconfig gfx_gcn=no` lo apaga; si la escena del arranque falla, SaguiGL por software): la GPU transforma los VBO, Brumacanto 14,9 → 42,7 fps; 🟡 **v8.5.9.2, OpenGL ES 2.0 por la GPU (gpu3d v4, D642)**: traductor de la RI de SaguiGL 2.0 a la ISA de GCN 3 con su comprobador en el kernel, validado en el simulador del PC (90 programas iguales a la CPU); **de serie tras la revisión de `depurador-drivers`** (`inicio 28ffc 80` en `/sistema/conf/gpu3d-gcn.conf` lo quita); esténcil y cubos por la CPU; ✅ **probado en el 745 G3 (2026-12-09)**: autoprueba v4 y las diez escenas de GCN BIEN, es20conf 156/0 con 77 dibujos por la GPU, es20demo 0-2 ms por cuadro frente a 2-88 ms por la CPU, raylib por la GPU; ✅ **v8.5.9.3 (D677), probado en el 745 G3 (2026-12-20)**: zona grande de la memoria robada para el 3D v4 (438 MB más para texturas, Z y destinos), historia de dibujos si la GPU se cuelga, Z en textura y dibujos grandes por la GPU: Luanti/VoxeLibre 1 → 9-14 cuadros/s (`undersampling = 2`) y 9-16 sin cuelgue (`= 1`), glmark2 124 → 128; ✅ **v8.5.9.4 (D685), probado en el 745 G3 (2026-12-20)**: Luanti/VoxeLibre en ventana 12 → 30 cuadros/s, glmark2 117 → 137 (175 a pantalla completa); búferes de vértices residentes en la GPU (tabla de descriptores por atributo, `inicio 28ffc 8000` los quita) y presentar el cuadro de ES 2.0 a pantalla completa sin volver a la RAM (con comprobación de la copia; `inicio 28ffc 400000` o `acel2d gcn presentar-no` lo quitan) | 📅 v11, RADV (64 bits) (108) | **HP EliteBook 745 G3** (AMD PRO A8-8600B, Carrizo, Radeon R6, `1002:9874`) |
| **Radeon GCN 1.2-5** RX 400/500 (Polaris), Vega M, Vega | ✅ (GOP) | 📅 v11 por SDMA (110); desde v8.5.2 el log dice la familia y por qué copia la CPU (D360, D608) | 📅 v11 (110) | 📅 v11, RADV (64 bits) (108) | (por definir) |
| **Radeon RDNA 1/2/3** RX 5000-7000 | ✅ (GOP) | 📅 v11 (110, tras GCN) | — (objetivo: solo 2D, mantenedor 2026-11-27) | — | (por definir) |
| **NVIDIA GeForce 6/7**, nForce 6100-7050 | ✅ | 🟡 v7.4 (D226), sin probar en hardware | — | — | — |
| **NVIDIA Tesla** (G80-GT200: GeForce 8000, 9000, GTX 200) | ✅ (VESA/GOP) | 📅 **v9.x** (mantenedor, 2026-11-26): canal de órdenes, memoria virtual y motor 2D según nouveau, sin firmware de NVIDIA | 📅 **v9.x**, tras el 2D: gpu3d (ES 1.1) y SaguiGL 2.0 (ES 2.0) con un backend NV50 (guía: nouveau/Mesa `nv50`, MIT, fragmentos cortos citados) | — | **GeForce 8600 GS (G84)** y **9400 GT (G96)**, de sobremesa |
| **NVIDIA Fermi y Kepler** (GTX 400-700) | ✅ (VESA/GOP) | 📅 objetivo (sin versión): 2D con el mismo planteamiento que Tesla (firmware de contexto propio de nouveau) | — (objetivo: solo 2D, mantenedor 2026-11-27) | — | (ninguna) |
| **NVIDIA Turing TU116/TU117** (GTX 1650, 1650 Ti, 1660, 1660 Ti y 1660 Super) | ✅ (VESA/GOP) | 📅 **tras la v10** (64 bits; mantenedor, 2026-12-05, D631): por el firmware GSP de NVIDIA (`linux-firmware`, redistribuible), con el protocolo de RPC de nouveau y de los módulos abiertos de NVIDIA (MIT) como guía; pantalla nativa y 2D primero | 📅 tras el 2D (D631): backend propio de SaguiGL (sin RT ni Tensor cores) | — | (por definir) |
| **NVIDIA Maxwell 2 y posteriores** (GTX 900 y 1000, resto de Turing, Ampere, Ada, Blackwell) | ✅ (VESA/GOP) | — (exigen firmware firmado de NVIDIA; de Turing solo TU116/TU117, D631) | — | — | — |
| **ARM Mali-G31 MP2** (Bifrost; Amlogic S905X3) | 💡 con ARM64, **después de la v10**: el framebuffer del UEFI de U-Boot y luego el controlador de pantalla del chip (VPU/HDMI de Meson), que no es la Mali | — (la CPU) | 💡 después de ARM64, con Panfrost (Mesa) como referencia; QEMU no emula ninguna Mali: solo en la placa | — | placa S905X3 (por definir) |
| **3dfx Banshee/Voodoo3/4/5** (Banshee, Voodoo3 1000-3500, Velocity, Voodoo4/5 VSA-100) | ✅ (VESA) | 🟡 **v8.3.3** (D305), motor 2D por MMIO, también a 16 y 24 bits; probado solo en 86Box | — | — | 86Box (`p2-voodoo3`, `p2-450-voodoo3500`) |
| **ATI Mach64 / Rage** GX, CT, VT, 3D Rage II/IIC, Rage Pro, LT Pro, XL, Mobility | ✅ (VESA) | 🟡 **v8.3.3** (D308), motor 2D por MMIO; en 24 bits con x3; probado solo en 86Box (VT2) | — | — | 86Box `p2-mach64` |
| **S3 Trio64 / ViRGE** Trio64, V+, UV+, V2; ViRGE, VX, DX/GX, GX2, Trio3D, Trio3D/2X | ✅ (VESA con BIOS VBE 2.0; con las VBE 1.2, 800x600x16 con bancos y la ventana lineal del chip abierta por la etapa 2, D331, #40; 🟡 en hardware real) | 🟡 **v8.3.3** (D308): Trio64 por puertos, ViRGE por MMIO; probado solo en 86Box (Trio64V2/DX, ViRGE/DX, ViRGE/GX2 AGP y Trio3D/2X) | — | — | 86Box `p2-s3trio64`, `p2-s3virge`, `p2-s3trio64-vbe12`, `p2-s3virge-vbe12`, `p2-s3virgegx2` (con una Voodoo como segunda tarjeta), `p2-s3trio3d2x` |
| **Intel Gen2** i830/845/855/865 (2001-2004) | ✅ (VESA) | 📅 objetivo (sin versión): blitter 2D | — | — | (por definir) |
| **Intel Arc / Xe-HPG** (DG2: A380-A770) y **Xe-LPG** (Meteor Lake) | ✅ (GOP) | 📅 objetivo (sin versión): 2D; necesita el firmware GuC de Intel (redistribuible) y, en las Arc, la VRAM propia | — | — | (por definir) |
| **Intel Xe2** (Lunar Lake, Arc B: Battlemage) | ✅ (GOP) | 📅 objetivo (sin versión): 2D, como Arc | — | — | (por definir) |
| **AMD APU Terascale** (Llano, Brazos/E-350, Trinity/Richland) | ✅ (VESA/GOP) | 📅 objetivo: 2D como Evergreen/NI (casi la misma GPU) | 📅 objetivo: 3D como Evergreen/NI | — | (por definir) |
| **AMD iGPU Vega** (APU Raven, Picasso, Renoir, Cezanne) | ✅ (GOP) | 📅 objetivo: 2D por SDMA (firmware por el PSP) | 📅 objetivo: 3D (gfx9) | — | (por definir) |

**Volcado a la pantalla por la GPU (D387, v8.5.4.10r2).** Además de copiar y rellenar dentro de la VRAM, el 2D de las
**Radeon R5xx con PCI Express** (Mobility X1400 del Amilo y el resto de X1300-X1950) puede copiar el escritorio desde la RAM
del sistema a la pantalla por la **GART PCIE** (la CPU solo pone la orden). ✅ **Confirmado en el Amilo** (X1400
`1002:7145`, 2026-11-19: más de 20.000 volcados sin fallo y 60.000 cuadros 3D con volcado): en ella **se enciende solo**
desde la v8.5.5; en las demás R5xx, a mano (`acel2d volcado encender`; `acel2d volcado medir`, `infopc` «Volcados por GPU»). Las demás
tarjetas siguen copiando por la CPU; las Intel con GTT (Gen3 en adelante) son las siguientes candidatas. Se apaga con
`kconfig volcado_gpu=no`.

**Presentar sin volver a la RAM (D432, v8.5.5.2).** Un juego de la SDL 2 a pantalla completa con el renderizador por GPU
ya no trae cada cuadro a la RAM: la GPU lo copia, escalado, **a la superficie de la pantalla** y el compositor se la cede
mientras dure (la recupera con Alt+Tab, avisos, salvapantallas, bloqueo...). Lo tienen los drivers 3D de **Radeon R5xx**
(X1400), **R6xx/R7xx** (HD 4500) y **Evergreen/NI** (HD 7600M); Intel Gen3, no. ✅ **Probado en el Amilo** (X1400,
2026-11-20: DOOM a 109 fps frente a 82 por software; `sdl2presentar` 640x480 a 177 frente a 83); 🟡 **sin probar** en el dv7
ni en el Toshiba. Es opcional (`SDL_SAGUI_GPU=1` y el 3D encendido): `docs/gpu3d.md`,
«Presentar sin volver a la RAM», y `docs/sdl-gpu.md`.

**Vértices por la GPU: gpu3d v3 (D457, v8.5.5.3).** La capa 3D común puede guardar los vértices (los VBO de OpenGL ES) en la
memoria de la GPU y dejar que ella los transforme (matrices, niebla, matriz de textura, recorte, vista y descarte de caras); antes
lo hacía siempre la CPU. Es opcional por driver y la capa lo compara con la CPU antes de usarlo; si no cuadra, sigue la CPU.

| Familia | Vértices por la GPU (v3) |
| --- | --- |
| Driver simulado de QEMU | ✅ (pruebas, `tests/h457_gpu3d_v3.py`) |
| **Radeon R5xx** (X1400 del Amilo) | ✅ **probado en el Amilo** (2026-11-22, revisión de D457): búferes en la VRAM y programa de vértices del PVS; se anuncia solo tras la autoprueba v3 (las tres escenas, 0 píxeles distintos de la CPU); `inicio 4ff0 4000` en `/sistema/conf/gpu3d-r500.conf` lo quita. `es11demo` «mundo» **46 → 206 fps**; Brumacanto (vista 64) **8,4 → 9,7** en ventana y **8,5 → 13,4** a pantalla completa, con la escala al 50 % **9,4 → 21,3** y **10,9 → 26,2** (`docs/gpu3d.md`, «gpu3d v3») |
| **Radeon R6xx/R7xx** (HD 4500 del HP dv7) | ✅ **probado en el HP** (RV710 `1002:9553`, 2026-11-22): búferes en la VRAM, sombreador de vértices generado, índices, tiras y abanicos; autoprueba v3 con 0 píxeles distintos; `es11demo` «mundo» de 45 a ~470 fps, Brumacanto (vista 64) de 9 a 36-38 fps en ventana y de 5-10 a 46 a pantalla completa (con la CPU en P0; el HP baja a 1050 MHz por temperatura y entonces da 19-31); revisado por `depurador-drivers` (2026-11-22: dos arreglos de sincronización, GART apagada también probada). Solo se anuncia sola en la `1002:9553`; otra R6xx/R7xx lo pide con `inicio 28ffc 2` en `/sistema/conf/gpu3d-r600.conf` |
| **Intel Gen9** (UHD 620 del Dell) | ✅ **probado en el Dell 8086:3ea0** (2026-11-22): sombreador de vértices SIMD8 generado (transformación, niebla lineal, matriz de textura, índices, tiras, color de bytes o float), búferes en RAM con caché; se anuncia `0x23b` y la autoprueba v3 lo confirma; `es11demo` mundo 119 → 1666 fps, Brumacanto 28,9 → 84,9 fps en ventana (D457, «v3 en Intel») |
| Evergreen/NI, Intel Gen3 | 📅 sin hacer: la CPU transforma (v2 o v1) |

**El cuadro del 3D vuelve a la RAM por la GPU (D391, v8.5.4.10r2).** En las mismas **Radeon R5xx con PCI Express**, el 3D
ya no obliga a la CPU a leer cada cuadro de la VRAM (lo más lento del cubo en el Amilo): el motor 2D lo escribe en la
ventana del programa por la misma GART (con escritura solo mientras dura cada copia). Con el volcado de arriba, el cuadro
llega a la pantalla sin que la CPU toque la memoria de la tarjeta. 🟡 Escrito y probado en QEMU con el 3D y la GART
simulados (mismas sumas, cuadro a cuadro, que con la CPU); falta el Amilo (`acel2d vuelta`, `acel2d vuelta medir`,
`sgldemo -n 300`, `infopc` «Vuelta del 3D por GPU»). Se apaga con `kconfig vuelta_gpu=no` o `acel2d vuelta apagar`.

**Energía de la GPU: relojes, estados, temperatura y VRAM (D399, v8.5.5).** Tareas (Rendimiento > GPU), Configuración
(«Tarjeta gráfica»), `acel2d energia` e `infopc -t gpu` enseñan el reloj del motor y de la memoria (los de ahora y los de
la BIOS), la temperatura (o «sin sensor», con las zonas térmicas del ACPI aparte), la VRAM usada y el estado de energía.
Modos: `bios` (no tocar), `bajo`, `alto` y `auto` (como el dynpm de Linux); al arrancar, `kconfig gpu_energia`.

| Familia | Leer relojes y estados | Cambiar de estado | Temperatura |
| --- | --- | --- | --- |
| **Radeon R5xx** (X1400 del Amilo) | 🟡 tablas de la BIOS ATOM (FirmwareInfo, PowerPlay) y GetEngineClock/GetMemoryClock con el intérprete ATOM de Linux (MIT); probado en QEMU con una BIOS de juguete | 🟡 SetEngineClock/SetMemoryClock y tensión por GPIO, como Linux, con vuelta a la BIOS si falla; **sin confirmar: solo a mano** (`acel2d energia`), falta el Amilo | sin sensor en la tarjeta (las R5xx no lo tienen); zonas del ACPI aparte |
| Radeon R6xx/R7xx, Evergreen/NI | 📅 la capa ya sirve; falta leer PPLib | 📅 | 📅 sensor interno (rv6xx/rv770/evergreen) |
| Intel Gen3-Gen8 | 📅 | 📅 (RPS/RC6) | — |
| Las demás | «sin driver de energía» | — | — |

## Objetivo de soporte por familia (mantenedor, 2026-11-27)

Hasta dónde se quiere llegar en cada fabricante. Las versiones son las de la tabla de arriba; lo que no tiene versión se hará
cuando toque. Cambiar este objetivo es decisión del mantenedor.

| Fabricante | 2D y 3D por GPU | Solo 2D por GPU | Fuera |
| --- | --- | --- | --- |
| **AMD** | de **Vega hacia abajo**: R300/R400, R5xx, R6xx/R7xx, Evergreen/NI, APU Terascale, GCN 1.0, GCN 1.1-5 (Polaris, Vega) e iGPU Vega | **R100/R200** (Radeon 7000-9250); **RDNA 1, 2 y 3** (RX 5000-7000) | — |
| **NVIDIA** | **Tesla** (GeForce 8000, 9000, GTX 200) | **GeForce 6/7 y nForce**; **Fermi y Kepler** (GTX 400-700) | Maxwell 2 en adelante (firmware firmado de NVIDIA): solo VESA/GOP, **salvo Turing TU116/TU117** (GTX 1650/1660, por GSP tras la v10, D631) |
| **Intel** | de **Gen4 a Xe-LP**: GM45/Ironlake, Sandy Bridge, Ivy Bridge/Haswell, Broadwell, Gen9-9.5, Ice Lake y Tiger/Alder/Raptor Lake | **Gen2** (i830/845/855/865); **Arc / Xe-HPG** (y Meteor Lake) y **Xe2** (Lunar Lake, Battlemage) | — |
| Otras | Gen3, Voodoo, Mach64, S3 y VMware siguen como están | | PowerVR de los Atom (GMA 500/600/3600) |

## Cómo activar la aceleración (D323)

Desde la v8.4.3 no hace falta la terminal: **Configuración > Pantalla > «Aceleración gráfica»** (botón arriba a la
derecha) enseña la tarjeta, el driver 2D y el 3D con su estado, y deja elegir **Automático / Activado / Desactivado**
para el 2D y el 3D por la GPU, la SDL 2 por la GPU (juegos y emuladores) y el DMA y la caché del disco, con «Probar
ahora» (autoprueba) y «Restablecer valores seguros». Lo elegido se aplica al momento y en cada arranque
(`/home/.config/sagui.conf`, más la cabecera de arranque del disco para lo que va antes del kernel). Cambiar la GPU pide
el diálogo de administrador.

![Aceleración gráfica](capturas/H323-4-todo-elegido.png)

- Las tarjetas **sin probar en hardware** (Radeon R5xx y R7xx: 3D apagado por defecto) enseñan un aviso: «Experimental:
  si la pantalla se queda congelada, reinicia; el sistema volverá al modo seguro».
- **Modo seguro:** si un arranque con la aceleración activada a mano no llega al escritorio, el siguiente restablece
  todo en automático y avisa. También se fuerza con **Mayús pulsado al arrancar** (2D por la CPU, 3D por software, sin
  aplicar la configuración).
- Orden equivalente (soporte y SSH): `configuracion aceleracion [2d|3d|sdl auto|si|no | disco auto|no | restablecer]`.

## Otras piezas gráficas por versión

| Versión | Qué trae |
| --- | --- |
| v7.2 | Capa 2D común con autoprueba (D195); Intel Gen3-Gen6, X1400 y VMware |
| v7.4 | Radeon R6xx/R7xx por DMA (D223), GeForce 6/7 (D226) |
| v8.0b-v8.0b4 | Pestaña GPU en Información del PC con benchmark 2D (D243), vigilante del 2D y tormentas de IRQ (D244), write-combining (D245), R7xx revisado (D246) |
| v8.0 | Arranque UEFI con **GOP**: imagen en cualquier GPU moderna sin BIOS (D264) |
| **v8.3** (en desarrollo) | **3D por GPU** en R5xx, R6xx/R7xx e Intel Gen3, **2D en Radeon Evergreen/NI** con una **capa 3D común** (pensada ya para amdgpu/Vulkan), renderizador de la SDL 2 por GPU, varias pantallas (fase 1), puntuación 3D |
| v8.3.1 | Ejemplos y benchmarks 3D, monitor de uso de la GPU |
| v8.3.3 | Drivers de la época (mejora 126): **2D en las 3dfx** Banshee/Voodoo3/Voodoo4/5 (D305), con la capa 2D común ya en 16 y 24 bits, y **2D en ATI Mach64/Rage y S3 Trio64/ViRGE** (D308); probados en 86Box |
| v8.5.2 | **2D en Intel Gen7, Gen7.5 y Gen8** (Ivy Bridge, Haswell, Broadwell) por el anillo BCS heredado, con VESA y con GOP (D359); Gen9-Gen12 reconocidas, en la CPU con el motivo |
| v8.5.5.3 | **2D en Intel Gen9-Gen12 por execlists** (Skylake a Alder Lake, con lista exacta de IDs; D434), sin probar en hardware: solo 2D, sin GuC ni HuC, sin modos de pantalla ni 3D |
| v8.5.5.3 | **3D en Intel Gen9** (Skylake a Comet Lake; D438, `gpu3d_intel9`): gpu3d v1 por el RCS con execlists, sin probar en hardware, apagado hasta `gpu3d probar`; Gen11/12 todavía no arrancan |
| v8.5.8 | **3D en Intel Gen12** (Tiger, Rocket y Alder Lake; D500): gpu3d v1-v3 con el driver de Gen9, EXPERIMENTAL, sin probar en hardware, apagado hasta `gpu3d probar` |
| v8.5.8 | **2D en Intel Gen9-Gen12 con la pantalla por encima de 4 GB** (D531): el blitter por execlists (D434) con BAR de 64 bits y el CSB de Gen11+ como el 3D de D500; sin probar en el portátil |
| v8.5.5.3 | **gpu3d v2 en Intel Gen9** (D453): OpenGL ES 1.1 por la GPU (multitextura con COMBINE, esténcil, prueba alfa, tijera, mezcla ampliada, lógica, niebla, mipmaps); en el Dell UHD 620, 20-50 veces el software en `es11demo`; revisión de `depurador-drivers` (Vector Mask, Mip Tail Start LOD, paso del esténcil) |
| v8.5.5.3 | **gpu3d v3 en Intel Gen9** (D457): la GPU guarda y transforma los vértices con un sombreador de vértices propio; probado en el Dell UHD 620 (13-14 veces en `es11demo` mundo, 3 veces Brumacanto en ventana) |
| v8.5.5.3 | **2D asíncrono de Intel Gen9** (D434): RP0 común con el 3D, vaciados solo entre órdenes dependientes, anillo en WC, solape por el blitter y volcado del búfer de atrás (a mano); las copias siguen en la CPU, más rápida en el Dell |
| v8.5.5.3 | **3D de Intel Gen9 rápido** (D448): lotes con varios dibujos, el destino en RAM con caché, la zona en WC y la GPU en RP0 mientras trabaja; en el Dell UHD 620, 14 veces la puntuación y 1,5 veces el software en el cubo con ventana (3 veces en el paisaje) |
| v10.0 | SaguiOS de **64 bits** (base para Vulkan), sin quitar los 32 bits |
| **v11** | **GPU modernas, Intel primero**: Intel Gen5-Gen12 (111) y luego AMD GCN/RDNA (107, 110): pantalla nativa, 2D, 3D en 32 bits y **Vulkan** en 64 bits (ANV/hasvk, RADV) (108) |

**Posible (sin versión): 3D propio y pequeño para Intel Gen 9-12.** Un driver de `gpu3d` como los de la X1400 y la HD 4500 (estado mínimo del cauce 3D y unos pocos sombreadores fijos en la ISA de Intel), sobre las execlists del 2D (D434), para que SaguiGL cumpla **OpenGL ES 1.1 y un poco más** por la GPU sin esperar a Mesa ni a la v11. Requisito: el 2D por execlists confirmado en el mini PC i3-1220P.

## Depurar el 3D de una tarjeta (cualquier driver de `gpu3d`, D390)

Lo que sirvió para encontrar el fallo de la X1400 del Amilo (D386) vale ahora para todas las tarjetas con driver 3D
(R5xx, R6xx/R7xx, Intel Gen3 y las que vengan), sin grabar otra imagen. Todo como root:

1. `gpu3d probar --detalle`: antes de cada etapa de la autoprueba la CPU llena el destino con sentinelas (`a1b2c3` en el
   color, `5a5a5a5a` en el Z) y el log (`dmesg > /home/gpu3d.txt`) dice tras cada etapa
   `[GPU3D] etapa N (nombre): color (12288 pixeles): X sin tocar (a1b2c3); otros: …` y `Z: X sin tocar, Y al maximo`.
   Todo «sin tocar»: la GPU ejecutó sin escribir (destino, formato o ROP mal); colores raros: escribe, pero el sombreador o
   la mezcla no dan lo que se espera. En R6xx/R7xx el Z va en mosaico y no se ve («la CPU no lo ve»).
2. `gpu3d probar --ver [segundos]`: además, una ventana enseña lo que dibujó la tarjeta en cada etapa (el color a 3x y el
   Z a 2x, magenta = sentinela), con el nombre, BIEN/MAL y el píxel que no cuadra. Una tecla pasa a la siguiente, Esc
   termina y sin teclado avanza sola (5 s por defecto). No cambia el modo de vídeo. Sin escritorio (consola, DEBUG-APP)
   o con `--guardar`, cada etapa queda en `/home/gpu3d-etapaN.bmp` (color | Z).
3. Para probar una hipótesis: `/sistema/conf/gpu3d-<driver>.conf` con líneas `inicio REG VALOR` (al estado fijo) o
   `dibujo REG VALOR` (con el estado de cada dibujo), en hexadecimal; se lee al encender (`gpu3d apagar` y
   `gpu3d probar --detalle`) y el log lista lo aplicado y cuenta lo rechazado. Registros admitidos por driver:

   | Driver | Fichero | Registros |
   | --- | --- | --- |
   | Radeon R5xx | `gpu3d-r500.conf` | `0x2000-0x4FFC` (VAP, GA, SU, RS, SC, US, FG, RB3D, ZB) |
   | Radeon R6xx/R7xx | `gpu3d-r600.conf` | contexto `0x28000-0x28FFC`; VGT/PA/SQ `0x8800-0x8DFC`, SPI `0x9100-0x91FC`, `0x9830-0x983C` |
   | Radeon Evergreen/NI (D427) | `gpu3d-evergreen.conf` | contexto `0x28000-0x28FFC`; VGT/PA/SQ `0x8800-0x8EFC`, SPI `0x9100-0x91FC`, DB `0x9830-0x985C`, `GB_ADDR_CONFIG`/`GB_BACKEND_MAP` `0x98F8-0x98FC` |
   | Intel Gen3 | `gpu3d-intel.conf` | ninguno (el estado va en órdenes 3DSTATE) |
   | simulado (pruebas) | `gpu3d-simulado.conf` | `0x1000` XOR del color, `0x1004` no escribir |

   Nunca el MC, los relojes, la energía ni la pantalla. Al terminar, **borrar el fichero** y `gpu3d encender`.

## Qué probar en una Intel HD 4000 (L850) o en el mini PC i3-1220P (D359)

1. Arrancar normal (BIOS/VESA y, si se puede, también por UEFI/GOP) y guardar el registro: `dmesg > /home/acel.txt`
   (o una foto de las líneas `[ACEL2D]`).
2. **L850 (HD 4000):** tiene que salir `la pantalla (…) es de la tarjeta 8086:0166`, `plano A: … lineal, 32 bits, mismo pitch`,
   `GTT …: valido y contiguo`, `GPU despierta`, `el anillo BCS ejecuta ordenes` y la autoprueba completa. Si pone
   `[ACEL2D] activo: Intel HD 4000 M …`: `acel2d`, `acel2d probar --detalle`, otro `dmesg`, la pestaña GPU de Información
   del PC, mover ventanas y desplazar texto en el terminal. Si pone `[ACEL2D] CPU: …`, el motivo dice qué no cuadró
   (plano, GTT, forcewake, anillo): enviar el registro entero.
3. **Mini PC i3-1220P (Gen12):** en la v8.5.5.3 el 2D va por execlists (D434, sección «Qué probar en el mini PC i3-1220P»).
   Si el log dice `[ACEL2D] CPU: …`, el motivo dice qué no cuadró; si la pantalla se ve bien, nada más que comprobar.
4. Ante cualquier problema de imagen: `acel2d apagar`, o arrancar con `--sin-acel2d` (o Mayús al arrancar, D323).

## Qué probar en una Mach64/Rage o una S3 Trio64/ViRGE de verdad (D308)

1. Arrancar normal y guardar el registro: `dmesg > /home/acel.txt` (o una foto de las líneas `[ACEL2D]`).
2. Si pone `[ACEL2D] activo: ATI …` o `S3 …`: `acel2d`, `acel2d probar --detalle`, otro `dmesg`, la pestaña GPU de
   Información del PC, mover ventanas y desplazar texto en el terminal.
3. Si pone `[ACEL2D] CPU: …`, el motivo dice qué no cuadró (registros que no responden, pitch o formato del CRTC
   distinto del VBE, otra tarjeta en los puertos de la VGA…): enviar el registro entero.
4. Ante cualquier problema de imagen: `acel2d apagar`, o arrancar con `--sin-acel2d`.
5. Con una S3 cuya BIOS sea VBE 1.2 (D331): la línea `[5/6] video: 800x600x16 (S3: bancos + ventana lineal)` de la
   etapa 2. Si la pantalla sale rota o negra, una foto, y arrancar sin `--vesa` (modo texto).

## Qué probar en el Toshiba L635 (Radeon Evergreen, D286)

1. Arrancar normal y guardar el registro: `dmesg > /home/evg.txt` (o una foto de las líneas `[ACEL2D]`).
2. Si pone `[ACEL2D] activo: Radeon HD 5400 (Cedar) …`: `acel2d`, `acel2d probar --detalle`, otro `dmesg`, y la pestaña GPU de Información del PC (benchmark 2D). Mover ventanas, desplazar texto en el terminal, abrir un juego.
3. Si pone `[ACEL2D] CPU: …`, el motivo dice qué comprobación no cuadró (controlador de pantalla, memoria, DMA ocupado…): enviar el registro entero. Si la pantalla es de la Intel del portátil (`es de la tarjeta 8086:…`), el driver de la Radeon ni se intenta.
4. Ante cualquier problema de imagen: `acel2d apagar`, o arrancar con `--sin-acel2d`.
5. Toshiba con la HD 7600M (`1002:6840`, D408): la BIOS pone la VRAM en el MC en 0xF_0000_0000; el arranque tiene que
   decir `[ACEL2D] r600: la VRAM esta en el MC por encima de 4 GB (D408): pantalla en f:0` y `activo: Radeon HD
   7500M/7600M (Turks)`. Mover ventanas y desplazar texto (los contadores de `acel2d` «copias … por la GPU» suben).
   D424: el VBE deja la prioridad de la pantalla sin programar (`PRIORITY_A_CNT`/`PRIORITY_B_CNT` 0x6B18/0x6B1C y
   `PIPE0_LATENCY_CONTROL` 0x0BF4 a 0) y, con la CPU escribiendo en la VRAM con write-combining (~3 GB/s), salían
   zonas pálidas o lavadas y rayas de 1 px donde la CPU acababa de escribir (menú, juegos a pantalla completa). Con el
   2D en marcha el driver pone `PRIORITY_ALWAYS_ON` (bit 20; A y B pasan de 0 a 0x100000, como
   `radeon.disp_priority=2`). Contraprueba del 2026-11-20: con ALTA bien, con la BIOS vuelve a fallar. Con `acel2d
   apagar` vuelve la de la BIOS (y el fallo).
6. **Si aparece en otra Radeon** (zonas pálidas y rayas de 1 px donde se acaba de dibujar): `acel2d probar --detalle`
   (en Evergreen/NI y R6xx/R7xx escribe la prioridad en el log; en la HD 7600M estaba a 0) y, en Evergreen/NI,
   `acel2d prioridad alta`, `bios` y `estres` mirando la pantalla. Registros de R5xx y R6xx/R7xx
   (`D1MODE_PRIORITY_A/B_CNT` 0x6548/0x654C, D2 0x6D48/0x6D4C) y de SI/CIK, y la función de Linux de cada familia: D424.

## Qué probar en una Radeon GCN (D360, D608)

1. Arrancar normal y guardar el registro: `dmesg > /home/gcn.txt` (o una foto de las líneas `[ACEL2D]`), y `lspci`.
2. **GCN 1.0** (HD 7700-7900, R7 240/250, R9 270/280): si pone `[ACEL2D] activo: Radeon … (Pitcairn) …`: `acel2d`,
   `acel2d probar --detalle`, otro `dmesg`, la pestaña GPU de Información del PC, mover ventanas y desplazar texto. La
   línea `prueba de CONSTANT_FILL` dice si los rellenos van por el relleno de la GPU o copiando una fila.
3. Si pone `[ACEL2D] CPU: …`, el motivo dice qué comprobación no cuadró (BAR por encima de 4 GB: desactivar «Above 4G
   Decoding» y «Resizable BAR» en la BIOS; controlador de pantalla, memoria virtual, DMA ocupado, prueba del anillo…):
   enviar el registro entero.
4. **Polaris, Vega M y Vega** (RX 460-590, Vega 56/64): no se toca la tarjeta; el registro dice la familia, los BAR y por
   qué copia la CPU. Enviarlo igualmente: sirve para planificar la v11.
5. Ante cualquier problema de imagen: `acel2d apagar`, o arrancar con `--sin-acel2d`.

### 3D de Carrizo (D638, rama `v8.5.9r5-gcn-3d`): HP EliteBook 745 G3

> **gpu3d v3 (D640, rama `v8.5.9r6-gcn-v3`):** con `gfx_gcn=3d`, los VBO de SaguiGL viven en la memoria del 3D y la GPU
> transforma los vértices (VS con las matrices por constantes; recorte, vista y descarte por el hardware). Lo decide la
> autoprueba v3 de la capa en cada encendido: `gpu3d probar --detalle; gpu3d; dmesg | grep v3 > /home/d640.txt`. Si
> falla, sigue v2 como antes. Banderas y tabla de síntomas: `docs/gpu3d.md`, «v3 en GCN Carrizo».

> **OpenGL ES 2.0 por la GPU (gpu3d v4, D642, rama `v8.5.9.2-gcn-v4`, EXPERIMENTAL):** `sgl2diag --gcn --glmark2` (pide v4 en
> `/sistema/conf/gpu3d-gcn.conf`, reenciende el 3D y corre es20conf, es20demo, es20ext y glmark2 por la GPU) y
> `dmesg > /home/sgl2diag.txt`. Banderas, qué va por la CPU y tabla de síntomas: `docs/gpu3d.md`, «v4 en GCN Carrizo».

> **Búferes residentes y presentar sin la RAM (D685, rama `v8.5.9.4-hp-gcn-vbo`):** `es20demo --informe` (la escena «buferes
> residentes» de la autoprueba), `es20demo -n 300 -f` (a pantalla completa: el cuadro va directo a la pantalla) y
> `SGL2_PERFIL=1` en Luanti o glmark2; luego `dmesg | grep -e D685 -e perfil > /home/d685.txt`.

De serie desde la D640 (`gfx_gcn` automático es `3d`; `kconfig gfx_gcn=no` y reiniciar lo apaga, también desde
Configuración > Pantalla > Kernel; `inicio 28ffc 1` en `/sistema/conf/gpu3d-gcn.conf` apaga solo v3). Qué ejecutar (como
administrador; cada paso deja su registro):

1. Nada que encender (con una imagen anterior a la D640: `kconfig gfx_gcn=3d`). Para que el reloj suba con el trabajo,
   `kconfig smu_gcn=libre` o `ahorro`, y reiniciar.
2. `dmesg | grep "GPU3D" > /home/d638-arranque.txt`. Lo que importa: `[GPU3D] gcn: 3d: memoria en el BAR 0 … ventanas
   listas`, `anillo GFX en marcha`, `3d: encendido: estado fijo de N palabras aceptado` y **`escena (al arrancar): BIEN`**
   (o `FALLO: …` con cuántos píxeles difieren, por zonas — textura, liso, cuadrado con Z, mezcla, alfa, niebla — y el
   mapa del destino). Después, `[GPU3D] gcn: Radeon GCN Carrizo …: 3D (D638/D640 …) … se prueba con el primer uso`.
3. Si la escena falló: `acel2d gcn escena-pasos; dmesg | grep "gcn: escena" > /home/d638-pasos.txt` (un dibujo por
   entrega, con los contadores de la tubería: dice en qué etapa muere cada uno). Se puede cambiar un registro sin
   recompilar con `/sistema/conf/gpu3d-gcn.conf` (`inicio REG VALOR` o `dibujo REG VALOR`, en hexadecimal y en bytes:
   `0x28xxx` de contexto, `0xBxxx` de sombreadores) y repetir `acel2d gcn escena`.
4. `gpu3d probar --detalle > /home/d638-probar.txt` (las ocho pruebas comunes) y `gpu3d` (estado y memoria).
5. Un programa: `sgldemo -g`, y los juegos (Quake, Cube). `gpu3d` dice quién tiene el motor; si la GPU deja de
   responder: `[GPU3D] gcn: 3d: … se apaga el 3D`, el anillo se para y todo sigue por software (el 2D no se entera).

### Energía de Carrizo (D637, rama `v8.5.9r4-gcn-energia`): HP EliteBook 745 G3

EXPERIMENTAL, apagado de serie. `kconfig smu_gcn=ahorro` (con `gfx_gcn=triangulo` o `anillo` para el «clock gating»):
DPM de la SCLK libre con su gobernador, UVD y VCE apagados (si la BIOS no los dejó ya apagados) y los relojes del GFX con «gating» (MGCG, MGLS,
CGTS, CGCG, CGLS). A mano y sin reiniciar, con `smu_gcn=libre gfx_gcn=triangulo` (como root):

1. `acel2d gcn estado` y `acel2d gcn medir` (unos 6 s; con carga, piezas de 25 ms sin el tic): punto de partida.
2. `acel2d gcn video-apagar`, `acel2d gcn relojes-si`, y otra vez `acel2d gcn medir`.
3. `dmesg | grep -E "GCN-SMU|GPU3D" > /home/d637.txt`. Lo que importa: `«clock gating» del GFX ENCENDER: bien`, `el
   anillo sigue vivo`, y las líneas `medida, reposo…`, `medida, triangulo en bucle…` (nivel de la SCLK en MHz, VDDGFX,
   actividad, temperatura, dibujos/s) antes y después.
4. Consumo: desenchufar el cargador y mirar `bateria` (descarga) un minuto con y sin `ahorro-si`.
5. Volver: `acel2d gcn ahorro-no` (o reiniciar). Si el SMU dice `SIN RESPUESTA`: apagar del todo.

Niveles de la SCLK del 745 G3 (BIOS de vídeo, tabla VFCT): 200, 288, 351, 450, 553, 654, 685 y 720 MHz (875 a 1200 mV);
el SMU deja usar hasta el 5 (654 MHz). Falta el «power gating» del GFX (listas de guardar y reponer del RLC).

### GCN 1.1-1.2 por el SDMA (D608, v8.5.9r2): HP EliteBook 745 G3 (PRO A8-8600B, Carrizo, Radeon R6)

Vale igual para Kaveri, Kabini, Mullins, Stoney, Bonaire, Hawaii, Tonga y Fiji. El driver es `gcnsdma`: carga el
microcódigo del SDMA desde `/lib/firmware/amdgpu/` y solo se usa si la autoprueba completa da lo mismo que la CPU.

0. **Antes de arrancar**, en la BIOS del 745 G3 (F10): anotar la memoria de vídeo reservada («UMA Frame Buffer Size» o
   similar) y si el arranque es UEFI o heredado (CSM). Por UEFI el driver usa `CONFIG_MEMSIZE` (sale la línea `sin
   memoria del VBE (UEFI): se usa CONFIG_MEMSIZE…`); por BIOS, la memoria del VBE.
1. **Arrancar la imagen de la r2** (UEFI, como siempre). Si la máquina se queda colgada o con la pantalla negra justo
   después de la línea de la aceleración: apagar con el botón, arrancar con **Mayús** pulsada (modo seguro: la CPU hace
   todo) y, como root, `kconfig sdma_gcn=no`; hacer una **foto** de las últimas líneas de la pantalla antes del cuelgue.
2. En el escritorio, abrir un Terminal y guardar el registro: `dmesg > /home/gcn12-arranque.txt`, `lspci > /home/gcn12-lspci.txt`.
   Lo importante son las líneas `[ACEL2D] gcnsdma:` (familia, microcódigo con su CRC-32, memoria, controladores, el SDMA
   antes, la carga, el anillo y **las cuatro pruebas** escribir, valla, CONSTANT_FILL y COPY, cada una con su tiempo) y
   las de la capa común (`autoprueba completa … IGUAL que la CPU` o `FALLO`, `velocidad: … GPU … us, CPU … us`,
   `[ACEL2D] activo: …` o `[ACEL2D] CPU: …` con el motivo).
3. Como root: `acel2d` y `acel2d probar --detalle` (otra autoprueba completa y las líneas `gcnsdma detalle`); después
   `dmesg > /home/gcn12-detalle.txt` e `infopc --informe > /home/gcn12-infopc.txt`.
4. Si quedó **activo**: mover ventanas despacio y deprisa, desplazar texto en el Terminal (`ls -l /bin`), abrir y cerrar
   menús durante un par de minutos, y otro `dmesg > /home/gcn12-uso.txt` (si el vigilante lo apagó, sale
   `[ACEL2D] apagado: …`).
5. **Devolver** los cinco `.txt` de `/home` (o fotos si no hay manera de copiarlos) y decir qué se vio en la pantalla
   (rayas, zonas sin pintar, parpadeos).
   Cómo leer el registro (lo primero que hay que mirar):
   - `no cabe el anillo…` o `la zona del SDMA … no cae en la VRAM`: memoria; mandar las líneas `CONFIG_MEMSIZE …` y
     `MC_VM_FB_LOCATION …`.
   - `prueba del anillo` con `el SDMA no lee el anillo (RPTR 0…)`: el F32 no arrancó con el microcódigo cargado sin el SMU
     (el plan C de la D608) o el MC no le deja leer; con `lee el anillo … pero su escritura no se ve`: la TLB L1 (plan B).
     En una APU con el bus maestro apagado se ve antes `se enciende (pci_set_master) y se repite`: decir si la segunda
     vez pasó.
   - `prueba 3, CONSTANT_FILL … NO da lo esperado`: no es un fallo (los rellenos van copiando una fila), pero conviene
     mandar la línea con los cuatro valores.
   - `autoprueba completa … FALLO` tras pasar las cuatro pruebas: el motor funciona pero la imagen no cuadra; mandar
     también una foto de la pantalla.
   - **Velocidad (revisión del 2026-12-03, primera prueba: GPU 896 us frente a CPU 339 us).** Mirar, en este orden:
     `prueba 5, COPY_LINEAR_SUB_WINDOW: bien…` (si dice `NO da lo esperado`, mandar la línea entera: las copias siguen
     fila a fila); `SDMA 0 en marcha (… anillo WC)` (si sale `se repite con el anillo sin cache (UC)`, el WC no vale
     ahí); las dos líneas `gcnsdma: medida:` (ns por palabra del anillo, coste de leer el puntero y un registro, valla
     sola, MB/s de una COPY y un CONSTANT_FILL de 1 MB, y 44 filas fila a fila, en una subventana y en franjas de 2
     filas como la medida común, con el envío aparte del total; si sale `medida: se deja a medias en …`, mandarla); la línea `velocidad: …` de siempre; y `gcnsdma: cuentas (…)` (al apagar o con `--detalle`:
     envío frente a espera de la valla y lecturas del puntero). Si `envio` es casi todo el total, el tiempo es de la
     CPU; si la espera domina, es el motor o la memoria (relojes, D608 «SMU»).
6. **Apagarlo o encenderlo:** al momento, `acel2d apagar` / `acel2d encender` (repite todo, también la carga del
   microcódigo); para los siguientes arranques, Configuración > Sistema > Aceleración gráfica, casilla «2D por el SDMA de
   esta Radeon GCN (al reiniciar)», o `kconfig sdma_gcn=no|si`; con una imagen nueva, `mkimagem.py --sin-sdma-gcn`. «2D por
   la GPU: Desactivado», `--sin-acel2d` y Mayús al arrancar también lo dejan sin tocar.
7. **r3 (D618, v8.5.9r3a/b): GART y SCLK.** Con la imagen de la r3, primero **sin tocar el SMU** (el valor de serie):
   - `dmesg | grep -E "gcnsdma|GCN-SMU" > /home/r3-arranque.txt`. Mirar `gcnsdma: memoria robada: fisica a0000000 (MTRR …)`
     (los MB/s por el BAR 0 sin caché, directa tras CLFLUSH y en caché, y si las vistas coinciden: con eso se decide si la
     CPU lee la memoria robada directamente, criterio en la D618) y `[GCN-SMU] nivel de SCLK de la BIOS: N`.
   - Como root, `acel2d volcado encender` y `acel2d vuelta encender`; después `acel2d probar --detalle` y
     `dmesg > /home/r3-gart.txt`. Lo importante: `GART antes (BIOS)`, `GART encendida` (con `L1_TLB_CNTL 55b` y
     `VM_CONTEXT0_CNTL fffed9`), **`GART: lectura de la RAM por la tabla: bien`** (si dice `FALLO`, mandar también las
     líneas `fallo del contexto 0: estado … direccion …`: la GART se suelta sola y sigue la CPU), `GART: region N: …` y la
     autoprueba y la velocidad del volcado de la capa común. Mover ventanas y abrir un juego 3D por software (el volcado
     se nota ahí) y otro `dmesg > /home/r3-volcado.txt`. Con `acel2d volcado apagar` debe salir `GART soltada` con los
     registros de la BIOS otra vez.
   - **Solo si lo anterior fue bien**, la SCLK: `kconfig smu_gcn=alto`, reiniciar, y `dmesg | grep -E "GCN-SMU|medida|velocidad" > /home/r3-smu.txt`.
     Debe salir `[GCN-SMU] SCLK: nivel A -> B (maximo M) en … us` y dos medidas del motor (`medida (relojes de la BIOS)` y
     `medida (SCLK alta por el SMU)`); la línea `velocidad: … GPU … us, CPU … us` dice si la GPU gana ahora. Si sale
     `EL SMU NO CONTESTA`, **apagar del todo** (no reiniciar), arrancar con Mayús y `kconfig smu_gcn=no`. Si `alto` no cambia
     el nivel, probar `smu_gcn=dpm` del mismo modo. Vigilar la temperatura (ventilador) unos minutos con el escritorio.
   - Devolver los `.txt` de `/home` y lo que se vio en pantalla.
   - **SCLK (revisión del 2026-12-03, 75 °C con `alto`/`dpm`):** usar `kconfig smu_gcn=libre` (DPM encendido, el SMU sube y
     baja solo). Mirar `[GCN-SMU] DPM de la SCLK encendido y libre…`, la medida `medida (DPM de la SCLK libre)` y
     (D625) `CG_FREQ_TRAN_VOTING_0 3fffc000 -> 3fffc102`, **`carga sostenida (DPM libre): … nivel de SCLK 0 -> maximo N (sube
     a los M ms) … en reposo 300 ms: nivel K`** (sube con el SDMA y baja en reposo, o `NO SUBE`) y `con el suelo al maximo
     (lo del 3D): … nivel maximo N; suelo a 0 … nivel K` (así sube y baja el 3D aunque el SMU no suba solo). Vigilar la
     temperatura en reposo (`sensores`): debe quedarse como sin tocar (~50-57 °C).
   - **Números de las opciones** (si `kconfig` dice «fuera de rango» con un nombre, es que el sistema instalado es más viejo
     que el kernel de prueba y no conoce los nombres; el número vale siempre): `smu_gcn` 1 no, 2 alto, 3 dpm, 4 libre;
     `gfx_gcn` 1 no, 2 anillo; 0 o `auto`, automático.
8. **r3c, anillo GFX (D618), solo tras el paso 7:** `kconfig gfx_gcn=anillo` (o la imagen con `mkimagem.py --gfx-gcn anillo`),
   reiniciar, y `dmesg | grep -E "GPU3D|gcnsdma" > /home/r3c-anillo.txt`. Lo importante:
   - `[GPU3D] gcn: antes (BIOS): CP_ME_CNTL …, RLC_CNTL …` (cómo deja la BIOS el CP y el RLC);
   - `microcodigo del CP: PFP version 225 … CE 129 … ME 151`, `CP parado y microcodigo cargado`, `anillo GFX 0 de 64 KB`;
   - (D625) `relojes como Linux antes del CP: MGCG_OVERRIDE … -> ffffffff, CGCG_CGLS_CTRL 733e891 -> 733e890, PG_CNTL a000739d -> 0`
     y `RLC reiniciado, cargado y en marcha antes que el CP`;
   - **`prueba 0, SCRATCH_REG0 … (solo el registro, sin el arranque …): bien`** (el CP lee el anillo) y **`prueba 1 … (tras el
     arranque del GFX …): bien`**; si alguna dice `FALLO`, mandar también `tras la prueba N fallida`, **`CP por dentro`** y
     **`ultima cabecera vista: PFP … (NOMBRE)`** (el paquete donde se queda) y `el CP estaba colgado al soltarlo … reiniciado`
     (el estado final debe tener `CP_STAT 0`); `prueba 2, WRITE_DATA … bien`, `prueba 3, valla … bien`,
     `medida: una valla con el anillo vacio, N us` y `anillo GFX en marcha`;
   - después `acel2d probar --detalle` y otro `dmesg > /home/r3c-detalle.txt`; con `acel2d apagar` debe salir
     `anillo GFX parado (al apagar el 2D)`.
   Si la máquina se cuelga o la pantalla se queda negra: apagar con el botón, arrancar con Mayús y `kconfig gfx_gcn=no`.
9. **D629 (tras la segunda prueba: el CP pide el anillo y no le llega, la SCLK no sube con el SDMA):** `kconfig smu_gcn=libre
   gfx_gcn=anillo` en un arranque en frío y `dmesg | grep -E "GCN-SMU|GPU3D" > /home/d629.txt`. Lo nuevo:
   - SMU: `tras EnableAllSmuFeatures: funciones … DPM de la SCLK ENCENDIDO` (o `SIGUE APAGADO`), `CG_FREQ_TRAN_VOTING_0..7`
     con `se queda`/`NO SE QUEDA`, y **`actividad grafica que ve el SMU (…): en reposo A %, con el SDMA a tope media B %`**
     dos veces (RLC parado como la BIOS y `con el RLC en marcha`), cada una tras su `carga sostenida`;
   - GFX: `memoria del GFX (antes (BIOS))`, `memoria virtual del GFX`, `energia del GFX`, **`registros de oro de Carrizo: N de
     M cambiados`**, `MEC parado` y `GMCON_DEBUG … -> …` si salen, `microcodigo leido de vuelta: PFP …/… iguales`,
     `CP soltado y sin paquetes (1 ms): CP_STAT 0`, y la prueba 0; si falla, `colas del CP`, `mas del CP`, `memoria (prueba 0)`
     y **`conclusion (prueba 0): …`** (dice si el anillo no llega de la memoria o si el PFP no lo toma).
   - **Revisión tras la tercera prueba (D629, mismo `kconfig`, `> /home/d629b.txt`):** `gobernador del 2D en marcha` y, al mover
     ventanas, `gobernador del 2D: suelo de la SCLK 5 (trabajo del SDMA…)` y `… 0 (reposo…)`; en `acel2d probar --detalle`, la
     línea `gobernador del 2D (…): … subidas, … bajadas`. En el GFX: `el SMU ya no apaga VDDGFX … funciones A -> B`, `VDDGFX
     A mV -> B mV`, `energia del GFX (tras pedirselo al SMU)`, `RLC cargado por registros: … cambian/NO CAMBIAN`,
     `microcodigo leido de vuelta (…): … NO SIRVE` (esperado: la lectura no vale), la prueba 0 `microcodigo cargado por
     registros`; si falla, **`carga por el SMU: tabla de 4 tareas`**, `carga del microcodigo por el SMU … firmware del SMU …`,
     las respuestas de `DriverDramAddrHi/Lo`, `InitJobs`, `ExecuteJob`, **`UcodeLoadStatus … todo cargado`** (o `FALTA`),
     `RLC reiniciado y en marcha otra vez (cargado por el SMU)`, `RLC cargado por el SMU: … cambian` y **la segunda prueba 0
     (`microcodigo cargado por el SMU`)**. Al final `funciones del GFX como estaban` si falla, y el 2D igual. Si sale
     `EL SMU NO CONTESTA`: apagar del todo, arrancar con Mayús y `kconfig smu_gcn=no gfx_gcn=no`.
   - **Quinta revisión (D629, 2026-12-07):** la ventana del BAR 5 era de 128 KB y el RLC, `SCRATCH_REG*`, los CGTT y los
     `UCODE_DATA` caían fuera (en memoria de otro): ahora 256 KB. Mismo `kconfig` y `> /home/d629d.txt`; lo esperado: `RLC por
     dentro … avanza … contesta`, la prueba 0 bien ya con la carga por registros o con la del SMU.
   - **Revisión tras la cuarta prueba (D629, mismo `kconfig`, `> /home/d629c.txt`):** tras cada `RLC … cambian/NO CAMBIAN`,
     la línea **`RLC por dentro (…): reloj de la GPU A -> B en 100 us (avanza/QUIETO); modo seguro: contesta (su microcodigo
     CORRE) / NO CONTESTA`**. Después, en cada prueba, seis líneas `prueba 0a` … `0f` (`SET_UCONFIG_REG a SCRATCH_REG0`,
     `WRITE_DATA del ME a SCRATCH_REG1`, `WRITE_DATA del PFP a SCRATCH_REG2`, `WRITE_DATA del ME a la memoria`, `valla
     EVENT_WRITE_EOP`, `COPY_DATA de SCRATCH_REG0`), cada una `bien` o `FALLO … : el CP lo consumio y no llego` / `EL CP NO
     TERMINA ESTE PAQUETE`, y **`prueba 0 (sin el arranque): llegan … ; no llegan …`**; luego `prueba 1: arranque del GFX
     (…): terminado / NO LO TERMINA` y lo mismo con `1a` … `1f` y `prueba 1 (tras el arranque del GFX): llegan …`. En el
     diagnóstico, `CP_STALLED_STAT1 … (nombres); MEQ_STAT …: el ME leyo X de Y palabras`. Si todo llega en la 1: `anillo
     GFX en marcha …; variantes que no llegaron en alguna prueba: …`.
10. **D634 (el primer triángulo, con el anillo ya en marcha):** `kconfig gfx_gcn=triangulo` (con la herramienta `kconfig`
    anterior a la D634, `kconfig gfx_gcn=3`), reiniciar y `dmesg | grep triangulo > /home/d634.txt`. Mirar, en orden:
    - `triangulo, antes:` y `configuracion:` (`GB_TILE_MODE8 … -> 4`; `PA_SC_FIFO_SIZE` de la BIOS o el de Linux si estaba a 0);
    - `memoria: … bien`; `A0, los registros de contexto a cero … terminado`, `A, el estado … terminado en N us`, `estado
      leido de vuelta por MMIO` (los de contexto no coinciden nunca: por MMIO se lee otro contexto) y `segun el CP: …`
      (estos sí tienen que valer lo mandado);
    - `tuberia (contadores despues menos antes): IA 3 vertices y 1 primitivas, VS 3, recorte entran 1 y salen 1, PS 2016
      pixeles` y su frase (dice en qué etapa se queda el dibujo);
    - `B, el dibujo (DRAW_INDEX_AUTO de 3 vertices) …: terminado` (si pone `NO TERMINA`, debajo van `GRBM_STATUS*`, el CP por
      dentro y `anillo GFX parado`: el 2D sigue y basta reiniciar);
    - `leido tras la valla: N pixeles del color, N de fondo, N otros …` (bien = 2016 a 2080 del color y ninguno fuera de
      sitio); si no salió, `C, SURFACE_SYNC del CB` y `leido tras SURFACE_SYNC`;
    - el mapa de 16 filas (`#` color, `.` fondo, `?` otro: un triángulo con el ángulo recto arriba a la izquierda) y
      **`triangulo: BIEN`** o **`triangulo: FALLO: …`** (`el destino sigue intacto` = la GPU no dibujó o no llegó a la
      memoria; `escribe pero no el color esperado` = formato o sombreador de píxeles; `REFLEJADO` = la ventana).
    - Si falla, debajo salen nueve `variante N (…): PS …, … pixeles …: SALEN PIXELES / nada`: la que dé píxeles dice qué le
      falta al estado. **En el 745 G3 sale BIEN desde la imagen `sagui-20261208f`** (D634, registro `20261208-d634e.txt`).

## Qué probar en una 3dfx Voodoo3 (o Banshee, Voodoo4/5) real (D305)

Hasta ahora solo se ha probado en 86Box (Voodoo3 2000 y 3500 AGP con un Pentium II, a 1024x768 y 24 bits).

1. Arrancar normal y guardar el registro: `dmesg > /home/tdfx.txt` (o una foto de las líneas `[ACEL2D]`).
2. Si pone `[ACEL2D] activo: 3dfx Voodoo3 …`: `acel2d`, `acel2d probar --detalle` (los tiempos de cada copia por la
   GPU y por la CPU dicen desde qué tamaño compensa: hoy la CPU hace las de menos de 64x64), otro `dmesg`, y la
   pestaña GPU de Información del PC. Mover ventanas despacio y deprisa, desplazar texto en el terminal (`ls /bin`) y
   mirar que no queden letras rotas ni copias del cursor.
3. Si pone `[ACEL2D] CPU: …`, el motivo dice qué no cuadró (formato del escritorio, stride, inicio, BAR); enviar el
   registro entero. Probar también con `mkimagem.py --bpp 16` y `--bpp 32` si la BIOS los ofrece.
4. Ante cualquier problema de imagen: `acel2d apagar`, o arrancar con `--sin-acel2d`.

Más detalle: mejoras 054, 055, 060, 106-111 y la discusión de GitHub sobre v9.x/v10/v11.

Nota (v8.4.3r2): las **3dfx Voodoo Graphics y Voodoo2** (121a:0001/0002) son aceleradores 3D adicionales, en cadena con la tarjeta de vídeo, sin driver en SaguiOS; infopc las nombra y lo dice (PCI y GPU).

## Qué probar en el mini PC i3-1220P (Gen12, D434, v8.5.5.3)

Sin probar en hardware: el blitter de Gen9-Gen12 va por execlists (`kernel/dispositivos/acel_intel_exec.c`), revisado contra i915
(D434, «Revisión»). Con la imagen de la v8.5.5.3 grabada (UEFI, sin acceso SSH):

1. Arrancar y abrir una terminal: `acel2d`. Si dice `activo: Intel … (Gen12, execlists)`, ir al paso 3.
2. Si dice `[ACEL2D] CPU: … no se pudo iniciar: paso N: …`, **ese texto ya es la respuesta**: una foto de esa línea basta. Para más detalle,
   `dmesg | grep "intel exec"` y una foto (o `dmesg > /home/x.txt`).
3. `acel2d probar --detalle` y una foto de lo que salga (líneas `intel exec detalle`).
4. Arrastrar ventanas y desplazar texto en el terminal: tiene que verse igual que con la CPU. Ante cualquier fallo de imagen,
   `acel2d apagar` (o arrancar con `--sin-acel2d` o Mayús, D323) y una foto de la pantalla.

Cómo leer la foto: el último `paso N` que aparece dice hasta dónde llegó el driver.

| Paso | Qué hace | Si se para ahí | Qué hacer |
|---|---|---|---|
| 1 | Identifica la tarjeta, los BAR, la pantalla y el pitch | `BAR por encima de 4 GB` | El GOP puso la apertura arriba: sin PAE en las ventanas no hay 2D (esperado; anotarlo) |
| 2 | Mira los planos (`plano A: CTL … SURF …`) | `en tiles`, `con otro formato`, `ningun plano muestra la pantalla` | Foto de las líneas `paso 2: plano` |
| 3 | Memoria robada (`memoria robada …, N MB`) y GTT | `no caben en la memoria robada`, `GTT de la pantalla`, `memoria reservada` | Foto de las tres líneas `paso 3` |
| 4 | Despierta la GPU (forcewake GT 0xA188) | `forcewake GT … sin respuesta` | Foto; la GPU no responde al MMIO |
| 5 | Comprueba el motor, pone el PAT y el modo execlists | `el blitter ya esta en uso` | Foto de `paso 5: antes:` |
| 6 | Monta la PPGTT y el contexto (`contexto en …, PPGTT de N tablas`) | `no se pueden montar` | Foto |
| 7 | Primera tanda (vaciado y marca) | `la tanda de prueba no termina`, `tiempo agotado` | Foto de `tiempo agotado …` y de las líneas `CSB[n] memoria … MMIO …` |
| 8 | Autoprueba de la capa común (píxeles como la CPU, y más rápida) | `autoprueba fallida` / `mas lenta que la CPU` | Foto. «Fallida»: el motor ejecuta pero la imagen no cuadra (PPGTT, PAT o MOCS). «Más lenta»: funciona, pero el motor no gana a la CPU (D438: desde la revisión del Dell las órdenes se juntan en una tanda y se espera una vez; las cifras salen en la línea `velocidad`) |

Otras líneas que ayudan: `tanda N: CSB[…] = … (motor libre, memoria)` en las primeras tandas (si dice `MMIO` o aparece «la marca
no llega a la pagina de estado», la GPU escribe pero la CPU no lo ve por la apertura: anotarlo aunque todo funcione).
Antes de compartir un `dmesg` completo, quitar la MAC y los números de serie.
