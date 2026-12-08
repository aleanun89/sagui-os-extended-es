# Más Wi-Fi integradas PCIe (D410, experimental)

Estado: **reconocimiento y lógica pura**; el Atheros AR9485 (`docs/wifi-ar9485.md`) tiene driver y el **AR9285** uno experimental (D511, `kernel/rede/ar5008.c`, sin probar en hardware). Lo demás está
marcado como experimental, **sin probar en hardware**.

## Qué hace hoy

Al arrancar, si no hay AR9485 (ni pincho USB), SaguiOS recorre el PCI y escribe en el registro (`dmesg | grep WPCI`) cada
tarjeta conocida:

```
[WPCI] Atheros AR9285 (168c:002b rev 01, subsistema 103c:xxxx) en 03:00.0: Atheros AR5008/AR9002 (ath9k, sin firmware), 1 cadena(s), 2,4 GHz, ROM: EEPROM 4K
[WPCI] experimental: reconocida pero sin driver todavia (firmware: ninguno); ver docs/wifi-pcie.md
```

Solo lee el espacio de configuración PCI; no toca la tarjeta. Sirve para saber con certeza qué lleva cada portátil.

## Tarjetas del catálogo (`kernel/rede/wifi_pcie_logica.h`)

| Chip | PCI | Familia | Cadenas | ROM | Firmware |
| --- | --- | --- | --- | --- | --- |
| **AR9285** | 168c:002b | AR5008 | 1 (2,4 GHz) | EEPROM «4K» (64 palabras, 376 bytes) | ninguno (**driver experimental D511**) |
| AR2427 | 168c:002c | AR5008 (como AR9285) | 1 | 4K | ninguno (driver D511) |
| AR9287 / AR9227 | 168c:002e / 002d | AR5008 | 2 | AR9287 (128 palabras, 727 bytes) | ninguno |
| AR9280/AR9281 | 168c:002a | AR5008 | 2, dos bandas | AR5416 (256 palabras, 3256 bytes) | ninguno |
| AR9380/AR9382/AR9580 | 168c:0030 / 0033 | AR9003 | 2-3 | AR9300 (bloques) | ninguno |
| **AR9485** | 168c:0032 | AR9003 | 1 | AR9300 | ninguno (**driver activo**, L850) |
| AR9462 / AR9565 | 168c:0034 / 0036 | AR9003 | 2 / 1 | AR9300 | ninguno |
| BCM4313 | 14e4:4727 | brcmsmac | 1 | SPROM/OTP | `bcm43xx-0.fw` y `bcm43xx_hdr-0.fw` |
| RT3090 | 1814:3090 | rt2800 PCI | 1 | EEPROM/eFuse | `rt2860.bin` |

## Plan por máquina

- **Toshiba L850 (AR9485):** sin cambios, sigue con `ar9485.c`.
- **Toshiba L635 (BCM4313, Broadcom):** brcmsmac (Linux, ISC) necesita el microcódigo `bcm43xx-0.fw` + `bcm43xx_hdr-0.fw`
  (610.812, linux-firmware). Licencia **LICENCE.broadcom_bcm43xx**: redistribuible completo y sin modificar, solo para chips Broadcom,
  con el acuerdo al lado; irá en `firmware/broadcom/` con su licencia (D073) cuando haya driver. El driver es un MAC propio
  (decenas de miles de líneas en brcmsmac con el PHY N): es una pieza aparte de varias semanas, no cabe aquí.
- **HP dv7 (probablemente AR9285):** con la radio apagada desaparece del PCI (el WMI de HP la enciende, D405). Con la imagen
  de esta rama, tras encender la radio, `dmesg | grep WPCI` dice qué tarjeta es. Si es AR9285, el siguiente paso es el driver
  AR5008: DMA de `ar5008.c`, tablas `ar9285_1_2`, calibración PA/IQ/ADC, ROM 4K (ya con su lógica y prueba aquí).
- **RT3090 (1814:3090):** `rt2800` es común con el RT3070 USB que hace otro agente en `v8.5.5.1-wifi-usb`. **No se duplica**: cuando
  esa rama aterrice, la lógica común (tablas de registros, formato de la EEPROM, mapa de canales) debe quedar en un
  `rt2800_logica.h` que use también la variante PCIe, y aquí solo se añade el acceso por MMIO y los anillos de DMA.
  Firmware `rt2860.bin` (v40), licencia `LICENCE.ralink-firmware.txt` (redistribuible).

## Driver AR5008/AR9002 (D511, experimental)

Hecho para el **AR9285/AR2427**: SREV antes de escribir, ROM 4K, tablas 1.2 y ganancia de TX, sintetizador, espurias, PDADC y
potencias, calibraciones (fuga de portadora, offset del PA, ruido, IQ), DMA AR5008, mismo `wifi buscar/conectar` que el AR9485.
AR9280/AR9287/AR9227/AR5416/AR9160: reconocidos (`[AR5008] ... familia reconocida, sin driver aún`), rechazados sin tocarlos.

### Probar en el HP dv7

1. Con el portátil apagado, encender la radio (botón táctil de Wi-Fi en blanco/azul, o «Wireless» activado en la BIOS F10) y
   arrancar SaguiOS. Si la radio se enciende con SaguiOS ya en marcha, la tarjeta no aparece (D405): reiniciar.
2. `dmesg | grep -e AR5008 -e WIFI -e WPCI` : debe salir `tarjeta Atheros AR9285 (168c:002b ...)`, `SREV ...: versión de MAC c0`,
   `ROM 14.x, MAC ...` y `chip listo, canal 1`. Si falla, la línea `no arranca en el paso N: motivo` dice dónde.
3. `wifi estado`, `wifi buscar` (lista de redes con señal), `wifi conectar SSID clave`, `ping 1.1.1.1`.
4. Traer: `dmesg > /home/ar5008.txt` (con la línea `[AR5008] SREV ... rx ... tx ...`) y la salida de `wifi buscar`.

## Qué faltaba para el driver AR9285/AR9287 (antes de D511)

1. Sustituir las macros `AR_SREV_*` (hoy fijas al 9485 en `ar9485.c`) por la versión leída (`wpci_ath_srev`).
2. DMA del AR5008 (descriptores `ar_tx_desc`/`ar_rx_desc` de 20 palabras), distinto del de 128 bytes del AR9003.
3. Tablas de inicio del AR9285 1.2 (`ar9285_1_2_*`) y la rutina `ar9280_set_synth` (la palabra ya está calculada y probada).
4. ROM 4K: lectura por palabras (`AR_EEPROM_OFFSET`), magia, suma, y la tabla de potencias (la estructura ya está medida:
   376 bytes) con la interpolación de `ar9485_logica.h`.
5. Calibración (PA offset del AR9285, IQ, ruido) y el ciclo de vida igual que el del AR9485.

## Probar en las máquinas

Los portátiles pueden estar apagados: las órdenes están en `/home/aanun/SO/private/wifi-pcie/<máquina>/ORDENES.txt`
junto a un kernel de prueba.

## Intel iwlwifi: AX201 y familia (D516, ficha y plan)

Estado: **solo reconocimiento** (`wifi compatibles 8086:a0f0` y `[WPCI]` en el registro). Sin driver, sin tocar la tarjeta
salvo la fase 3 (experimental y apagada). Tarjeta de referencia: el Wi-Fi integrado del Lenovo Tiger Lake del mantenedor,
`00:14.3 8086:a0f0` (rev 20).

### Qué es

- **AX201 en CNVi** (Intel Wireless Connectivity integrado): la parte MAC va **en el chipset** (el PCH, en 00:14.3) y la radio
  en un módulo aparte (CRF). Por eso el identificador PCI es el del chipset y no hay ranura M.2 que mirar.
- Es casi **FullMAC**: el firmware de la tarjeta hace la pila 802.11 (MVM, escaneo, asociación, cifrado, ahorro de energía).
  El driver carga el firmware, le manda comandos por colas DMA y recibe eventos. Un driver completo son decenas de miles de
  líneas; aquí solo se planifica.
- Linux lo lleva en `iwlwifi` (familia «22000»: `iwl_qu_*` para AX201, `iwl_ax200_*` para la PCIe 2723 y `iwl_so_*`/`iwl_ax210`
  para las siguientes). Fuente de los identificadores: `drivers/net/wireless/intel/iwlwifi/pcie/drv.c` (torvalds/linux, master).

### Identificadores PCI (tabla de `iwlwifi`, comprobada en el código fuente)

| Chip | PCI | Bus | Familia (Linux) | Firmware (linux-firmware) | Cadenas | 5 GHz |
| --- | --- | --- | --- | --- | --- | --- |
| **AX201** (Tiger Lake) | **8086:a0f0** | CNVi | Qu (`iwl_qu_long_latency`) | `intel/iwlwifi/iwlwifi-QuZ-a0-hr-b0-NN.ucode` o `iwlwifi-Qu-c0-hr-b0-NN.ucode` | 2 | sí |
| AX201 (Ice Lake) | 8086:34f0 | CNVi | Qu (`medium_latency`) | igual | 2 | sí |
| AX201 (Comet Lake) | 8086:02f0 / 06f0 | CNVi | Qu | igual | 2 | sí |
| AX201 (Jasper Lake) | 8086:4df0 | CNVi | Qu (`medium_latency`) | igual | 2 | sí |
| AX201 (otras) | 8086:3df0, 43f0 | CNVi | Qu | igual | 2 | sí |
| **AX200** | **8086:2723** | PCIe (M.2) | Qu/HR (`iwl_ax200_mac_cfg`) | por confirmar en `cfg/` (familia Qu/HR) | 2 | sí |
| AX210 | 8086:2725 | PCIe (M.2) | Ty/GF (`iwl_ty_mac_cfg`) | por confirmar en `cfg/ax210.c` | 2 | sí (y 6 GHz) |
| familia So (Alder Lake CNVi, p. ej. AX211) | 8086:51f0 / 7af0 | CNVi | So | por confirmar en `cfg/` | 2 | sí (y 6 GHz) |
| **7265 / 7265D** (familia 7000; **confirmada**, D612) | **8086:095a** / 095b | PCIe (M.2) | 7000 (iwlmvm, transporte gen1) | `iwlwifi-7265D-29.ucode` / `iwlwifi-7265-17.ucode` | 2 | sí (2,4 GHz probada) |

NN = versión de la API del firmware (50 a 77 en el commit fijado, ver abajo). El driver de Linux toma la más alta que
entiende; SaguiOS fijará una sola.

**Nota (corrección del plan inicial):** en Linux, 8086:51f0 y 8086:7af0 son la familia **So** (Alder Lake), no AX201.
En la ficha del catálogo (`kernel/rede/wifi_pcie_logica.h`) se reconocen como «Intel familia So», no como AX201.

### Firmware y licencia

- Fuente: **linux-firmware**, commit fijo `66a9a75560fcb9fa1db6615e7ea3922ce0dbefea` (HEAD del 2026-11-28).
- **Desde la fase A se usa la API 77** (la de iwx): `iwlwifi-QuZ-a0-hr-b0-77.ucode`, `iwlwifi-Qu-c0-hr-b0-77.ucode`,
  `iwlwifi-Qu-b0-hr-b0-77.ucode`, `iwlwifi-ty-a0-gf-a0-77.ucode` y `iwlwifi-ty-a0-gf-a0.pnvm`, y la licencia
  `LICENSES/LICENCE.iwlwifi_firmware` (está en `LICENSES/`, por eso no aparecía). SHA-256 en `tools/iwlwifi_firmware.sh`.
- Ficheros de la primera ficha (ya no se usan): `iwlwifi-QuZ-a0-hr-b0-59.ucode`
  (SHA-256 `d63d13b6091ad023bb12d89f325b00a45c7ebbe5ee55fd71815b746b14db182a`, 1 299 660 bytes) e
  `iwlwifi-Qu-c0-hr-b0-59.ucode` (SHA-256 `52c3182d37d9c6c9d0fc0acf8faecefb99bbc2055eb1ae5243309e28597e1272`, 1 300 780 bytes).
- Licencia: WHENCE la declara «Redistributable. See LICENCE.iwlwifi_firmware». **El texto de esa licencia no se ha podido
  bajar todavía** (las URL de kernel.org y GitLab que probé devuelven una página de «no encontrado»): antes de meter el
  firmware en `firmware/` con su licencia (D073), hay que traerla y comprobar su SHA-256. Hasta entonces, el firmware no va en git:
  `tools/iwlwifi_firmware.sh` lo baja a `input_share/firmware/iwlwifi/` (fase 3).
- Los datos de versión (`59.601f3a66.0`) salen de WHENCE; el firmware más nuevo (77) no se ha probado con ningún cálculo.

### Fase A (driver, 2026-11-28): arrancar, firmware y NVM

`kernel/rede/wifi_iwlwifi.c` (lógica pura en `wifi_iwlwifi_logica.h`), un solo driver para la AX201 (CNVi, 22000) y la AX210
(PCIe, gen3). Ver la ampliación de D516. **Apagado salvo que se pida**: línea `iwlwifi 1` (fase A) o `iwlwifi 2` (fase B, buscar) en
`/etc/wifi-desempenho.conf` cuando la configuración del sistema va aparte (D371, lo normal: así en el U7411) o, si no,
en `/home/.config/wifi-desempenho.conf`, y reiniciar. La línea `[WIFI] Intel iwlwifi: ... apagado` dice qué fichero mira. En el registro (`dmesg`), líneas `[IWL]`:

| Línea | Qué dice |
| --- | --- |
| `[IWL] 8086:a0f0 BAR0 ...: CSR_HW_REV ... CSR_HW_RF_ID ...` | identificación (antes de escribir nada) |
| `[IWL] variante: ...; firmware ...` | la variante y el fichero que pide |
| `[IWL] firmware 77.... : N secciones (LMAC, UMAC, paginación), IML, ALIVE vN, NVM vN` | el fichero se entiende |
| `[IWL] hardware listo (GP_CNTRL ..., HW_IF_CONFIG ...); interruptor de radio ...` | `start_hw` bien |
| `[IWL] ALIVE en N ms (v6): LMAC ..., UMAC ..., SKU ...` | el firmware arrancó |
| `[IWL] INIT_COMPLETE` y `[IWL] NVM v...: MAC ..., bandas, antenas, LAR, N canales` | fase A completa |
| `[IWL] fase A: FALLO en «paso»: motivo` (+ `CSR_INT`, tabla de error de la UMAC) | dónde se quedó |

`wifi` muestra lo mismo en una línea (estado «falló» con «fase A bien: firmware ..., MAC ...» mientras no haya búsqueda).

### Fases C y D (conectar), 2026-11-30: versiones de cada orden leídas del firmware

Con `iwlwifi 3` (conectar). Cada orden de la conexión toma su versión de la tabla `CMD_VERSIONS` del propio `.ucode` (como
Linux e iwx), y el driver solo manda las que sabe montar. Lo que anuncia el firmware 77 de la AX201 (`QuZ-a0-hr-b0-77`,
igual en `Qu-c0`/`Qu-b0`) y lo que monta el driver:

| Orden (grupo:código) | Firmware 77 | Formato que se manda |
| --- | --- | --- |
| PHY_CONTEXT (01:08) | v4, capacidad UHB | `iwl_phy_context_cmd` con el canal de 8 bytes: 32 bytes (v1/v2: 36/40) |
| RLC_CONFIG (05:08) | v2 | 32 bytes, versión 2 en la cabecera; las cadenas de RX salen de PHY_CONTEXT |
| MAC_CONTEXT (01:28) | v5 | `iwl_mac_ctx_cmd`, 148 bytes; asociada solo con el DTIM de la última baliza (como Linux) |
| BINDING_CONTEXT (01:2b) | v2, BINDING_CDB | 28 bytes con `lmac_id` (24 sin BINDING_CDB) |
| ADD_STA / REMOVE_STA (01:18 / 01:19) | v12 / v2 | 48 bytes (estación 0 = el punto de acceso) / 4 |
| SCD_QUEUE_CONFIG (05:17) | v3 | ADD/REMOVE de 36 bytes; el número de cola lo elige el firmware |
| SESSION_PROTECTION (03:05) | v1 | 24 bytes (la v2 es por enlace, API MLD: no se sabe) |
| TX_CMD (01:1c) | v9 (respuesta v7) | `iwl_tx_cmd_v9` (22000) y tasa en formato 2; la AX210 (v10) la de gen3 |
| TLC_MNG_CONFIG (05:0f) | v4 | 28 bytes (también v2 y v3) |
| SF_CFG, MCAST_FILTER, MAC_PM_POWER_TABLE | v3, v1, v1 | 92, 12 y 40 bytes (sin ahorro de energía) |

**Probar en el U7411** (sin el pincho AIC8800, que se quedaría el Wi-Fi):

1. En `/etc/wifi-desempenho.conf` (o el que diga la línea `[WIFI] Intel iwlwifi`), dos líneas: `iwlwifi 3` e `iwlwifi detalle`
   (la segunda pone en el registro cada orden al firmware con sus bytes y su respuesta). Reiniciar.
2. `wifi` (debe decir fase C lista), `wifi buscar`, `wifi conectar SSID CLAVE`.
3. Si conecta: `ifconfig`, `ping -c 3 8.8.8.8` (o el router) y `wifi` (tasa y contadores).
4. Pase lo que pase: `dmesg > /home/iwl-fase-c.txt` (o `dmesg | grep IWL`), y devolver ese fichero.

Ajustes de la Intel en `wifi-desempenho.conf`, uno por línea: `iwlwifi 1|2|3` (fase), `iwlwifi detalle` (cada orden en
el registro) e `iwlwifi sondeo` (sin MSI, solo sondeo cada 10 ms, como antes del 2026-12-04). Para conectar sin 802.11n:
`ht 0`. En las Intel sin confirmar (la AX201) el MSI y la 802.11n van **apagados de serie** hasta probarlos en el U7411:
`iwlwifi_msi 1` e `iwlwifi_ht 1` los encienden (la 7265, confirmada, los lleva siempre).

Qué mirar en el registro:

| Línea | Qué dice |
| --- | --- |
| `[IWL] CMD_VERSIONS del firmware: N entradas ...` y una línea por orden | versión que pide el firmware, la que se manda y si el driver la sabe |
| `[IWL] fase C, paso N/7: ...` | por dónde va (PHY, RLC, MAC, binding, estación, cola, sesión) |
| `[IWL] ORDEN (gg:cc): RECHAZADA / SIN RESPUESTA; enviada vN, ... el firmware anuncia vM` | la orden que falló, con la respuesta y los bytes enviados |
| `[IWL]   REPLY_ERROR: tipo ..., orden ..., secuencia ...` | el error que devolvió el firmware |
| `[IWL]   la UMAC ha caído (SW_ERR)` + `tabla de error de la UMAC` | el firmware se colgó (el primer número de la tabla es el código) |
| `[IWL] fase C: cola de envío: respuesta 8 bytes, cola N, puntero 0` | la cola de envío quedó bien |
| `[IWL] > gg:cc vN ... : bien/RECHAZADA` | con `iwlwifi detalle`, cada orden |
| `[IWL] TX ... por la cola N` y `respuesta de TX: estado 0001` | las tramas salen (1 o 2 = enviada) |
| `[IWL] fase D: ...`, `DTIM de la última baliza` y `fase D: asociada (AID N)` | la asociación en el firmware |

### Plan por fases

1. **Reconocimiento (hecho, D516):** catálogo con los IDs de arriba; `[WPCI] Intel AX201 (iwlwifi), sin soporte todavia`.
2. **Lectura de identificación (apagada por defecto):** mapear BAR0 (64 bits, sin escribir la tarjeta), con el «MAC access
   request» (`CSR_GP_CNTRL` bit 3, en `iwl-csr.h`) y leer `CSR_HW_REV` (0x028, tipo en bits 4-15, paso 2-3, guion 0-1)
   y `CSR_HW_RF_ID` (0x09c). Se deja en el registro. Compilado detrás de `SAGUI_IWLWIFI_SONDA` (0 por defecto).
3. **Firmware y carga (sin hacer):** `tools/iwlwifi_firmware.sh` a `input_share/`; leer el `ucode` (TLV: instrucciones, datos,
   versión de la API), cargar en SRAM por DMA (FH), esperar `ALIVE` y la calibración.
4. **Comandos y red (sin hacer):** `ADD_STA`, `SCAN`, `TX/RX` en las colas, eventos; después el mismo `wifi buscar/conectar` que el AR9485.

Fuera de este plan: Bluetooth (en la misma tarjeta CNVi, otro driver: `btintel`) y el 6 GHz.

### Referencias y licencias

- `iwlwifi` de Linux: `iwl-csr.h`, `iwl-prph.h` e `iwl-fh.h` son **GPL-2.0 OR BSD-3-Clause** (cabecera SPDX): se pueden citar.
- `iwx(4)` de OpenBSD (ISC): `if_iwx.c`, `if_iwxreg.h`, más pequeño y legible. Solo como referencia de lectura, sin copiar código.
- Citas en `docs/terceros.md` (D516).

## Intel Dual Band Wireless-AC 7265 (familia 7000, D612)

`8086:095a` y `8086:095b` (portátiles de 2015-2016; el HP EliteBook 745 G3 del mantenedor lleva la `095a`, subsistema
`8086:5010`). Es otra familia que la AX201: iwlmvm con el transporte PCIe antiguo («gen1»), firmware cargado por el FH e imagen
INIT aparte. El código está en `kernel/rede/wifi_iwlwifi_gen1.inc` y se usa desde el mismo driver (`wifi_iwlwifi.c`) y los mismos
ajustes. **Confirmada en hardware real (2026-12-08, HP EliteBook 745 G3, 7265D):** se enciende sola y busca y conecta como
el pincho (fase C) sin nada en `/etc/wifi-desempenho.conf`; `iwlwifi 0` la apaga, `iwlwifi 1` o `iwlwifi 2` la dejan en la fase
A o B para depurar e `iwlwifi_lq 0` quita la tabla de reintentos (datos a 12 Mb/s fijos). Medido en HT20 a -33 dBm: bajada 3,0
MB/s, subida 2,1 MB/s (`nc`), sin pérdidas. La AX201 y las demás Intel siguen experimentales (solo con `iwlwifi 1/2/3`).

| Variante | Cómo se sabe | Firmware (`input_share/firmware/iwlwifi/`, `tools/iwlwifi_firmware.sh`) |
| --- | --- | --- |
| 7265D | `CSR_HW_REV` tipo 0x021 (línea `[IWL] 8086:095a ... MAC 021`) | `iwlwifi-7265D-29.ucode` (SHA-256 `c52bcaa0…`) |
| 7265 | cualquier otro tipo | `iwlwifi-7265-17.ucode` (SHA-256 `91f69930…`) |

Ambos de linux-firmware, commit `66a9a75560fcb9fa1db6615e7ea3922ce0dbefea`, con `LICENCE.iwlwifi_firmware`. Hacen falta en la
imagen: `tools/iwlwifi_firmware.sh` y compilar con `INPUT_SHARE`.

### Depurarla paso a paso (como se probó en el HP EliteBook 745 G3)

0. Imagen con el firmware (`tools/iwlwifi_firmware.sh --comprobar` y `make ... INPUT_SHARE=...`). Interruptor de Wi-Fi del
   portátil encendido (la NVM se lee igual con él apagado, pero no se buscará).
1. **Solo la fase A**: `iwlwifi 1` en `/etc/wifi-desempenho.conf`, reiniciar, `dmesg > /home/iwl7265-a.txt`. Debe salir la
   variante, `imagen INIT cargada`, `ALIVE (INIT)`, la `NVM` con la MAC y `INIT_COMPLETE ... calibraciones guardadas`, y después
   `tarjeta parada`.
2. **Fase B**: `iwlwifi 2`, reiniciar, `wifi buscar`, `dmesg > /home/iwl7265-b.txt`. Debe salir `ALIVE (normal)`,
   `calibraciones devueltas al firmware`, `fase B (7265): firmware normal listo` y `búsqueda de N canales: M tramas`.
3. **Conectar**: `iwlwifi 3` e `iwlwifi detalle`, reiniciar, `wifi conectar SSID CLAVE`; si conecta, `ifconfig` y
   `ping -c 3` al router. Pase lo que pase, `dmesg > /home/iwl7265-c.txt`.

| Línea | Qué dice |
| --- | --- |
| `[IWL] 7265: imagen INIT/normal cargada: N secciones, M trozos en T ms` | el DMA del FH funciona |
| `[IWL] 7265: el trozo de firmware a X (...) no termina en 1 s: CSR_INT ... TCSR9 ... TSSR ...` | el DMA de servicio no acaba (los registros dicen dónde) |
| `[IWL] 7265: sin ALIVE bueno tras N ms ...` | la CPU de la tarjeta no arrancó (estado, error del firmware o del hardware) |
| `[IWL] 7265: base del planificador: ALIVE X, SCD_SRAM_BASE Y` | si difieren, se usa la segunda (como iwm) |
| `[IWL] 7265: NVM sección S desde D: ...` | falló la lectura de la NVM |
| `[IWL] 7265: INIT_COMPLETE en N ms: K calibraciones (...)` | la calibración inicial |
| `[IWL] 7265: ORDEN (gg:cc, N bytes): RECHAZADA / SIN RESPUESTA` + respuesta y bytes | qué orden falló |
| `[IWL] tabla de error de la LMAC en X: ...` | el firmware se cayó (el segundo número es el código de error) |
| `[IWL] fase C, paso N/5` y `fase D (7265): asociada` | la conexión |
| `[IWL] 7265: respuesta de TX: estado 0001` | (con `iwlwifi detalle`) las tramas salen |

### Referencias

- `iwm(4)` de OpenBSD (`if_iwm.c`, `if_iwmreg.h`, rev. 1.419; ISC): secuencia, valores y estructuras (desplazamientos
  comprobados compilando las suyas). Código propio, nada copiado.
- `iwlwifi` de Linux (`pcie/trans.c`, `pcie/tx.c`, `pcie/rx.c`, `mvm/fw.c`, `iwl-fh.h`, `iwl-prph.h`; GPL-2.0 OR BSD-3-Clause)
  solo para contrastar (p. ej. la variante 7265D y el `txchain_info` sin desplazar).
- Decisión D612; citas en `docs/terceros.md`.
