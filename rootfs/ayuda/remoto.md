<!-- categoria: Juegos y aplicaciones; orden: 61; titulo: Escritorio remoto y VPN -->
# Escritorio remoto (VNC) y VPN (WireGuard)

Dos formas de usar SaguiOS a distancia: ver y manejar otro equipo con **VNC**, y conectar la red con una **VPN** de
**WireGuard**.

## Escritorio remoto (VNC)

**Inicio > Internet > Escritorio remoto (VNC)**, o `vnc` en el Terminal. Abre una ventana con el escritorio de otro equipo
que tenga un servidor VNC (otro SaguiOS con `vncd`, o un servidor VNC de otro sistema).

```sh
vnc 192.168.1.20            # conecta al escritorio de ese equipo
vnc -p 5901 --solo-ver 192.168.1.20:1   # puerto, y solo para mirar
```

- Opciones: `--pantalla-completa`, `--color 8|16|32` y `--calidad 0-9`. La contraseña se pide en la ventana, o se lee de un
  archivo con `--clave-fichero`.
- En **Configuración > Red > Escritorio remoto** se configura el servidor de este equipo y su contraseña.

## VPN (WireGuard)

WireGuard crea un túnel cifrado con otro equipo o con tu red de casa. Se maneja con la orden `wg`:

```sh
wg genkey                   # una clave privada nueva
wg pubkey                   # de una clave privada leída por la entrada, saca la pública
wg show                     # el estado del túnel: claves, extremo, último saludo, bytes
wg-quick up NOMBRE          # enciende el túnel de /home/.config/wireguard/NOMBRE.conf
wg-quick down NOMBRE        # lo apaga
```

- La configuración del túnel es un archivo `NOMBRE.conf` en `/home/.config/wireguard/`.
- En **Configuración > Red > VPN (WireGuard)** lo ves en la ventana.

## Límites

- Con conexiones lentas, baja la calidad con `--calidad` (de 0 a 9).

## Otras guías

- [Configuración](configuracion.md)
- [Hardware: información, pantalla y discos](hardware.md)
- [Correo](correo.md)
