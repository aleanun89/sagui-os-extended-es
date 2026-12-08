# Imágenes de depuración por SSH (D418)

Para probar en un portátil sin los códigos de DEBUG-APP: la imagen ya lleva la clave del PC, `sshd` arrancado y una huella fija.

```
make debug_variantes DEBUG_DESTINO=~/SO/debug [DEBUG_CLAVE=~/.ssh/saguios_amilo.pub] [JOGOS_MB=1600] [DEBUG_SIN_ROOT=1]
```

Deja las imágenes (como `priv_variantes`) en `DEBUG_DESTINO`, con un `VERSION.txt` que dice «IMAGEN DE DEPURACIÓN: ... no distribuir».
Escribe la imagen en el pendrive o disco como siempre y entra con:

```
ssh -o UserKnownHostsFile=~/SO/private/debug-ssh/known_hosts -i ~/.ssh/saguios_amilo root@IP_DEL_PORTATIL
```

- `sshd` solo atiende a la red local (`solo_red_local=si`); `ntp` pone la hora al arrancar; zona Europe/Madrid.
- La clave del servidor está en `~/SO/private/debug-ssh/` (se crea la primera vez; **nunca a git**); el objetivo imprime su huella.
- Escritorio con un aviso rojo «IMAGEN DE PRUEBA / Acceso SSH para revision automatica».
- `DEBUG_GERAR="--solo-portatil"`: solo la imagen de los portátiles (`saguios-persistente-smp-uacpi.img`) y la básica, sin la VDI ni las variantes intermedias: la más rápida. `DEBUG_GERAR="--smp --uacpi --ext2"` hace además la persistente, la SMP, la persistente SMP y la uACPI (por omisión todas, `--todas`).
- `DEBUG_SIN_ROOT=1`: sin la pantalla de la contraseña de root del primer arranque (apagado por defecto).
- **No se publican**: `tools/publicar.sh` las rechaza (marca `IMAGEN-DE-DEPURACION-D418-NO-DISTRIBUIR`, `authorized_keys`, claves del servidor) y
  `make variantes` falla si se le pasa `DEBUG_*`.
- Prueba: `python3 tests/h418_imagen_debug.py`. Ver D418 en `docs/decisoes.md`.

## Cambiar el kernel por SSH sin regrabar el pendrive (D492)

Con la máquina ya arrancada con una imagen de depuración, desde el PC:

```
tools/actualizar_remoto.sh 192.168.10.155 build/saguios-persistente-smp-uacpi.img [LOCAL[:RUTA_REMOTA] ...]
```

- La IMAGEN es la nueva, **de la misma variante** que la grabada (misma tabla de particiones), o su extracto
  (`tools/extraer_arranque.py IMAGEN -o zona.sgza`: MBR, cabecera, etapa 2, kernel, ramdisk y EBR; unos 3 MB).
- El guion extrae la zona, la copia por `scp` con la clave y el `known_hosts` de arriba (`ACTUALIZAR_CLAVE`,
  `ACTUALIZAR_KNOWN_HOSTS`, `ACTUALIZAR_PUERTO` para cambiarlos), sube el programa `actualizar-arranque` a `/tmp` si
  la máquina no lo tiene igual (es estático), lo comprueba allí (`--comprobar`), copia los ficheros de usuario,
  ejecuta `actualizar-arranque --si --reiniciar` y espera a que el SSH vuelva **con la cabecera nueva**; entonces
  enseña `actualizar-arranque --estado` (kernel, su sha256 y el último cambio) y vuelve a comprobar los ficheros.
- Ficheros de usuario: `build/apps/raiz/apps/bin/es20demo` va a `/apps/bin/es20demo` (lo que va detrás de
  `build/rootfs/` o `build/apps/raiz/` es la ruta remota); si no, `LOCAL:/ruta/remota`. En las persistentes la raíz
  live guarda los cambios en SAGUI-PERSIST y sobreviven al reinicio (el guion lo comprueba); en una live sin
  SAGUI-PERSIST se pierden al reiniciar y el guion lo dice.
- `ACTUALIZAR_OPC="--sin-ramdisk"`: solo el kernel (la etapa 2 y el ramdisk siguen los del disco).
- Volver a lo de antes: `ssh ... root@IP actualizar-arranque --volver --si --reiniciar` (o `/tmp/actualizar-arranque`
  si la imagen no lo trae). La copia de la zona anterior está en `/home/actualizar-arranque/anterior.sgza`.
- Se niega (y no escribe nada) si la tabla de particiones no es la del disco, si lo nuevo no cabe en sitio libre de
  la partición de SaguiOS o si el kernel nuevo no es de la versión de la raíz (`/sistema/raiz/versao`): con otra,
  la live arrancaría en el modo rescate, sin `sshd`. Ojo: dos compilaciones de la misma variante pueden tener otra tabla
  (SAGUI-RAIZ se dimensiona por su contenido); para cambiar solo el kernel, `--probar` (no compara la tabla) o
  `ACTUALIZAR_OPC=--tabla-distinta`.
- **Kernel que puede colgarse: `--probar`** (`tools/actualizar_remoto.sh --probar [--confirmar] MAQUINA IMAGEN`). En vez de
  cambiar la zona, pone el kernel y el ramdisk de la imagen en la ranura de prueba de `arranque` (D392): la etapa 2 lo
  arranca **una sola vez**. Si vuelve el SSH, enseña `arranque estado`; si se cuelga, basta con reiniciar la máquina (el
  botón) para volver al kernel de antes. `--confirmar` (o `ssh ... arranque confirmar`) lo deja como último bueno.
- Sin `--probar` el cambio es **fijo**: si el kernel nuevo se cuelga al arrancar, la máquina no vuelve sola (el modo
  rescate con Ctrl arranca el mismo kernel) y hay que estar delante para regrabar el pendrive.
- Prueba: `sg kvm -c "SAGUI_KVM=1 python3 tests/h492_actualizar_arranque.py"`.

## Llamar a casa: el portátil abre un túnel inverso al servidor (D603)

Para probar en un portátil que está **fuera de casa** (otra red, sin puerto abierto), la imagen de depuración puede llamar sola al servidor
y abrirle la entrada a su `sshd`:

```
make debug_variantes DEBUG_DESTINO=~/SO/debug DEBUG_TUNEL_CLAVE=~/.ssh/saguios_tunel [DEBUG_TUNEL_HOSTKEY=CLAVE_PUBLICA_DEL_SERVIDOR]
```

- `DEBUG_TUNEL_CLAVE` es la clave **privada** ed25519 (formato OpenSSH, sin frase) del usuario `tunel` del servidor; tiene que estar **fuera del
  repositorio**. Va a SAGUI-CONF (`/etc/ssh/tunel_ed25519`, modo 600, solo root) y activa el servicio `tunel`. Sin ella, la imagen no trae nada del túnel.
- `DEBUG_TUNEL_HOSTKEY` (clave pública del `sshd` del servidor) la fija en `tunel_known_hosts`: si cambia, no se conecta.
- El portátil ejecuta `ssh -N -R 127.0.0.1:2222:127.0.0.1:22` hacia el servidor de casa y, si se cae o no hay red, vuelve a llamar (5 s, 10 s... hasta 300 s).
  Desde el servidor: `ssh -p 2222 root@127.0.0.1` entra en el `sshd` del portátil (que sigue exigiendo la clave de depuración).
- En el portátil: `tunel --estado` (desactivado, conectando, conectado o esperando), `tunel --desactivar`, y Configuración > Red > Acceso remoto de pruebas.
- **Solo imágenes de depuración.** Toda otra imagen (la privada completa, las públicas) lleva el túnel apagado, sin clave y con servidor y usuario vacíos.
  `tools/tunel_clave_prohibida.sh` (gancho pre-commit y `tools/publicar.sh`) rechaza la clave y la marca `TUNEL-DEPURACION-D603-NO-DISTRIBUIR` en git, en lo
  público y en imágenes normales.
- Prueba: `python3 tests/h603_ssh_tunel.py` (usa un servidor de casa de mentira; la clave real nunca hace falta). Ver D603 en `docs/decisoes.md`.

