<!-- categoria: Juegos y aplicaciones; orden: 60; titulo: Hardware: información, pantalla y discos -->
# Hardware: información del PC, pantalla y discos

Tres programas para mirar el equipo y ajustar lo que se ve y lo que guarda.

## Información del PC

**Inicio > Sistema > Información del PC** (al estilo de CPU-Z). Muestra el procesador, la memoria, la placa, los dispositivos
PCI, la tarjeta gráfica y el sistema.

```sh
infopc                      # abre la ventana
infopc -t                   # imprime todo en el Terminal
infopc -t memoria           # una sección: cpu, memoria, placa, pci, video o sistema
infopc --informe archivo.txt   # un informe de compatibilidad con todo lo anterior y el final del registro del kernel
```


## Pantalla

**Configuración > Sistema > Pantalla**, o `pantalla` en el Terminal. Lista los modos de vídeo, la resolución actual y si está
activado el write-combining.

```sh
pantalla                    # lista los modos y la resolución actual
pantalla 1280x1024          # cambia ahora, o lo graba para el próximo arranque si no se puede en caliente
pantalla 1280x1024 --guardar   # cambia ahora y lo graba para los próximos arranques
pantalla auto               # borra la preferencia y vuelve a 1024x768
```

## Discos

**Inicio > Sistema > Discos**, o `discos` en el Terminal. Lista los pendrives, los discos internos y los CD y DVD, con sus
particiones: nombre, fabricante, tamaño, formato, etiqueta y dónde están montadas.

```sh
discos          # la lista de discos y particiones
discos -u       # además, una barra con el uso de cada partición montada
```

- En la ventana, cada disco tiene una barra de uso por partición y los botones **Abrir** y **Montar** o **Desmontar**.
- En un CD o DVD, **Montar** lo lleva a `/cd` y **Expulsar** lo desmonta y abre la bandeja.

## Límites

- El cambio de resolución depende de la tarjeta: si no se puede en caliente, se graba para el próximo arranque.

## Otras guías

- [Configuración](configuracion.md)
- [Energía y pantalla](energia.md)
- [Escritorio remoto y VPN](remoto.md)
