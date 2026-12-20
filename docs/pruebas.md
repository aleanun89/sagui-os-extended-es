# Guía de la batería de pruebas

Esta guía explica cómo está hecha la batería de pruebas de SaguiOS (`tests/`), cómo se lanza cada prueba
y la batería entera, qué cubre cada área y qué cuidados hay que tener. Es la guía para quien llega al
proyecto y quiere probar un cambio, y para quien tiene que decidir qué pruebas lanzar antes de subir una rama.

Las reglas de quién puede lanzar qué, en qué orden y con cuánta carga están en
[`forma-de-trabajar.md`](forma-de-trabajar.md) y en `AGENTS.md`. El plan para reorganizar las pruebas por
capas está en la ficha [`mejoras/149-reorganizar-pruebas.md`](../mejoras/149-reorganizar-pruebas.md).

## 1. Qué es una prueba

Una prueba es un programa Python en `tests/` que arranca SaguiOS dentro de QEMU, le manda teclas o
ratón, lee lo que sale por la serie y la pantalla, y da por buena o mala una comprobación. Los nombres
siguen un patrón:

| Patrón | Qué es |
| --- | --- |
| `tests/hNNN_tema.py` | La prueba de la historia o de la decisión `H`/`D` del número `NNN` (`h101_sagui_gl_v6.py`, D130). Hay 416 ficheros con este patrón. |
| `tests/bN_nombre.py` | Las pruebas de las primeras versiones: `b3` bip, `b4` Sagui 3D, `b5` compilador de C, `b6` MicroPython, `b7` y `b8` (coma flotante y `long long` del `cc`). Son 6. |
| `tests/emu_*.py` | Pruebas de 86Box (D301). **No entran nunca en la batería**: se lanzan a mano con `tools/turno.sh` (ver [`86box.md`](86box.md)). |
| `tests/qemu.py`, `tests/rodar_*.py`, `tests/servidor_falso_*.py`, `tests/*_lib.py` | No son pruebas: son las herramientas comunes (QEMU, batería, servidores falsos de red, correo e IA, bibliotecas de comprobación). |

La batería solo recoge `h[0-9][0-9]*.py` y `b[0-9]_*.py` (`rodar_paralelo.py`, función `listar`).

### Cómo arranca QEMU (`tests/qemu.py`)

`tests/qemu.py` es el único sitio que habla con QEMU. Sus piezas principales:

- **`imagem_de_teste(teste, extras=(), apps=True, clasica=None)`**: monta `build/testes/teste-<nombre>.img`,
  es decir, la imagen normal con un autoteste del kernel activado por la cabecera de arranque. Las opciones
  de `mkimagem.py` van en `extras` (por ejemplo `["--vesa", "--console"]`). Por defecto añade
  `--sin-pedir-root` y `--sin-migrar-home` (D371), para que la prueba entre directamente en la sesión.
- **`imagem_console(apps=False, clasica=None)`**: una imagen sin autoteste, con consola, que es lo que usan
  la mayoría de las pruebas de terminal.
- **`Maquina(nome, modo="ide", imagem=..., memoria=..., nucleos=1, firmware=None, ...)`**: lanza el QEMU
  sin ventana (`-display none`) y sin KVM. `modo` es `"ide"` (disco IDE), `"usb"` (pendrive en un EHCI) o
  `"cd"` (ISO). `firmware="x64"` o `"ia32"` arranca por UEFI (D264). La memoria sale de `SAGUI_MEM` (por
  defecto 2 GB) y los núcleos de `nucleos` o `SAGUI_NUCLEOS`.
- **Salida por el puerto serie**: `Maquina.serial()` devuelve lo que ha escrito el kernel por COM1, y
  **`m.esperar_serial(texto, tiempo)`** espera hasta que aparezca `texto` (el límite máximo es `TEMPO_MAX`,
  3 minutos). Es la forma más fiable de saber que algo ha ocurrido.
- **Monitor de QEMU**: `m.comando("ls")` escribe una orden en el terminal de SaguiOS, espera el «prompt» y
  devuelve la salida. `m.tecla`, `m.digitar`, `m.clique`, `m.arrastar` y `m.mouse_mover` mandan teclado y
  ratón. `m.tela_texto()` lee la pantalla como texto (reconoce la fuente 8x16 de SaguiOS). `m.captura(nome)`
  hace una captura de pantalla; por defecto la guarda en `docs/capturas/` (las regeneradas que no cambian
  nada no se suben, AGENTS.md).
- **`verificar(condicion, mensaje)`**: si la condición es falsa lanza `FalhaTeste`; si no, imprime
  `ok: <mensaje>`. Cada prueba es una secuencia de `verificar`.
- **`with Maquina(...) as m:`**: al salir del bloque el QEMU se para (`desligar`).

Hay dos reglas de estilo que se ven en todas las pruebas: el teclado de las pruebas es **español** (el
mapa `TECLAS` de `qemu.py` traduce cada carácter a la tecla del QEMU), y las pruebas que no son de
arranque usan la imagen de consola para no depender del escritorio.

### Plantilla mínima de una prueba nueva

Copia el estilo de `tests/h09_terminal.py`:

```python
#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H999 - nombre corto de lo que se prueba.

Criterio: qué debe pasar para dar la prueba por buena, en dos o tres frases.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, imagem_console  # noqa: E402


def main():
    with Maquina("h999", "ide", imagem=imagem_console()) as m:
        m.esperar_serial("sagui:/$", 120)                 # SaguiOS ha llegado al terminal
        out = m.comando("ls")                              # una orden del terminal
        verificar("leia-me.txt" in out, "ls muestra leia-me.txt")
    return 0


if __name__ == "__main__":
    sys.exit(main())
```

Notas: el número `H999` del docstring y del nombre tiene que coincidir con la decisión y con la historia
si las hay. Una prueba que no aplica a la compilación sale con código **77** («NO SE APLICA»): la batería
no la cuenta como fallo (`NAO_SE_APLICA` en `rodar_paralelo.py`). El resto de códigos distintos de cero
son fallos.

## 2. Cómo se lanzan

### Una sola prueba

Siempre desde la raíz del repositorio, con el entorno cargado y después de compilar:

```bash
. ~/.local/saguitools/env.sh && make && python3 tests/h101_sagui_gl_v6.py
```

Con `&&` y no con `;`: si `make` falla, la prueba no debe arrancar la imagen vieja sin avisar (AGENTS.md,
«Nunca probar sobre un build fallido»). Con KVM (la CPU del anfitrión, mucho más rápido), en WSL2 hay que
entrar en el grupo `kvm`:

```bash
sg kvm -c "SAGUI_KVM=1 python3 tests/h101_sagui_gl_v6.py"
```

Las pruebas que fallan solo con KVM (por ejemplo `h39`, que espera una CPU Intel) se repiten sin KVM
(ver la sección 5).

### La batería completa en serie: `tests/rodar_todos.py`

Lanza todas las pruebas una detrás de otra, con el mismo resumen final. Acepta prefijos
(`python3 tests/rodar_todos.py h4`). Tarda una hora larga sin KVM.

### La batería en paralelo: `tests/rodar_paralelo.py` (D105)

Es la forma normal de pasar la batería. Compila una vez al empezar (salvo con `--sem-make`) y después
lanza las pruebas con `-j` procesos a la vez.

```bash
python3 tests/rodar_paralelo.py -j 2                       # batería completa, sin KVM
sg kvm -c ". ~/.local/saguitools/env.sh; python3 tests/rodar_paralelo.py --kvm -j 4"
python3 tests/rodar_paralelo.py -k 'gl|gpu' h1 h2           # filtros: prefijos y regex
python3 tests/rodar_paralelo.py --repetir-falhas            # repite en serie y sin KVM las que fallen
```

| Opción | Qué hace |
| --- | --- |
| `-j N` | Pruebas a la vez. Por defecto `min(8, nproc/2)`. Ver la sección 4 antes de subirlo. |
| `--kvm` | Pone `SAGUI_KVM=1` en cada prueba. Lo que espera CPU Intel falla aquí (AGENTS.md, «SMP y KVM»). |
| `-k REGEX` | Solo las pruebas cuyo nombre casa con la regex. Se puede repetir. |
| prefijos | Argumentos sueltos: solo las pruebas que empiezan por eso (`h4`, `h101`, `b5`). |
| `--repetir-falhas` | Al acabar, repite en serie y sin KVM las que fallaron. |
| `--sem-make` | No compila al empezar (cuando ya se ha compilado con la rama correcta). |
| `--mem 1G` | Memoria de cada QEMU. Por defecto `512M`: con varias a la vez, 2 GB cada una carga el PC. |

Lo que hace por dentro:

- **Salida por prueba**: cada prueba escribe en `build/paralelo/saida/<prueba>/` (variable
  `SAGUI_SAIDA`), con su serie, sus capturas, su monitor y sus imágenes. Así dos pruebas no se pisan.
- **Log por prueba**: `build/paralelo/<prueba>.log`. Es lo primero que hay que mirar cuando falla una.
- **Exclusivas**: las de `EXCLUSIVAS` (`h01_ambiente` ejecuta `make` vacío, `h04_imagenes` y `h65_compat_antiguos`
  reescriben `build/` con `make vdi` o `make iso`) se ejecutan solas, al final.
- **Audio en serie**: las pruebas que graban o miden el sonido del QEMU (`audiodev`, `.wav`, `dominante(`,
  `capturar_audio`) nunca corren dos a la vez; el resto puede correr junto a ellas (pedido del mantenedor,
  2026-11-13).
- **Tiempos**: 900 s por prueba; 1800 a 2400 s para las que instalan varias veces (`h149`, `h207`, `h270`,
  `h387`).
- **Resumen final**: el mismo formato que `rodar_todos.py` («N/M testes passaram», «Falharam: ...») y la lista
  de las que salieron con 77 («Não se aplicam»).

### Lanzarlas por la ayuda de turnos: `tools/turno.sh` y `SAGUI_TURNOS`

Compilar y probar en QEMU son las tareas más pesadas. Para que no haya demasiadas a la vez, `tools/turno.sh`
envuelve la orden en un turno (un `flock` sobre `SAGUI_TURNOS` cerrojos):

```bash
tools/turno.sh make -j2
tools/turno.sh python3 tests/h101_sagui_gl_v6.py
PRIORIDAD=1 tools/turno.sh python3 tests/h149_instalador.py   # puede usar el último turno, reservado a lo prioritario
```

- `SAGUI_TURNOS` es el número de turnos (por defecto 2; en el PC principal del mantenedor, según
  `AGENTS.md`, 11 turnos).
- `PRIORIDAD=1` puede usar también el último turno. El turno se libera cuando acaba la orden.
- Si el coordinador ha creado `bateria.lock` (en `SAGUI_TURNOS_DIR`, por defecto `/tmp/saguios-turnos`), el
  turno espera a que termine la batería completa.

## 3. Las pruebas por áreas

La tabla agrupa las pruebas por tema, con las más importantes de cada uno y lo que comprueban. No están todas:
para encontrar el resto, buscar por tema en el nombre del fichero (`ls tests/h*<tema>*`) o leer la primera
línea del docstring de cada prueba (`head -3 tests/hNNN_*.py`).

### 3.1 Arranque, CPU y SMP

| Prueba | Qué comprueba |
| --- | --- |
| `h01_ambiente`, `h02_mbr`, `h03_modo_protegido` | El entorno de compilación; el MBR y el paso al modo protegido. |
| `h05_interrupciones`, `h11_escalonador`, `h12_anel3` | Interrupciones y reloj; procesos y planificador; anillo 3 y llamadas al sistema. |
| `h35_simd`, `h40_sse2`, `h208_sse_despacho`, `h399_avx2` | FPU, MMX, SSE/SSE2; despacho de SSE3/SSSE3 y AVX por CPUID (D208, D381). |
| `h133_smp_multinucleo`, `h126_smp_primitivas`, `h163_wc_smp` | Los procesadores secundarios arrancan (`--smp`, D164) y las primitivas de sincronización funcionan. |
| `h139_ioapic`, `h209_ioapic_prt` | Las IRQ de los dispositivos por el IOAPIC y el `_PRT` de ACPI. |
| `h264_uefi`, `h270_uefi_gpt`, `h439_arranque_uefi` | Arranque UEFI (x64 e IA32) y la imagen híbrida BIOS+UEFI. |
| `h310_cpu_sin_cmov` | CPU sin CMOV: aviso claro y parada, sin reinicio. |
| `h396_arranque_prueba` | El kernel de prueba que se arranca una sola vez (`arranque probar`, D392). |
| `h450_reinicio`, `h84_acpi` | Reiniciar y apagar terminan siempre; apagado por ACPI (S5). |
| `h129_bench_nucleos`, `h146_benchmark`, `h345_bench_x87` | Los benchmarks: lo que se gana con varios núcleos y la coma flotante sin SSE2. |

### 3.2 Kernel, memoria y procesos

| Prueba | Qué comprueba |
| --- | --- |
| `h06_memoria`, `h10_paginacion`, `h46_memoria` | Memoria física, paginación y la frontera kernel/usuario en 2 GB (D049). |
| `h350_memoria_alta`, `h351_pae_nx`, `h352_cache_alta`, `h353_endurecer` | Memoria alta sin PAE, PAE hasta 64 GB con NX y la caché de disco en memoria alta (D348 a D351). |
| `h354_swap_comprimida` | Swap comprimida en RAM (D352). |
| `h140_hilos`, `h144_planificadores`, `h154_pila_dinamica` | Hilos de usuario, planificadores seleccionables y pilas bajo demanda con guarda. |
| `h403_procesos_posix` | `fork`, `exec` y señales en el núcleo (D401). |
| `h355_kconfig` | Opciones del kernel guardadas desde el sistema y aplicadas al arrancar. |
| `h160_ctors_div64`, `h170_malloc` | Constructores globales, división de 64 bits, y que `malloc` devuelve la memoria al sistema (D209). |

### 3.3 Discos, sistemas de archivos e instalador

| Prueba | Qué comprueba |
| --- | --- |
| `h08_sgfs`, `h14_arquivos`, `h31_setores` | SGFS, archivos escribibles y almacenamiento en masa. |
| `h32_fat32_leitura`, `h33_fat32_gravacao`, `h325_exfat` | FAT32 de lectura y escritura; exFAT. |
| `h50_ext2`, `h51_ext4`, `h326_ext34`, `h397_reparar_ext2` | ext2 con lectura y escritura; ext3/ext4 (diario JBD2); el reparador. |
| `h446_xfs` | XFS en solo lectura (fase 1 de `docs/xfs.md`). |
| `h53_ata`, `h131_sata_ahci`, `h265_nvme`, `h281_disco_dma_cache` | Discos IDE, AHCI, NVMe y DMA con caché de bloques. |
| `h54_fstab`, `h52_persistencia`, `h324_apps_fuera`, `h159_sagui_apps` | `/etc/fstab`, persistencia de `/home`, y la partición de aplicaciones. |
| `h148_particiones`, `h91_particiones`, `h93_extendidas` | MBR con extendidas y lógicas; el disco de arranque con varias particiones. |
| `h149_instalador` | El instalador a disco duro IDE y a pendrive (D179). Tarda hasta 40 minutos. |
| `h207_instalar_cd`, `h233_cd_en_caliente` | Arranque desde el CD y la instalación; meter y sacar un CD con el sistema en marcha. |
| `h266_gpt_esp`, `h318_instalador`, `h381_instalar_cuenta` | Instalador con GPT y ESP; el asistente actual; la cuenta elegida al instalar. |
| `h387_raiz_disco`, `h388_particiones_orden` | La raíz en disco (mejora 035, prototipo) y el orden de las particiones. |
| `h151_imagen_38mb` | Una imagen de 38 MB arranca de verdad. |

### 3.4 Red, Wi-Fi, TLS y acceso remoto

| Prueba | Qué comprueba |
| --- | --- |
| `h44_red`, `h66_red_tareas`, `h445_multi_nic`, `h437_velocidad_red` | Drivers e1000 y RTL8139, DHCP, ping, DNS, TCP, curl; varias interfaces; velocidad. |
| `h165_red_alc`, `h328_ne2000`, `h433_ure`, `h70_realtek_moderno`, `h96_realtek_8168e` | Ethernet Atheros, NE2000, Realtek USB y PCI. |
| `h215_wifi`, `h280_wifi_ar9485`, `h409_wifi_usb`, `h410_wifi_pcie` | Wi-Fi USB (RTL8188EU y otros) y PCIe (Atheros AR9485 y familias). |
| `h356_wifi_bandeja` | La ventana de redes Wi-Fi desde la bandeja. |
| `h59_tls` | HTTPS: TLS 1.2/1.3 y certificados X.509. |
| `h218_bloqueo_dns` | Bloqueo de publicidad y rastreo por DNS. |
| `h248_ssh`, `h251_ssh_tunel`, `h317_ssh_cliente`, `h314_rsync`, `h339_rsync_demonio` | `sshd`, túneles, el cliente `ssh`/`scp`, rsync por SSH y demonio. |
| `h250_vnc`, `h252_vnc_tunel`, `h253_vnc_cliente`, `h273_vnc_gui` | Escritorio remoto VNC del lado servidor y del cliente. |
| `h365_wireguard` | VPN WireGuard (interoperabilidad incluida). |
| `h400_escaner`, `h485_webdav`, `h402_git` | Escáner de red, unidades WebDAV en `/red`, y `git` sobre HTTPS y SSH. |

### 3.5 Usuarios, permisos y seguridad

| Prueba | Qué comprueba |
| --- | --- |
| `h254_usuarios`, `h340_varios_usuarios`, `h371_usuarios_seguridad` | Usuarios y llamadas privilegiadas (D255); varias cuentas; auditoría de la v8.5.3. |
| `h255_conf_particion`, `h375_conf_maquina` | La partición `SAGUI-CONF` y la configuración de la máquina frente a la de la persona. |
| `h282_permisos`, `h269_dialogo_admin` | Permisos de archivos; diálogo de permisos de administrador. |
| `h376_root_casa`, `h383_login_bloqueo`, `h384_migrar_home` | `/root` y `HOME`; inicio de sesión en consola y bloqueo; migración de `/home`. |
| `h382_ssh_cron_cuentas` | SSH y cron por cuenta. |

### 3.6 Escritorio, ventanas y configuración

| Prueba | Qué comprueba |
| --- | --- |
| `h20_area_trabalho`, `h21_janelas`, `h42_ventanas` | El escritorio; el gestor de ventanas; ventanas redimensionables, maximizar y minimizar. |
| `h55_menu_contextual`, `h90_atajos`, `h268_iconos_escritorio` | Menú del botón derecho, atajos de teclado y ordenar los iconos. |
| `h60_barra_tareas`, `h109_menu_inicio`, `h363_barra_menu`, `h85_bandeja` | Barra de tareas, menú Inicio y su personalización; la bandeja. |
| `h41_tareas`, `h370_tareas_moderno` | Administrador de tareas. |
| `h83_configuracion`, `h369_config_arbol`, `h333_conf_800` | Aplicación «Configuración» con árbol de secciones; que quepa entera a 800x600. |
| `h323_conf_aceleracion`, `h395_conf_gpu_info` | Configuración > Pantalla > «Aceleración gráfica». |
| `h422_energia`, `h421_sonidos`, `h428_estilos`, `h482_cursores`, `h483_fondo_rotativo` | Energía y salvapantallas; sonidos del sistema; estilos de apariencia; cursores; fondo rotativo. |
| `h367_widgets_conky`, `h476_limitador_fps` | Widgets de escritorio y Conky; limitador de FPS. |
| `h290_multipantalla`, `h300_gui_revisar`, `h455_ayuda` | Varias pantallas; detector de problemas de la GUI; la aplicación Ayuda. |
| `h272_dialogos_archivo`, `h327_dialogos_color_fuente` | Diálogos comunes de abrir, guardar, carpeta, color y fuente. |
| `h315_idiomas`, `h346_multiidioma_apps` | Multiidioma: catálogos, `_()`, y las aplicaciones traducidas. |
| `h420_archivos_files`, `h104_arquivos_pro`, `h217_arquivos_roda_vista`, `h467_progreso_transferencia` | El explorador de archivos; la rueda conserva la vista; progreso de las copias. |

### 3.7 Gráficos 2D, 3D y GPU

| Prueba | Qué comprueba |
| --- | --- |
| `h17_video`, `h58_resoluciones`, `h22_componentes` | Framebuffer VESA, resolución al arrancar y cambiarla, kit gráfico de la libsagui. |
| `h161_acel2d` | 2D por la GPU para el escritorio: copiar y rellenar rectángulos (D195). Prueba base de la aceleración 2D. |
| `h223_acel_r600`, `h286_acel2d_evergreen`, `h362_acel2d_gcn`, `h226_acel2d_nvidia` | 2D por el motor DMA de Radeon R6xx, Evergreen, GCN 1.0 y NVIDIA NV4x/G7x. |
| `h361_acel2d_intel_moderna`, `h434_acel2d_intel_execlists` | 2D de Intel Gen7 (blitter) y de Gen9, Gen11 (execlists). |
| `h348_acel2d_sin_root`, `h245_acel_detalle`, `h242_infopc_gpu` | La aceleración sin ser administrador; el detalle del driver R7xx; el benchmark 2D de infopc. |
| `h243_gpu_irq_robusto`, `h244_disco_video_robusto`, `h401_gpu_energia` | GPU e IRQ robustas; vídeo robusto en hardware lento; energía de la GPU (relojes y estados). |
| `h432_presentar_gpu`, `h394_volcado_gpu` | Presentar por la GPU sin volver a la RAM; volcado del búfer de atrás a la pantalla. |
| `h284_gpu3d_r600`, `h287_gpu3d_r500`, `h427_gpu3d_evergreen`, `h359_radeon_v83` | 3D por la GPU en Radeon R5xx a Evergreen, sobre la capa común. |
| `h285_gpu3d_intel`, `h360_gpu3d_intel_gtt`, `h438_gpu3d_intel9` | 3D de Intel Gen3 y Gen9 (Skylake). |
| `h457_gpu3d_v3`, `h472_virtio_gpu`, `h474_gpu3d_virgl` | gpu3d v3 con vértices en la memoria de la GPU; virtio-gpu en QEMU; 3D por VirGL. |
| `h99_sagui_gl`, `h101_sagui_gl_v6`, `h405_saguigl`, `h77_sgl` | SaguiGL: galería 3D, texturas, mezcla, niebla y luces (H101 compara el motor de anfitrión y el SaguiOS bit a bit). |
| `h424_sgl_es11`, `h475_saguigl2`, `h480_saguigl2_virgl`, `h486_ext_oes`, `h481_glmark2` | OpenGL ES 1.1 y 2.0 (fases 1 y 2) y las extensiones; glmark2-es2 como banco de pruebas. |
| `h288_sdl_gpu`, `h423_componentes` | Renderizador de la SDL 2 por la GPU; componentes modernos de la libsagui. |

Las pruebas de la batería corren en QEMU; el comportamiento con GPU y hardware físico reales se prueba aparte, en
las máquinas del mantenedor (ver [`forma-de-trabajar.md`](forma-de-trabajar.md) y `docs/debug-ssh.md`).

### 3.8 Sonido

| Prueba | Qué comprueba |
| --- | --- |
| `h70_sonido`, `h79_sonido_hp`, `h75_codecs_audio` | AC'97 e Intel HDA; ajuste de códecs por subsistema; decodificadores de audio. |
| `h302_sb16` | Sound Blaster 16 (ISA): DMA 8237, detección y reproducción. |
| `h275_audio_usb` | Audio USB (clase Audio) con transferencias isócronas. |
| `h292_microfono` | Micrófono y grabación, con el balance. |
| `h157_midi`, `h200_ecualizador`, `h393_sdl_audio` | Reproductor MIDI; ecualizador de 5 bandas; el audio de la SDL 2 en su propio hilo. |
| `h225_sintonia`, `h344_reproductor_wmp`, `h342_dos_pistas`, `h341_conversor_audio` | Reproductores de música; que nunca suenan dos pistas a la vez; el conversor. |
| `h431_aoen_audio`, `h484_sonidos_presets` | El audio del juego no depende de los FPS; un sonido por acción. |

Las pruebas que graban el sonido del QEMU se ejecutan en serie (sección 2).

### 3.9 USB, entrada y periféricos

| Prueba | Qué comprueba |
| --- | --- |
| `h19_mouse`, `h36_vmmouse`, `h408_panel_tactil`, `h622_panel_tactil2` | Ratón y touchpad PS/2; ratón con posición absoluta en una máquina virtual; Synaptics, ALPS y Elantech; reconocimiento con paneles simulados, clickpad, pulgar e inercia (D624). |
| `h07_teclado` | Teclado PS/2 con ABNT2 y ES. |
| `h29_ehci`, `h30_conexao`, `h267_usb11` | EHCI, enumeración USB y hubs; UHCI y OHCI (USB 1.1). |
| `h214_xhci`, `h227_usb_caliente`, `h468_usb_rapido`, `h73_usb_rapido` | xHCI (USB 3.0) de verdad; USB en caliente; pendrives rápidos. |
| `h241_raton_captura`, `h249_inyectar` | Captura del ratón; entrada inyectada para el escritorio remoto. |
| `h307_mandos` | Mandos y joysticks: USB HID, Xbox 360 y puerto de juegos. |
| `h277_uvc` | Cámaras UVC y la aplicación Cámara. |
| `h279_bluetooth`, `h411_bluetooth_firmware` | Bluetooth con controlador USB y firmware. |

### 3.10 Programas del escritorio

| Prueba | Qué comprueba |
| --- | --- |
| `h09_terminal`, `h74_comandos`, `h232_comandos_nuevos`, `h263_terminal_color` | El terminal y sus comandos básicos; los comandos nuevos (sed, tr, nl...); color y `root` visible. |
| `h24_terminal_janela`, `h231_terminal_pestanas`, `h320_terminal_vt`, `h393_terminal`, `h38_shell_completo` | Terminal en ventana y con pestañas; compatibilidad xterm/VT220; el shell `sagsh` completo. |
| `h25_editor`, `h64_mico`, `h240_mico_diferencias` | Editor de texto, Mico (editor de código) y la vista de diferencias. |
| `h43_markdown`, `h291_pluma`, `h296_pluma_wordart`, `h357_pluma_cinta` | Markdown; el procesador de textos Pluma y su WordArt. |
| `h110_macaco`, `h293_macaco_excel`, `h311_macaco_formulas`, `h313_macaco_fx`, `h334_macaco_hoja` | La hoja de cálculo Macaco: fórmulas, funciones y el estilo de Excel. |
| `h289_correo_outlook`, `h118_correo` | El cliente de correo (recibir, ver, adjuntar y enviar). |
| `h57_paint`, `h56_visor_imagenes`, `h27_banana` | Paint, el visor de imágenes y Sagui Pega Banana. |
| `h26_calculadora`, `h312_planomini`, `h309_gebramini` | Calculadora, mini CAD 2D y geometría dinámica. |
| `h338_traductor`, `h380_presentaciones`, `h297_visualpython`, `h303_vps_manual` | El traductor de catálogos, Tucán (presentaciones) y VisualPythonS. |
| `h87_sqlite`, `h88_litemonkey`, `h304_bd_visual`, `h335_explorador_sqlite`, `h336_explorador_lmk` | SQLite, lite-monkey y sus exploradores; la biblioteca `basedatos`. |
| `h76_compresor`, `h76b_archivos_comprimir`, `h343_fechas`, `h92_discos` | Compresor tar/gzip/zip; fechas de archivos; la utilidad «Discos». |
| `h86_musica`, `h72_saguimark`, `h371_usuarios_seguridad` | Reproductor de música; SaguiMark; auditoría de usuarios. |
| `h538_galeria` | la galería de formas e iconos (D538) en el anfitrión sin QEMU: datos y conversor de SVG, búsqueda, dibujo a varios tamaños comparado por píxeles, Arara (formas, conectores, SVG y PDF, paleta con ratón), Quati (Insertar > Iconos, vectores en el PDF) y licencias; `tools/galeria_datos.sh` baja los iconos y las ilustraciones (sin ellos, solo las formas propias). |
| `h368_htop`, `h466_vps_toast`, `h463_visorlogs_snake`, `h465_arara`, `h469_grafico` | htop, notificaciones toast, visor de registros y Snake; Arara (diagramas); el componente de gráficos. |
| `h414_labc` | Laboratorio de C: editor, compilación con libtcc y errores. |
| `h372_generador` | El generador de imágenes con ventana (`tools/generador`). |
| `h455_ayuda`, `h97_capturas` | La aplicación Ayuda; las capturas de pantalla. |

### 3.11 Lenguajes y herramientas de desarrollo

| Prueba | Qué comprueba |
| --- | --- |
| `b5_compilador_c`, `h102_cc_multifichero`, `h80_generador_opt` | El compilador `cc` (C): compila varios ficheros, con biblioteca y optimizaciones del generador. |
| `h392_tcc` | TCC (Tiny C Compiler) dentro de SaguiOS, y AoEN compilando con él. |
| `h69_pascal`, `h142_pascal_hilos` | El compilador de Pascal y los hilos en Pascal. |
| `b6_micropython`, `h61_python_stdlib`, `h62_python_red`, `h68_python_tk` | MicroPython: archivos, `os`, `import`, red, `ssl`, `requests` y `tkinter`. |
| `h419_python_posix`, `h141_python_hilos`, `h479_python_datos`, `h478_microdot_bottle` | El Python del sistema con módulos POSIX e hilos; ulab y «tablas»; asyncio, Microdot y bottle.py. |
| `h366_tinygo` | Programas de Go (TinyGo) dentro de SaguiOS. |
| `h378_java` | Java con miniJVM (D376). |
| `h156_gprolog` | GNU Prolog. |
| `h440_awk_lua` | awk (The One True AWK) y Lua 5.4. |
| `h13_elf`, `h385_dlopen`, `h386_dinamico`, `h462_dinamico_3b` | Cargador ELF; enlace dinámico; `/bin` dinámico salvo lo esencial. |
| `h98_componentes_v61`, `h454_componentes_editor`, `h162_fuentes` | Componentes de la libsagui; fuentes vectoriales (D196). |
| `h413_make` | GNU make dentro de SaguiOS (`docs/make.md`). |
| `h625_vim` | Vim 9.1 en modo terminal (`docs/vim.md`): termios, TIOCGWINSZ y SIGWINCH, sesión en el Terminal y por ssh. |
| `h627_intel3d_confirmadas` | D630: las Intel con el 3D ya probado (Iris Xe `8086:9a49`, UHD 620 `8086:3ea0`) arrancan «sin probar» y se encienden con el primer uso; las demás siguen apagadas (fuentes y docs, sin QEMU). |
| `h402_git` | La orden `git`. |

### 3.12 Inteligencia artificial y chats

| Prueba | Qué comprueba |
| --- | --- |
| `h105_ia_v62`, `h116_chatia`, `h117_conf_ia`, `h239_chatia_conversas` | El comando `ia` en streaming; la ventana Chat IA; la página de la IA en Configuración; conversaciones y Markdown. |
| `h111_mico_ia`, `h298_agentes_apps`, `h295_agentes_ia` | El asistente dentro de Mico, Pluma, Macaco y el correo; agentes con herramientas (D295). |
| `h388_llm`, `h412_ia_fase2` | IA local con el motor propio `llm`, y el descargador de modelos (D380). |

Las pruebas de IA (`h105`, `h117`, `h239`) usan el servidor falso `tests/servidor_falso_ia.py`, y las de correo
(`h118`, `h289`, `h298`) el `tests/servidor_falso_correo.py`: no hay red ni clave real.

### 3.13 Navegador Cipó y NetSurf

| Prueba | Qué comprueba |
| --- | --- |
| `h47_cipo`, `h82_cipo_ventana`, `h124_cipo_abas`, `h127_navegador_extra` | El navegador Cipó: ventana, pestañas, cache, posición de lectura y enlaces en otra pestaña. |
| `h112_motor_web`, `h113_cipo_real`, `h271_cipo_css`, `h489_cipo_css_medios` | El motor web: una página HTML real con CSS y HTML5; zoom, tablas y overflow. |
| `h128_cipo_js`, `h135_qjs_dom`, `h488_cipo_js_dom`, `h137_dom_pseudo` | JavaScript (QuickJS) y el DOM de la página. |
| `h122_motor_img_tam`, `h123_cipo_imagens`, `h130_motor_transicoes`, `h132_reenvio_js` | Imágenes y su tamaño; transiciones CSS; reenvíos de página. |
| `h114_cipo_descargas`, `h487_rede`, `h487_servidor`, `h441_cipo_parpadeo` | Recursos por vuelta, descargas; la red del navegador; sin parpadeo. |
| `h349_cipo_diario`, `h373_cipo_ui` | Portada de diario y el Cipó moderno (pestañas, barra, marcadores). |
| `h153_netsurf` | NetSurf (D184): abre una página local y otra por HTTP. |
| `h125_quickjs`, `h155_qjs` | QuickJS en SaguiOS y en la terminal (`qjs`). |

`h487_servidor.py` es un servidor de pruebas para la red del Cipó, no una prueba: lo importa `h487_rede`.

### 3.14 Juegos, ports y aplicaciones grandes

Los juegos comerciales **no van en git**: sus datos van en `input_share/` (ver `docs/input_share.md`). Las
pruebas que los necesitan dependen de esos datos; las de juegos libres o de demostración no.

| Prueba | Qué comprueba |
| --- | --- |
| `h143_spider`, `h63_chip8`, `h94_chip8_roms`, `h247_buscaminas`, `h452_capibara` | Solitario Spider; CHIP-8 y SUPER-CHIP; el motor 2D Capibara (y su editor, `h460`). |
| `h136_opentyrian`, `h150_opentyrian_menu`, `h204_opentyrian_pantalla`, `h228_openjazz`, `h229_quake` | OpenTyrian, OpenJazz y Quake dentro de SaguiOS, desde el menú y a pantalla completa. |
| `h230_conquer`, `h246_cnc_fluido`, `h391_doom` | Command & Conquer, DOOM (Freedoom) y su fluidez. |
| `h235_gnuboy`, `h322_mgba`, `h321_emuladores`, `h294_dosbox` | Game Boy, GBA, emuladores de consolas y DOSBox con la Recreativa. |
| `h389_aoen`, `h398_aoen_multinucleo`, `h415_aoen_islas_diplomacia`, `h431_aoen_audio`, `h436_aoen_gpu`, `h461_aoen_multijugador` | AoEN: RTS, varios núcleos, islas, audio, dibujo por GPU y multijugador en red local. |
| `h374_freeciv`, `h377_openttd_paquete`, `h417_tzar`, `h444_brumacanto` | Freeciv, OpenTTD como paquete aparte, Tzar y Brumacanto (vóxeles). |
| `h660_micropolis` | Micropolis (D660): huellas del motor, sprites, licencias y ciudad en QEMU con capturas `H660-*`. |
| `h152_jclic`, `h379_jabuti` | Visor de JClic y el repositorio de actividades; Jabuti (bloques para niños). |
| `h459_apps_portables`, `h459b_apps_portables`, `h459c_visualpythons_portable`, `h324_apps_fuera`, `h458_ffmpeg` | Las aplicaciones portables; FFmpeg 8.1.3 en `/apps`. |
| `h477_valkey` | Valkey 8.0.2 dentro de SaguiOS. |

### 3.15 Compilación, imágenes, licencias y publicación

| Prueba | Qué comprueba |
| --- | --- |
| `h04_imagenes`, `h151_imagen_38mb`, `h418_imagen_debug` | Las imágenes para pendrive y VirtualBox; una imagen de 38 MB; la imagen de depuración (D418). |
| `h65_compat_antiguos` | Compatibilidad con PCs antiguos (fase A); reescribe `build/saguios.iso`. |
| `h95_ram_minima` | SaguiOS arranca con 32 MB de RAM. |
| `h81_licencias` | Auditoría de licencias y de la compilación (D109, mejora 057). |
| `h191_cpath` | Lo que va dentro de SaguiOS no ve las cabeceras del anfitrión (D191). |
| `h260_publicar` | El `tools/publicar.sh` y la publicación al repositorio público (D260). |
| `h319_subconjunto` | Prueba de unidad en el anfitrión del subconjunto de la libsagui. |

## 4. Cuidados

### KVM y TCG

- Con `SAGUI_KVM=1` (`--kvm`) la CPU es la del anfitrión, en este caso AMD. Lo que espera CPU Intel, como
  `h39_infopc`, falla solo con KVM: repetirlo sin KVM (`--repetir-falhas` lo hace).
- Sin KVM, QEMU usa **TCG** (emulación completa). Es lento, pero es el modo de la batería «normal».
- **TCG no es prueba de hardware real.** No comprueba límites de segmento, `CR4.OSFXSR` ni el orden de
  inicialización de un chipset de verdad. Para arranque y CPU, probar también con KVM y, si hace falta,
  en la máquina física.

### No correr la batería mientras se compila

`make` y la batería comparten `build/`. Si se compila mientras la batería corre, las pruebas arrancan una
imagen a medio hacer. Por eso `rodar_paralelo.py` compila primero y después lanza las pruebas, y el
coordinador marca la batería con `bateria.lock`. No se lanza la batería completa mientras
hay agentes compilando o probando: se espera a que terminen (AGENTS.md).

### Carga en WSL2

En WSL2 la **suma** de todo lo que corre (compilaciones, QEMU, agentes) puede colgar o reiniciar el PC
(2026-11-12). Reglas (AGENTS.md, «La batería: cuidado, el PC se reinicia»):

- una prueba cada vez mientras se desarrolla;
- la batería completa solo sin otros agentes compilando o probando, con `-j 2` o `-j 3` como mucho en
  WSL2, y con KVM `-j 4`;
- dejar todo commiteado antes de una batería larga;
- si hay que parar la batería, **parar el proceso** (por PID), no dejar QEMU a medias, y no matar el QEMU
  de `run_in_qemu.sh` (ese es el del usuario).

### Nunca probar sobre un build fallido

`make ... && python3 tests/...`, siempre con `&&`. Si el enlace falla, `make` no regenera la imagen y la
prueba arranca la vieja sin avisar (pasó dos veces con el SMP).

### Pruebas por capa

No todas las ramas necesitan la batería completa. Es la regla del proyecto:

| Qué se prueba | Cuándo | Qué se lanza |
| --- | --- | --- |
| **Rama** (característica) | Mientras se desarrolla y antes de integrarla | Solo lo afectado por el cambio. |
| **Versión X.Y** | Al integrar la versión en `main` | La **batería completa** en `main`. |
| **Versión X.Y.Z** (corrección) | Antes de publicarla | Lo afectado y las pruebas generales. |

## 5. Fallos y cómo mirarlos

1. Mirar `build/paralelo/<prueba>.log` (o la salida de la prueba suelta): el último `verificar` que pasó
   indica dónde se rompió.
2. La salida por serie y los ficheros de la prueba están en `build/paralelo/saida/<prueba>/` (`.serial`, `.mon`,
   imágenes y capturas).
3. Si falla solo con KVM, repetirla sin KVM antes de buscar una causa en el código.
4. Si falla en la batería con `-j` alto pero pasa sola, puede ser carga o memoria: repetirla sola y, si
   hace falta, con más `--mem`, antes de tocar el código.

## 6. Capturas de pruebas

Estas capturas están versionadas en `docs/capturas/`, se hicieron con datos sintéticos o libres (sin
juegos comerciales) y ilustran pruebas importantes.

![Escritorio de SaguiOS: prueba h20](capturas/H20-area-de-trabalho.png)

![Paisaje de SaguiGL (3D por software): prueba h405](capturas/H405-paisaje.png)

![Pantalla del instalador: prueba h149](capturas/H149-6-terminado.png)

![NetSurf abriendo una página local: prueba h153](capturas/H153-1-pagina-local.png)

![Cipó mostrando una página con el motor web real: prueba h113](capturas/H113-cipo-motor-real.png)

![Instalación desde CD: prueba h207](capturas/H207-1-instalar-desde-cd.png)

## 7. Dónde están las demás

- Lista completa: `ls tests/h*.py` (416 ficheros) y `ls tests/b[0-9]_*.py` (6).
- Por tema: `ls tests/h*<tema>*`, por ejemplo `ls tests/h*gpu*`, `ls tests/h*cipo*`, `ls tests/h*usb*`.
- Qué decisión o historia hay detrás: el número de la prueba es el de la `D` (`h101` = D130) o el de la
  mejora (`mejoras/NNN-*.md`), que aparecen en el docstring.
- Cómo se reorganizarán por capas: [`mejoras/149-reorganizar-pruebas.md`](../mejoras/149-reorganizar-pruebas.md).
