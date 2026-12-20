<!-- categoria: Conoce SaguiOS; orden: 24; titulo: Instalar SaguiOS -->
# Instalar SaguiOS en un disco

**Instalar SaguiOS** copia el sistema que está funcionando a un disco duro, un SSD o un pendrive. Así arranca desde allí
y guarda lo que hagas. Se abre desde **Inicio > Sistema > Instalar SaguiOS**, con un asistente de nueve pasos.

**Antes de empezar:**

- Hace falta un disco de al menos **160 MB** que **no sea** el de arranque. El disco desde el que arrancó el sistema no
  se puede elegir.
- **Un disco que se formatea pierde todo lo que tiene.** Haz una copia de lo que te importe antes de seguir.
- El asistente no cambia nada hasta el final: antes te enseña un **resumen** y te pide que escribas el nombre del
  disco para confirmar.

## Los nueve pasos

1. **Bienvenida.** Muestra lo que ha detectado: procesador, memoria, cómo arrancó (BIOS o UEFI), de dónde viene el
   sistema y la lista de discos. Pulsa **Siguiente**.
2. **Disco.** Elige el disco de destino. Los colores de la barra indican qué hay en cada partición: naranja SaguiOS,
   azul FAT32, verde Linux o ext2, violeta NTFS y rayado libre.
3. **Tipo de instalación.** Tres opciones:
   - **Usar todo el disco**: se borra todo lo que tiene.
   - **Junto a lo que hay**: usa el espacio libre o reduce una partición. Solo se pueden reducir las FAT32 y las ext2;
     las NTFS hay que reducirlas desde Windows.
   - **Avanzado**: elegir en la barra qué hueco usar, reducir o sustituir.
   Si eliges borrar, el asistente escribe lo que se borrará, y para seguir hay que escribir el nombre del disco.
4. **Reparto del disco.** Por defecto, todo va en una sola partición `/` (el sistema, `/home`, los juegos y las
   aplicaciones). Si quieres, puedes dar a una carpeta su propio sitio: una partición nueva de este disco, otro disco
   entero o una partición de otro disco.
5. **Opciones.** Aquí se eligen:
   - **Arranque**: BIOS (MBR), UEFI (GPT) o BIOS y UEFI (híbrida). Con UEFI, el sistema recomienda GPT.
   - **Sistema de archivos** de la raíz y de `/home`: ext2, y ext3 y ext4 en beta.
   - **Idioma y teclado**, **zona horaria** y **nombre del equipo**. El idioma del instalador es solo español por ahora.
   - **Tu cuenta**, las contraseñas (la de root es obligatoria) y, si quieres, el acceso por SSH (`sshd`) y por VNC.
6. **Copiar la configuración de esta sesión.** Puedes llevar al disco nuevo tus preferencias de escritorio, las redes
   Wi-Fi guardadas, las claves SSH, las cuentas de correo, los agentes de IA y tus documentos. Las claves SSH, las
   contraseñas del correo y la clave de la IA son secretas: quien entre en el sistema instalado puede leerlas.
7. **Resumen.** Lo que se va a hacer, con lo que se borrará marcado como **SE BORRA**. Lo lees y escribes el nombre del
   disco para seguir.
8. **Instalando.** Copia y verifica los archivos. No apagues el equipo ni saques el disco.
9. **Terminado.** Reinicia la máquina. Si arranca el sistema viejo, elige el disco nuevo en el menú de arranque.

## Qué queda en el disco

- Una partición de SaguiOS, con el arranque, el kernel y el ramdisk.
- **SAGUI-DATOS** (ext2): tu `/home`.
- **SAGUI-JOGOS** y **SAGUI-APPS** (ext2): los juegos y las aplicaciones, como en la imagen; o **SAGUI-RAIZ**, con todo el
  sistema, cuando el sistema que instalas tiene la raíz en disco.
- **SAGUI-CONF** (ext2, 16 MB): la configuración del sistema.

Si reinstalas sobre un disco que ya tiene SaguiOS, el `/home` que hay (SAGUI-DATOS) se conserva tal cual, y la
configuración de la instalación anterior pasa a la nueva. Para borrar el `/home` anterior, desde el Terminal hay
que pedirlo con `--formatear-home`.

## Desde el Terminal

```sh
instalar                              # los discos donde se puede instalar
instalar --ventana                    # el asistente gráfico
instalar hdb --entero --mbr --clave-root CLAVE   # BORRA hdb entero; cambia hdb por tu disco (mira la lista de arriba)
```

Las opciones más útiles, en breve (`instalar` sin nada sale el uso completo):

- `--entero`, `--hueco MB` o `--particion N`: dónde instalar.
- `--mbr`, `--gpt` o `--auto` (por defecto): tabla de particiones. `--gpt` solo vale para el disco entero.
- `--esp`: añade una partición EFI para la imagen híbrida.
- `--sin-jogos`, `--sin-apps`, `--sin-home`: no copiar esas partes.
- `--copiar-config` con `prefs`, `wifi`, `ssh`, `correo`, `ia`, `ia-clave`, `docs` o `todo`.
- `--formatear-home` y `--formatear-conf`: borran `/home` o la configuración de una instalación anterior.
- `-s` (o `--si`): **no pide** escribir el nombre del disco para confirmar. Úsalo solo en guiones, porque en ese caso el
  disco se borra sin preguntar.

## Límites

- **ext3 y ext4 están en beta.** El resto es ext2.
- Con **GPT y BIOS clásica, la máquina no arranca**: para GPT hace falta UEFI.
- Si la instalación falla a medias, el disco queda **marcado como no arrancable** y el instalador lo dice. Vuelve a
  instalar sobre él.
- La instalación desde un CD copia la imagen del propio CD; el disco instalado ya no se marca como CD.
