<!-- categoria: Conoce SaguiOS; orden: 23; titulo: Wi-Fi -->
# Wi-Fi

SaguiOS se conecta a redes inalámbricas con **pinchos USB** y con **tarjetas internas** del portátil. No todas las
tarjetas funcionan, y no todas se han probado igual. La tabla dice el estado de cada una.

## Qué tarjetas funcionan

| Tarjeta | Tipo | Estado | Dónde se ha probado |
|---------|------|--------|---------------------|
| **Realtek RTL8188EU** (`0bda:8179`) | pincho USB | **Probado** en hardware real. | Pincho de referencia del proyecto. |
| **Intel Dual Band Wireless-AC 7265** (y 7265D) | interna (M.2) | **Funciona**: se enciende sola, busca en 2,4 y 5 GHz y conecta. | HP EliteBook 745 G3. Medido en 802.11n a 20 MHz y -33 dBm: bajada de 3,0 MB/s y subida de 2,1 MB/s. |
| **Atheros AR9485** | interna (PCIe) | **Funciona**, pero solo en 2,4 GHz y sin 802.11n (solo 802.11 b/g). | Toshiba Satellite L850. |
| **AIC8800** (Wi-Fi 6, Aicsemi) | pincho USB | **Experimental**. Se han probado el cambio de modo, la carga del firmware, la conexión WPA2 y el acceso SSH por esa red. | Fujitsu LIFEBOOK U7411. Si tras reiniciar en caliente no vuelve a aparecer, quítalo y ponlo. |
| **Intel AX201** (Wi-Fi 6) | interna | **Experimental y apagada de serie.** Conecta (5 GHz, WPA3), pero descarga muy despacio: entre 25 y 75 KB/s en la última prueba. Para probarla, añade la línea `iwlwifi 3` a `/etc/wifi-desempenho.conf` y reinicia. | Fujitsu LIFEBOOK U7411. |
| **Intel AX200 y AX210** (Wi-Fi 6) | interna (M.2) | **Experimentales y apagadas de serie**, sin probar en hardware. | - |
| **Atheros AR9285** (AR2427, AR5008) | interna (PCIe) | **Experimental**, sin probar en el equipo para el que se escribió. | HP dv7 (pendiente). |
| **Realtek RTL8188CU y RTL8192CU**, **Ralink RT2870, RT3070 y RT5370** | pincho USB | **Experimental**, sin probar en hardware. | - |
| **Atheros AR9271** | pincho USB | Se reconoce, pero **no tiene driver**. | - |
| **Broadcom BCM4313**, **Ralink RT3090** (interna), y otras Intel | interna | **No funcionan**. | - |

**Firmware.** Algunas tarjetas (la Intel 7265 y las AX, y el AIC8800) necesitan un archivo de firmware que no
viene en la imagen pública. Si tu imagen no lo lleva, la tarjeta no se activa aunque aparezca en la lista.

Para ver qué pinchos USB reconoce el sistema, `wifi compatibles` muestra la lista, y `wifi compatibles 0bda:8179` dice de
qué familia es un identificador concreto (`VID:PID`, que se ve con el programa `usb`).

## Abrir la ventana de redes

Con un solo adaptador Wi-Fi, el **icono de red** de la barra abre la ventana **Redes Wi-Fi**. Con dos o más, el icono no la
abre directamente: usa la orden `wifi --ventana`.

La lista muestra las redes cercanas con su estado: **conectada**, **recordada** (el sistema la conoce),
**recordada, fuera de alcance**, **conectando...** o **sin conectar**. Los botones son:

- **Buscar de nuevo**: vuelve a buscar redes.
- **Conectar**: elige una red y pulsa **Conectar** (o haz doble clic). Si tiene contraseña, sale un cuadro para escribirla;
  **Mostrar la contraseña** deja ver lo que escribes.
- **Desconectar**: corta la conexión actual.
- **Olvidar**: deja de recordar la red. Pide confirmación y la próxima vez habrá que escribir la contraseña.

Conectar y desconectar no necesita ser administrador, mientras sea la sesión local. Las redes recordadas son de cada usuario.

## Órdenes del Terminal

```sh
wifi                         # estado del adaptador y de la conexión
wifi buscar                  # redes cercanas: nombre, canal, señal y seguridad
wifi conectar MIRED          # conecta a una red abierta
wifi conectar MIRED clave    # conecta con su contraseña, y la recuerda
wifi desconectar
wifi recordadas              # las redes que recuerda el sistema
wifi olvidar MIRED
wifi --ventana               # abre la ventana de redes
```

Tamaños de las claves:

- **WEP**: 5 o 13 caracteres, o 10 o 26 cifras hexadecimales.
- **WPA y WPA2**: de 8 a 63 caracteres.
- **WPA3**: de 1 a 128 caracteres.

## Varios adaptadores

Cada adaptador tiene su nombre (`wlan0`, `wlan1`...). `wifi adaptadores` los lista.

- `-i wlanN` delante de la orden elige el adaptador. Sin `-i`, se usa el principal: el que está conectado o, si no hay
  ninguno, el de mejor métrica. Para elegirlo, usa el botón **Preferir esta** en **Configuración > Red > Interfaces**.
- `wifi ligar MIRED wlanN` hace que una red recordada se use solo con ese adaptador (`todos`, con cualquiera).
  `wifi conectar MIRED clave --ligar` hace lo mismo al conectar.

## Seguridad

- La contraseña **no se guarda**. Se guarda lo que hace falta para volver a conectar, derivado de la contraseña y del
  nombre de la red, en `/home/.config/wifi.conf`.
- **WPA2** y **WPA3** son las seguridades recomendadas. La ventana avisa si una red usa **TKIP** (obsoleto) o **WEP**,
  que no protege nada: cualquiera cerca puede leer el tráfico.
- Las redes **Enterprise** (802.1X, con usuario y certificado) no se pueden usar, y la ventana lo dice.

## Si no aparece nada

1. Mira que el interruptor de radio del portátil (o la tecla Fn de Wi-Fi) esté encendido.
2. En la ventana, pulsa **Buscar de nuevo**. Si la tarjeta no aparece en `wifi`, probablemente no está en la tabla de arriba.
3. Si es una tarjeta de la tabla que necesita firmware, comprueba que la imagen lo trae.
