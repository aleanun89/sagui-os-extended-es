# La pila de red: recepción, TCP y cómo medir la velocidad

La pila IPv4 está en `kernel/rede/` (`rede.c`: Ethernet, ARP, IP, ICMP, UDP, DHCP, DNS y la
tarea «rede»; `tcp.c`: TCP; `socket.c`: los sockets; `tunel.c`: WireGuard). Corre siempre con
las interrupciones apagadas: en la interrupción de la tarjeta (`ao_irq`) o en la tarea «rede».
Los drivers que necesitan esperar (Wi-Fi USB, Ethernet USB) nunca entran en la pila: dejan las
tramas en una cola y su propia tarea las mueve (D215, D433). La elección de la ruta tampoco espera
ni cede la CPU: solo mira el estado de las interfaces que la tarea «rede» ya leyó.

## Varias interfaces a la vez (D445)

Desde la v8.5.5.3 la pila tiene **varias interfaces activas a la vez** (hasta 4): las tarjetas PCI
(`eth0`, `eth1`... en el orden en que se buscan: e1000, RTL8139, NE2000 PCI, RTL8169/Atheros),
el Ethernet USB (`ure`, D433: `eth0` si no hay tarjeta PCI, si no la siguiente) y la Wi-Fi (`wlan0`,
D215, cuando está conectada). Antes había una sola: la Wi-Fi conectada aparcaba la `eth0` y el
USB solo se usaba sin tarjeta PCI.

- **Cada interfaz** (`iface_t` en `rede.c`) tiene su tarjeta, su dirección, máscara, puerta de
  enlace y DNS, su DHCP (estado, xid, concesión) y su desactivación (`ifconfig eth1 down`). Las
  entradas ARP y los paquetes que esperan respuesta ARP son de una interfaz; un ARP solo se
  contesta por la dirección de la interfaz por la que llegó.
- **Rutas** (sin tabla aparte, salen de las interfaces, como en Linux con una dirección por
  interfaz; `ifconfig route` o `ip route` las enseña):
  1. la **red local** de cada interfaz con dirección (`ip & máscara`, sin puerta de enlace); si
     dos interfaces están en la misma red, gana la de máscara más larga y, a igualdad, la mejor por
     métrica;
  2. una **ruta por defecto** por cada interfaz con puerta de enlace, con su **métrica** (cable 100,
     Wi-Fi 600; `ifconfig eth1 metric 50` o Configuración > Red > Interfaces): gana la de métrica
     menor **entre las que tienen enlace y no están desactivadas**; si ninguna lo tiene, la de métrica
     menor igualmente (con una sola tarjeta, sin cable, se intenta como siempre). A igualdad de
     métrica, la de índice menor (`eth0` antes que `eth1`).
  3. **El origen manda**: un paquete cuya dirección de origen es de una interfaz que puede llevarlo
     (está en su red local, o tiene puerta de enlace) sale por esa interfaz. El TCP guarda la dirección
     local de cada conexión (la que usó al abrirla, o a la que llegó el SYN): las conexiones siguen por
     su interfaz aunque cambie la ruta por defecto, y las respuestas a una conexión entrante salen con
     la dirección a la que se llamó. Las respuestas a un ping, igual.
- **Al caer una interfaz** (sin enlace, desactivada, el USB retirado o la Wi-Fi desconectada), la ruta
  por defecto pasa sola a la siguiente; la tarea «rede» mira el enlace de cada tarjeta en cada vuelta
  (`atualizar_enlaces`) y, con más de una interfaz, deja en el registro `[REDE] eth0: enlace caído` y
  `[REDE] ruta por defecto: eth1 (puerta 10.0.3.2)`. Las conexiones TCP que iban por la que cayó se
  pierden (su dirección ya no sale por ningún sitio que la conozca); al cambiar de red por defecto se
  vacía la caché de DNS.
- **La interfaz principal** es la de la ruta por defecto (o, si no hay, la primera con dirección): la
  que ven las llamadas sin nombre de interfaz (`REDE_CONSULTAR`, `INFO_REDE`, la bandeja de la barra,
  la línea del arranque), y **su DNS es el del sistema**. `SIS_CONFIG_REDE` lleva en el tercer argumento
  el nombre de la interfaz (`"eth1"`; 0 = la principal: todo lo compilado antes sigue igual).
- **ABI**: `info_rede_t` gana `metrica`, `rota_padrao`, `usb` y `wifi` sacados de los últimos 8 bytes de
  `diagnostico` (el tamaño no cambia); `info_arp_t.interface` (antes `reservado`) dice de qué interfaz es
  cada entrada; `INFO_INTERFACES` da hasta 6 (las físicas en orden, `wg0` y `lo`); `REDE_METRICA` (11).
- **IRQ**: una sola función (`ao_irq`) para todas las líneas de las tarjetas; dos tarjetas pueden
  compartir línea. Una tormenta en una línea sin dueño pasa todas a sondeo.
- **Límites**: cada driver lleva una sola tarjeta (dos e1000: solo la primera); sin enrutamiento entre
  interfaces (SaguiOS no reenvía paquetes de una red a otra); la dirección fija y el DNS a mano se
  ponen con `ifconfig` (Configuración solo renueva, activa/desactiva y cambia la prioridad); la métrica
  no se guarda entre arranques.
- **Con una sola tarjeta nada cambia**: mismos nombres, mismos mensajes del registro y de `ifconfig`
  (la métrica y la ruta por defecto solo se enseñan con más de una interfaz).

## Varios adaptadores Wi-Fi y la prioridad guardada (D604)

- Cada adaptador Wi-Fi (la tarjeta interna y los pinchos USB, uno por driver, hasta cuatro) tiene su interfaz `wlanN`, con su MAC,
  su DHCP y su IP, y su propia tarea en el kernel. `wifi adaptadores` los lista; `wifi -i wlan1 buscar|conectar|desconectar|estado`
  elige uno (sin `-i`, el principal: el conectado o, si no, el de mejor métrica).
- La prioridad (métrica) de cada interfaz se guarda en `rede.conf` (`/etc/rede.conf` con la configuración de la máquina separada,
  si no `/home/.config/rede.conf`): `metrica <MAC> <N>`. La escriben `ifconfig eth1 metric 50` y Configuración > Red > Interfaces;
  el kernel la aplica al aparecer la interfaz.
- La ruta por defecto y el DNS van por la interfaz de mejor métrica con enlace; las demás quedan de respaldo y la ruta pasa a la
  siguiente si la principal se cae. Nunca se reenvía tráfico entre interfaces.
- Las redes Wi-Fi recordadas valen para cualquier adaptador o solo para uno (`wifi conectar --ligar`, `wifi ligar SSID wlanN|todos`);
  un adaptador que no se ha usado nunca a mano no se conecta solo a una red abierta.
- La bandeja, con más de una interfaz, las lista todas (con la VPN) y abre Configuración > Red > Interfaces, que enseña una tarjeta
  por interfaz.

## Recepción (D437)

- Cada vuelta (`processar_chegadas`) vacía la tarjeta hasta **64 tramas** (`RX_POR_VOLTA`, un
  anillo). Si llega al tope, la tarea «rede» vuelve enseguida, cediendo antes el turno, hasta 4
  vueltas seguidas (`VOLTAS_SEGUIDAS`) en vez de esperar al tic siguiente (10 ms). Desde la
  interrupción, con el tope alcanzado, se despierta a la tarea.
- Con IRQ, cada interrupción hace una vuelta; sin IRQ («sin IRQ (sondeo cada 10 ms)» en
  `ifconfig`), la tarea hace una vuelta por tic.
- Lo que la vuelta no puede arreglar es lo que la tarjeta no ha entregado aún: el anillo de la
  RTL8169 (32 descriptores) o de la RTL8139 (8 KB) se llena antes en sondeo a 1 Gb/s, y el
  Ethernet USB (`ure`) trae una sola transferencia por tic. Eso es de la v8.5.5.3 (IRQ/MSI,
  varias lecturas USB en vuelo).

## TCP (D046, D437, D679)

| | Hasta la 8.5.5.1 | 8.5.5.2 (D437) | Desde la 8.5.9.3 (D679) |
|---|---|---|---|
| Anillo de recepción (ventana) | 32 KB | 128 KB | 512 KB con más de 128 MB de memoria baja libre, 256 KB con más de 32 MB, 128 KB si no (mitad si no hay memoria seguida, hasta 32 KB) |
| Anillo de envío | 16 KB | 64 KB | la mitad del de recepción |
| Escala de ventana (RFC 7323) | no | escala 2 | la del anillo (4 con 512 KB), solo si el otro lado también la ofrece |
| ACK | uno por segmento | retrasado: uno cada dos segmentos llenos o a los 40 ms | igual; inmediato también al llenar un hueco |
| Fuera de orden | se tira | se tira | se guarda en su sitio del anillo y se anuncia con SACK (RFC 2018) |
| Control de congestión | no | no | NewReno (RFC 5681/6582), ventana inicial de 10 segmentos (RFC 6928) |
| Pérdidas al enviar | go-back-N | go-back-N | con SACK, solo los huecos (RFC 6675); sin SACK, NewReno |
| Marcas de tiempo (RFC 7323) | no | no | sí, si el otro lado las ofrece: RTT tras reenvíos y PAWS |
| Tarjeta llena al enviar | el segmento salía al vencer el RTO | el envío espera al siguiente ACK o tic | igual |

- **Opciones del SYN**: MSS, SACK permitido, marcas de tiempo y escala (20 bytes, como Linux). El
  SYN+ACK solo lleva las que traía el SYN del otro lado. Sin la opción de los dos lados no hay
  escala y la ventana anunciada se queda en 64 KB como mucho (el slirp de QEMU es así: no tiene
  escala, SACK ni marcas de tiempo). La ventana del SYN nunca va escalada.
- **ACK retrasado**: solo para un segmento lleno (el mayor visto, a partir de 536 bytes), nuevo,
  en orden, que cupo entero y sin FIN, y como mucho uno pendiente. Lo pequeño (SSH interactivo,
  el final de una respuesta), lo repetido o fuera de orden, lo que llena un hueco, el FIN y el SYN
  llevan el ACK en el acto. Cualquier segmento que salga (datos, ventana) lleva el ACK.
- **Envío detenido**: `ip_enviar` sigue devolviendo `true` cuando la trama «sale» al cable; el TCP
  pregunta a `rede_envio_recusado()` si la tarjeta no tenía hueco (la cola del `lo` o del túnel
  llena ya hacía devolver `false` a `ip_enviar`) y, en los dos casos, no da el segmento por enviado.
- **RTO** (RFC 6298): RTT en milisegundos por el TSC (los tiques son de 10 ms), también el del
  SYN; con marcas de tiempo, también de los segmentos reenviados. Mínimo 200 ms, máximo 10 s.
- Sin «keep-alive», TIME-WAIT, CUBIC, RACK ni «pacing».

## Medir

- En una máquina real: `dmesg | grep REDE`. Cada conexión de las 8 primeras deja
  `[REDE] TCP ip:puerto: MSS 1460, ventana 128 KB con escala de ventana (escala 2, la del otro lado 7)...`,
  y cada 10 s con tráfico sale
  `[REDE] rx N KB/s, tx M KB/s; T tramas en V vueltas (media, hasta X por vuelta; tope 64: K veces)`
  (con «, por sondeo» si no hay IRQ). Una media cerca de 1 trama por vuelta con mucho tráfico
  quiere decir que la tarjeta entrega de una en una.
- Las conexiones con pérdidas dejan al cerrarse (las 8 primeras)
  `[REDE] TCP ip:puerto fin: N KB recibidos (F segmentos fuera de orden), M KB enviados, R reenvíos, T RTO, C recuperaciones; cwnd W KB, RTT X ms`.
- En QEMU: `tests/h437_velocidad_red.py` (con `SAGUI_VAZAO_MEDIR=1` solo mide y saca la tabla) y
  el programa `/testes/vazao baixar|subir|muchas|escutar`.
- **Con retardo y pérdida, contra el TCP de Linux** (D679): `tests/h677_tcp_perdida.py`. Sin sudo:
  se mete en un espacio de nombres de usuario y de red (`unshare -rn`), crea una `tap0` para el QEMU
  y pone `tc netem` en los dos sentidos (el de subida por un `ifb0`). Perfiles «local», «50ms» y
  «50ms+1%» (25 ms por sentido, 50 Mb/s, 1 % de pérdida por sentido); con `SAGUI_H677_MEDIR=1` solo
  mide, `SAGUI_H677_PERFILES=50ms+1%` elige perfiles y `SAGUI_H677_REPETIR=n` repite. La tabla
  trae, del lado de Linux (TCP_INFO), los segmentos que tuvo que reenviar y las opciones negociadas.

## Broadcom BCM5762 (`bge`, D611): qué mirar en el registro

La Ethernet del HP EliteBook 745 G3 (PCI `14e4:1687`) la lleva `kernel/rede/bge.c` (la parte pura,
probada en el anfitrión por `h608`, en `bge_logica.h`). **Probada en el HP 745 G3** (ASIC 5762 B0, chip id
`05762100`, 2026-12-03: 1000 Mb/s, DHCP y tráfico sin errores): esa revisión **se enciende sola** al arrancar.
Otra revisión de la 5762 sigue **experimental**: al arrancar solo se detecta (sin escribir nada en la tarjeta) y se
enciende con `ifconfig eth0 experimental`. Funciona **por sondeo**
(sin IRQ: el 745 G3 no le da línea INTx), como las demás tarjetas sin interrupción.

**Antes de encender una revisión experimental en un equipo cuya única conexión es la Wi-Fi**, comprobar que `ifconfig` enseña la `eth0`
Broadcom «sin activar» (si no la hay, `eth0` es un alias de la única interfaz, la `wlan0`) y bajar su prioridad para que
la ruta por defecto siga en `wlan0`: `ifconfig eth0 metric 900` (vale también con la tarjeta aún sin activar; con esa
métrica, la `wlan0` gana también si el cable va a la misma red local). Las
conexiones TCP abiertas siguen por su interfaz pase lo que pase (D445).

Cada paso deja una línea `[BGE]` en `dmesg`, en este orden:

| Línea | Qué dice | Si falla |
|---|---|---|
| `[BGE] 01:00.0 (14e4:1687 rev 10) ... chip id 05762xxx (ASIC 5762 A0) ...` | detección (al arrancar) | `ASIC` distinto de `5762`: el driver no se encenderá |
| `[BGE] estado de la BIOS: ... APE firma 41504521 estado ...` | lo que dejó la BIOS, solo leído | firma `41504521` («APE!») = hay firmware de gestión |
| `[BGE] PCI: D0 -> D0, comando ... DevCtl ... (carga N, lectura N bytes)` | encendido de la parte PCI | `la tarjeta no responde`: registros a `ffffffff` |
| `[BGE] APE: firma ..., estado ... -> en marcha (se usan sus cerrojos); firmware DASH v...` | firmware de gestión (APE) | `con firma pero no listo` o `sin firmware`: no se usan sus cerrojos |
| `[BGE] MAC xx:xx:... (de la SRAM (firmware))` | la MAC | `(inventada)`: ni la SRAM ni la BIOS la tenían |
| `[BGE] reinicio del nucleo en N us; firmware de arranque listo en N us ...` | reinicio del chip y respuesta del firmware de la NVRAM (≤ 1 s) | `SIN RESPUESTA`: el firmware no terminó (la tarjeta puede quedar a medias); `la tarjeta no vuelve` |
| `[BGE] programada: MAC_MODE ... RX_MODE ... TX_MODE ...` | motores encendidos | `... no se enciende (valor)`: el bloque nombrado no arranca |
| `[BGE] PHY id 600d:878x (el integrado de la 5762)` | el PHY responde por MDIO | `NO responde por MDIO`: sin enlace posible |
| `[BGE] enlace: 1000 Mb/s full-duplex (registro auxiliar; ...)` | autonegociación con el cable | `sin enlace tras 10 s: BMCR ... BMSR ...` |
| `[BGE] trama descartada`, `error de DMA`, `envio atascado 5 s`, `reinicio N de 3` | problemas con tráfico | tras 3 reinicios el driver se apaga (sin tocar más la tarjeta) |
| `[BGE] el bloque de estado no se actualiza ... se usan los registros` | la tarjeta no escribe el bloque de estado con la interrupción enmascarada | el driver sigue con los índices de los registros: no es un fallo |
| `[BGE] el MDIO no responde en 3 sondeos seguidos` | el PHY no contesta (o el APE retiene su cerrojo) | el enlace se mira cada 10 s para no tener las interrupciones apagadas |
| `[BGE] la tarjeta no responde (registros a ffffffff ...)` | la tarjeta salió del bus PCIe | driver apagado |

`ifconfig eth0` (con la tarjeta encendida) añade el diagnóstico: chip y firmware, enlace con los
registros del PHY, `MAC_MODE`/`GRC`/`PCISTATE`, motores DMA, los índices de los anillos (bloque de
estado frente a registros: si el bloque de estado no se mueve, el driver pasa a leer los registros y lo
dice), PCIe y los contadores. Con `dmesg > /home/bge.txt` y la salida de `ifconfig eth0` se ve dónde falla.

## Intel I219 y 82574L: el driver e1000e (D619)

`kernel/rede/e1000e.c` (lógica pura en `e1000e_logica.h`, prueba `tests/h617_red_e1000e.py`) lleva las
Intel **I219** de los PCH de Tiger Lake, Alder Lake y Raptor Lake (la `8086:15fb` I219-LM del Fujitsu
LIFEBOOK U7411) y la **82574L** (`8086:10d3`, la `-nic user,model=e1000e` del QEMU). Es **experimental**:
el arranque solo detecta la tarjeta (leyendo, sin escribir nada) y se enciende con
`ifconfig eth0 experimental`; después, `dhcp`. Funciona por sondeo (sin IRQ), como el bge.

Líneas del klog (`dmesg | grep E1000E`), en el orden en que salen:

- `[E1000E] 00:1f.6 (8086:15fb rev 20) Intel I219-LM (13, Tiger Lake), BAR0 ..., D0 con memoria, MAC ...`:
  la detección. Si dice «dormida o sin memoria», la BIOS la dejó apagada y no se leyó nada.
- `[E1000E] estado de la BIOS: CTRL ... STATUS ... CTRL_EXT ... (SMBus forzado) RCTL ... TCTL ...`: cómo
  la dejó la UEFI. `RCTL`/`TCTL` con el bit 1 encendido = la UEFI dejó la recepción o el envío en marcha
  (sale además un aviso, con el maestro de bus PCI «ENCENDIDO» o «apagado»: encendido = la tarjeta pudo escribir
  en memoria del kernel desde el arranque).
- `[E1000E] ME: FWSM ... (firmware del ME en marcha|sin ME, ULP_CFG_DONE n, RSPCIPHY n) H2ME ...
  EXTCNF_CTRL ... (semaforo libre|COGIDO) ... 0xE4 ... (habra que vaciar los anillos|anillos limpios)`:
  con el ME, la salida del ULP la hace él; `RSPCIPHY 0` = el ME no deja reiniciar el PHY.
- Al encender: `la BIOS dejo la recepcion/el envio encendidos: parados antes de dar el maestro de bus` (si la
  UEFI los dejó en marcha), `ULP: ...` (y en cuántos ms), `LANPHYPC conmutado ...`, `PHY 0154:00ax contesto ...`
  (si dice «NO contesta por MDIO», el driver no se enciende: envío y recepción parados y el comando PCI como
  estaba, sin maestro de bus si la BIOS lo tenía apagado), `el ME no deja reiniciar el PHY`,
  `la tarjeta pide vaciar los anillos` / `anillos vaciados`, `LAN_INIT_DONE no llego`,
  `aviso: la NVM pide configurar el PHY por software` (no está hecho: si sale, el PHY puede quedar mal),
  `MAC ... (de RAL/RAH ...)` y, con el cable, `enlace: 1000 Mb/s full-duplex`.
- `envio atascado: TDH ... TDT ...`: hay tramas en la cola y la tarjeta no las manda en 3 s.

`ifconfig` (mientras el driver sea experimental) añade el diagnóstico del driver: registros, estado del ME, lo que dejó la BIOS,
cómo fue el arranque y los contadores.
