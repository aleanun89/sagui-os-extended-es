# Instalar SaguiOS en un disco duro, un SSD o un pendrive (D318)

SaguiOS funciona desde el pendrive (o el CD) en el que lo grabaste: es el **modo en vivo**. Para que
arranque desde el disco del ordenador y guarde lo que hagas, se **instala**: el asistente copia el
sistema que está funcionando a otro disco, con las particiones, las opciones y la configuración que
elijas. Antes de borrar o cambiar nada enseña un resumen y pide confirmación.

> Antes de instalar en un disco con datos, **haz una copia** de lo que te importe. El asistente no
> borra nada sin decirlo, pero un corte de luz o un disco que falla no avisan.

## Abrir el asistente

- En el escritorio del modo en vivo (arrancado de un pendrive o de un CD), el icono **Instalar SaguiOS**;
- o **Inicio > Sistema > Instalar SaguiOS**;
- o, en el Terminal, `instalar --ventana` (con `admin` si no eres administrador).

`instalar` en el Terminal, sin nada más, lista los discos donde se puede instalar; el modo de terminal
completo se explica al final.

## Paso a paso

### 1. Bienvenida

![Bienvenida](capturas/H318-1-bienvenida.png)

Lo que se ha detectado: el procesador, la memoria, si el ordenador arrancó por **BIOS** o por **UEFI**, el
disco del que se copia el sistema y los demás discos. Hace falta un disco de al menos 160 MB que no sea
el de arranque.

### 2. Disco de destino

![Disco](capturas/H318-2-disco.png)

Cada disco con su modelo, su tamaño, su tipo (IDE, SATA, NVMe —también de bloques de 4096— o pendrive USB)
y sus particiones dibujadas en una barra (naranja SaguiOS, azul FAT32, verde Linux/ext2, violeta NTFS,
rayado lo libre). El disco del que ha arrancado el sistema no se puede elegir.

### 3. Tipo de instalación

**Usar todo el disco**: se borra todo lo que tiene. El asistente dice qué se pierde (cada partición con su
formato y su etiqueta) y no deja seguir hasta que escribes el nombre del disco (`hdb`, `usb0`...).

![Usar todo el disco](capturas/H318-3-tipo-entero.png)

**Junto a lo que hay**: SaguiOS se instala sin tocar lo que ya hay. Si el disco tiene espacio libre, se usa;
si no, se **reduce** una partición FAT32 o ext2 (por ejemplo, la de datos de un pendrive o de Windows en
FAT32). Mueve el **tirador** de la barra (o usa las flechas, o escribe el tamaño nuevo en MB): lo naranja es
lo que tendrá SaguiOS.

![Junto a lo que hay](capturas/H318-12-junto.png)

- Reducir **no mueve datos**: solo se corta el final de la partición si allí no hay nada. El mínimo es lo
  que ocupan sus archivos (y, en FAT32, 65.525 clústeres: por debajo dejaría de ser FAT32). Si los datos
  están repartidos hasta el final, desfragmenta antes la partición desde Windows.
- Antes de reducir se comprueba el sistema de archivos (sin escribir nada); si algo no cuadra, no se toca.
- **NTFS no se reduce**: SaguiOS no escribe en NTFS. Redúcela antes desde Windows (Administración de
  discos) y usa aquí el espacio libre que quede.
- **El arranque por BIOS de ese disco pasa a ser el de SaguiOS**: el otro sistema sigue ahí, pero no arranca
  desde ese disco hasta que se restaure su cargador. El resumen lo recuerda.

**Avanzado**: pulsa en la barra un hueco libre (se usa), una partición FAT32/ext2 (se reduce con el tirador)
u otra partición primaria y «Sustituir (borrar)» (con su propia confirmación). Para crear, borrar o formatear
particiones a mano está **Discos > Particiones**.

![Avanzado](capturas/H318-13-avanzado.png)

### 4. Reparto del disco (D617)

![Reparto](capturas/H318-4-tamanos.png)

**Por defecto todo va en `/`**: una sola partición `SAGUI-RAIZ` (ext2) que ocupa el disco y guarda el sistema,
`/home`, los juegos (`/jogos`) y las aplicaciones (`/apps`). Además solo están la partición de SaguiOS (la que
arranca, 64 MB) y, si se arranca por UEFI, la partición EFI. No hay particiones obligatorias aparte ni nada
de 0 MB, y el espacio no queda atado de antemano a `/home` ni a los juegos.

- **Libre al final del disco**: un margen sin repartir (por defecto el 1 % del disco, como mucho 1 GB, y nada en
  discos de menos de 8 GB). Se puede cambiar (0 = nada) y no puede pasar de la mitad del disco.
- **Una carpeta con su propio sitio** (opcional, «Añadir carpeta»): `/home`, `/jogos`, `/apps`,
  `/home/compartido`, `/tmp`, `/logs` u otra que escribas (no las del sistema: `/bin`, `/etc`, `/sistema`...).
  Para cada una, **dónde** (pulsa para cambiar):
  - una **partición nueva de este disco**, con su tamaño en MB (16 MB como poco; 34 MB en FAT32);
  - **otro disco entero** (se borra entero, también si tenía GPT);
  - **una partición de otro disco**: se formatea, o se usa **tal cual** si es ext2/3/4 o FAT32 y tiene una
    etiqueta propia (no se escribe nada en ella).
  
  y el formato: ext2, FAT32 (se lee desde Windows) o «tal cual». El disco de arranque, un CD y lo que esté
  montado no se pueden elegir.
- Con **GPT** el sistema solo ve las cuatro primeras particiones (EFI, SaguiOS, la raíz y una más): como mucho
  una carpeta en una partición nueva del disco de destino; las demás, en otro disco (o instala con MBR).

El sistema instalado las monta por su etiqueta desde el `/etc/fstab` de la raíz: en el disco de destino
`SAGUI-DATOS` (`/home`), `SAGUI-JOGOS`, `SAGUI-APPS`, `SAGUI-TMP`, `SAGUI-LOGS` o `SAGUI-P-NOMBRE`; en otro
disco `SG<identificador de la instalación>-NOMBRE` (las `SAGUI-*` solo valen en el disco de arranque). Si `/tmp`
no tiene sitio propio, va en la memoria, como siempre.

Abajo se ve el plan entero, o en rojo por qué no cabe. El **resumen dice qué se borra en cada disco**,
también en los otros discos elegidos.

**Reinstalar** sobre un disco que ya tiene SaguiOS con todo en `/` borra también su `/home` (está dentro de la raíz):
el resumen lo dice. Copia antes lo que quieras guardar; en el Terminal hace falta `--formatear-home`.

**El reparto de antes** (particiones `/home`, juegos, `/apps`, `/tmp`, `/logs` y una raíz pequeña) se sigue
usando al **conservar el `/home` de una instalación anterior** (reinstalar sin perder los datos), cuando el
sistema que corre no tiene la raíz en disco, y en el Terminal con `--clasico` (o con `--home-mb`, `--jogos-mb`,
`--apps-mb`, `--tmp-mb`, `--logs-mb`, `--fat32` o `--sin-home`). Las instalaciones hechas así siguen
arrancando igual.

### 5. Opciones

![Opciones](capturas/H318-5-opciones.png)

- **Arranque**: *BIOS (MBR)*, *UEFI (GPT)* —solo con el disco entero: EFI, SaguiOS y la raíz (con
  `/home`, juegos y `/apps` dentro), más una carpeta con su propio sitio si se pide— o *BIOS y UEFI* (MBR con partición EFI, como la imagen: arranca de
  las dos maneras; es la opción por defecto). Ver [uefi.md](uefi.md).
- **Idioma** (por ahora, español) y **teclado** (diez distribuciones, D645: español, ABNT2, latinoamericano, portugués, US, US internacional, UK, francés, alemán, italiano).
- **Zona horaria**.
- **Contraseñas** de `root` y del usuario `sagui` (dos veces cada una). Se guardan como hash PBKDF2 en
  `SAGUI-CONF`; vacías, se fijan al entrar por primera vez.
- **Nombre del equipo** (lo que dice `hostname`).
- **Servicios**: el servidor SSH y el escritorio remoto (VNC), apagados por defecto.
- **Sistema de archivos (raíz y /home)** (D628): *ext2* (por defecto, recomendado), *ext3 (beta)* o *ext4 (beta)*, con diario JBD2. Con
  ext3/ext4 siguen funcionando el arranque, el TRIM y las copias, pero **«ampliar /home», «reparar» y el redimensionado de la
  partición solo existen para ext2** (el asistente de ampliar lo dice y no toca nada). La partición pequeña SAGUI-CONF y las de
  juegos, /apps, /tmp y /logs siguen en ext2 (o FAT32).
- **Qué copiar**: las aplicaciones de `/apps` y los datos de juegos de este sistema.

### 6. Configuración de esta sesión

![Configuración](capturas/H318-6-configuracion.png)

Lo marcado se copia a la carpeta de la cuenta en el disco instalado (`/home/<cuenta>`, también `/home/sagui`; D617:
`/home` es de root y `/home/compartido` la carpeta común), con su tamaño al lado: las preferencias del escritorio y
de Configuración, las redes Wi-Fi guardadas, las claves SSH (son secretas: piensa si quieres llevarlas), las
cuentas de correo con sus mensajes, los agentes de IA (la clave de la API solo si marcas también esa casilla)
y los documentos de `/home`.

### 7. Aplicaciones (D683)

![Aplicaciones: la pestaña Juegos](capturas/H681-1-aplicaciones-todo.png)

Elige qué aplicaciones de `/apps` se instalan. Arriba, una **pestaña por categoría** (Red, Oficina, Medios, Juegos, Código,
Escuela, IA); debajo, una casilla por aplicación con su tamaño en este medio. «Todo» las marca todas (es lo que trae por
defecto, como antes) y «Solo básicas» deja únicamente las que no se pueden quitar.

![Aplicaciones: solo las básicas](capturas/H681-2-aplicaciones-basicas.png)

- **Básicas** (casillas en gris, siempre instaladas): el navegador **Cipó**, el procesador de textos **Pluma**, el lector de
  **PDF** y las **fuentes** vectoriales. Con la *base* del sistema (que no está en `/apps` y va siempre: terminal,
  Archivos, editor, Configuración, visor de imágenes, calculadora, red y Wi-Fi, Discos, el propio instalador) bastan para
  arrancar, navegar, leer y escribir documentos y configurar el equipo.
- Una aplicación marcada con **\*** la necesita otra que has elegido (por ejemplo `chatia` necesita `ia`; `cmake` pide
  `make` y el compilador): se instala sola y sus datos y bibliotecas con ella.
- Abajo: cuántas hay elegidas, cuánto ocupan y si **caben en el destino** (el tamaño de la partición del sistema se calcula
  sobre lo elegido; si no cabe, lo dice en rojo y no deja seguir).
- Con **Opciones > Qué copiar > Aplicaciones de /apps** desmarcado no hay nada que elegir: solo la base.
- Los **juegos** también son aplicaciones del catálogo: al elegir uno se copian su ejecutable, sus carpetas de `/apps`, sus datos de
  `/jogos/<carpeta>` y el motor del que dependa (p. ej. `recreativa` trae `dosbox`); su entrada del menú Inicio sale sola.
- Lo que no está en el catálogo (sonidos, `leeme.txt`, lo que haya puesto la persona) se copia siempre.

El catálogo es `/etc/apps.catalogo` (una línea por aplicación: id, categoría, básica, nombre, ejecutables, rutas, dependencias
y origen; ver su cabecera). Los tamaños no se escriben: se miden en el medio. El campo **origen** vale hoy solo `local` (el
medio desde el que se instala); un repositorio remoto, como el de las distribuciones de Linux, cabría ahí sin cambiar el
formato, pero **no está hecho** y las entradas con otro origen se ignoran.

### 8. Resumen

![Resumen](capturas/H318-7-resumen.png)

Qué se **reduce**, qué se **borra**, qué se **crea** y qué se **copia**, y las opciones elegidas, en texto
claro. **Instalar** pide una confirmación más.

![Confirmar](capturas/H318-8-confirmar.png)

### 9. Instalación

![Progreso](capturas/H318-9-progreso.png)

Las fases, una barra y el registro de lo que va haciendo. El orden protege el disco:

1. si se reduce una partición, primero su sistema de archivos y después la tabla (si se corta, el disco queda
   como estaba);
2. el disco se marca como **no arrancable** mientras dura la instalación;
3. la tabla nueva y los formatos;
4. se copia el sistema y **se relee entero** para compararlo con el original; cada archivo copiado se relee
   también;
5. las carpetas con su propio sitio, `/home`, juegos, `/apps`, el `/etc/fstab`, la configuración y las opciones;
6. solo al final, el disco se hace arrancable.

Si algo falla, el asistente dice en qué fase y que el disco **ha quedado no arrancable** (se puede repetir la
instalación); una partición reducida conserva sus archivos.

![Terminado](capturas/H318-10-terminado.png)

Al terminar, **Reiniciar ahora** y elige en la BIOS (o en el menú de arranque del ordenador) el disco
instalado; si arrancaste de un CD, sácalo.

![El disco instalado arrancando](capturas/H318-11-arranca.png)

## Ampliar /home (pendrive o disco mayor que la imagen)

> En un disco instalado con el reparto nuevo (D617), `/home` está dentro de la raíz y ya usa todo el disco:
> `ampliar-home` y `particiones ampliar /home` lo dicen y no hacen nada. Lo de abajo es para las imágenes
> grabadas en un pendrive y para las instalaciones con el reparto de antes.

Si grabas la imagen de SaguiOS en un pendrive o un disco mucho mayor que ella, el resto queda sin usar. En el
**primer arranque** SaguiOS lo ve y pregunta (una sola vez) si quieres **ampliar /home para usar todo el
espacio libre**:

![Primer arranque](capturas/H318-15-primer-arranque.png)

- **Ampliar**: comprueba el sistema de archivos de `/home`, copia al final del disco las particiones que van
  detrás (juegos, `/apps`, `SAGUI-CONF`), las relee para compararlas y solo entonces cambia la tabla; después
  crece `/home` y su sistema de archivos. Lo que guardaste sigue ahí.
- **Ahora no**: vuelve a preguntar en el siguiente arranque.
- **No volver a preguntar**: no pregunta más (se recuerda en `SAGUI-CONF`; `servicio desactivar ampliar-home`
  lo quita del todo).

Si la imagen no tenía partición de `/home` (la básica, que guarda `/home` en la memoria), se le **crea** una con
el espacio libre y se copia lo que haya.

![Ampliado](capturas/H318-16-ampliado.png)

Lo mismo a mano, cuando quieras:

```
ampliar-home --ventana            el mismo diálogo
particiones ampliar /home         en el Terminal: /home hasta todo el espacio libre
particiones tamaño /home 8G       /home a 8 GB (crecer o encoger)
particiones tamaño hdb1 512M      cualquier partición FAT32 o ext2 (encoger: sin mover datos)
```

Qué se puede cambiar de tamaño y con qué garantías:

| | Crecer | Encoger |
| --- | --- | --- |
| ext2 | sí (D213), hasta el espacio libre; las lógicas de detrás se mueven si hace falta | sí, si lo que se corta está libre (no mueve datos) |
| FAT32 | sí, hasta donde le dé su FAT (las de SaguiOS y las imágenes traen sitio) | sí, si lo que se corta está libre y quedan 65.525 clústeres |
| NTFS, ext3/ext4 y otros | no | no (solo una partición sin formato) |
| SaguiOS y la partición EFI | no | no |

Siempre: comprobación del sistema de archivos antes y después; al crecer, primero la tabla y después el
sistema de archivos; al encoger, al revés; las particiones que se mueven se copian a espacio libre que no se
solapa con el suyo y se comparan antes de cambiar la tabla. En el disco de arranque solo se toca `/home` (y lo
que haya que mover para ampliarla), desmontándola el momento justo.

## Instalar desde el Terminal

El modo de terminal hace lo mismo que el asistente (es el que usan las pruebas):

```
instalar                                  los discos y si se puede instalar en cada uno
instalar hdb                              disco entero: todo en / (pregunta el nombre del disco)
instalar hdb --reserva 0                  sin margen libre al final (por defecto 1 %, como mucho 1 GB)
instalar hdb --montar /home=4096          /home en una partición nueva de 4 GB de hdb
instalar hdb --montar /jogos=hdc          /jogos en el disco hdc entero (se borra)
instalar hdb --montar /datos=hdc2,fat32   /datos en hdc2, formateada en FAT32 (,conservar: tal cual)
instalar hdb --clasico                    el reparto de antes (/home, juegos, /apps... en particiones)
instalar hdb --reducir 1:4096             reduce hdb1 a 4 GB e instala en el hueco
instalar hdb --hueco 2048                 en el espacio libre que empieza en el MB 2048
instalar hdb --gpt                        disco entero con GPT (UEFI)
instalar hdb --fs-raiz ext4               la raíz (y con ella /home) en ext4 (beta; también ext3; por defecto ext2)
instalar hdb --clasico --fs-home ext3     SAGUI-DATOS (/home) en ext3 (beta) con el reparto de antes
instalar hdb --esp                        MBR con partición EFI (BIOS y UEFI)
  --home-mb N --apps-mb N --jogos-mb N --tmp-mb N --logs-mb N --fat32 home,tmp   (implican --clasico)
  --nombre EQUIPO --zona Europe/Madrid --teclado es|abnt2|la|pt|us|us-intl|uk|fr|de|it --clave-root X --clave-usuario X
  --sshd --vncd --copiar-config prefs,wifi,ssh,correo,ia,ia-clave,docs|todo
  --sin-jogos --sin-apps --copiar-jogos --formatear-conf --sin-home -s
  --apps basicas|todas|id,id,...            qué aplicaciones de /apps se copian (D683); sin esto, todas
```

### Elegir y añadir aplicaciones (D683)

```
instalar --lista-apps                     el catálogo (/etc/apps.catalogo) con su tamaño en este medio; B = básica
instalar hdb --apps basicas -s            solo las básicas (cipo, pluma, visorpdf y las fuentes) más la base
instalar hdb --apps macaco,cmake,chatia -s   esas, más las básicas y sus dependencias (make, gcc, ia...)
instalar --anadir-apps [/usb/apps]        lo que trae el medio y falta en /apps (sin --apps solo lo lista)
instalar --anadir-apps /usb/apps --apps snake,doom      lo copia a /apps, con dependencias, verificado
```

El modo **añadir** es para el medio local: la carpeta `/apps` de otro SaguiOS completo conectado por USB (un pincho o disco con la
imagen completa) o del medio de instalación. Sin ruta busca en `/sistema/serie/apps`, `/usb/apps`, `/usb0/apps`, `/media/apps`,
`/mnt/apps` y `/cd/apps`. Solo ofrece lo que el medio trae y el destino no tiene; nunca descarga nada (hay aplicaciones
privadas) y no toca la red. `--destino-apps` cambia el destino (`/apps` por defecto). Todavía no tiene ventana: es solo del
Terminal.

Detalles técnicos y decisiones: D179 (instalador), D213 (redimensionar), D256 (SAGUI-CONF), D266/D270 (GPT y
UEFI), **D318** y **D617** (todo en `/` y carpetas con su propio sitio), **D628** (ext3/ext4 beta) en [decisoes.md](decisoes.md).
