# IOMMU (VT-d y AMD-Vi) en SaguiOS

Decisión: D632. Código: `kernel/arch/iommu.c`, `kernel/inc/iommu.h`. Prueba: `tests/h628_iommu.py`.

## Qué es

La IOMMU es al DMA de los dispositivos lo que la paginación es a la CPU: traduce y filtra las direcciones que una tarjeta (red, disco, USB,
gráfica) usa para leer o escribir la memoria. Intel la llama **VT-d** (tabla ACPI `DMAR`) y AMD **AMD-Vi** (tabla `IVRS`). La tienen casi
todos los PC desde ~2013 (en Intel, los Core i5/i7 con vPro y, desde la 6.ª generación, casi todos; en AMD, desde los chipsets 890FX y las APU
Carrizo), aunque muchas BIOS la traen apagada («VT-d», «IOMMU», «AMD-Vi»).

## Qué hace SaguiOS

| Modo | Qué pasa |
|------|----------|
| `informar` (de serie) | Lee las tablas y escribe en el registro qué unidades hay y qué cubren. No toca nada. |
| `vigilar` | Enciende la traducción con un mapa identidad (2 MB) de la RAM y las zonas reservadas. Un DMA fuera de él se para y sale en el registro. |
| `no` | Ni lo mira. |

Para verlo: `dmesg | grep IOMMU`.

## Configuración: `/sistema/conf/iommu.conf`

```
# modo no | informar | vigilar
modo vigilar
# graficos si | no   (Intel: vigilar también la unidad de la gráfica integrada)
graficos no
# prueba si | no     (solo QEMU con -device edu)
prueba si
```

Se lee al arrancar, con la raíz montada. En modo rescate la IOMMU no se enciende nunca.

## Cómo leer un fallo

```
[IOMMU] FALLO de DMA: 00:03.0 escribe en 0009dd000 (escritura no permitida, motivo 5)
```

El dispositivo `00:03.0` (ver `lspci`) intentó escribir en una dirección que no es RAM ni zona reservada: casi siempre, un driver que
programó mal una dirección o usa un búfer ya liberado. El DMA no llega a la memoria.

## Probarlo en QEMU

```
qemu-system-i386 -machine q35,kernel-irqchip=split -device intel-iommu,intremap=off -device edu ...
qemu-system-i386 -machine q35 -device amd-iommu -device edu ...
```

Con `-device edu` y `prueba si`, el arranque hace una autoprueba: un DMA bueno y otro a una página fuera del mapa del edu.

## Lo que falta (fase 3, con la v10)

- Un dominio por driver (cada uno ve solo sus búferes).
- Remapeo de interrupciones (y con él, MSI-X con vectores por CPU y más de 255 CPU/vectores).
- Cola de invalidación (VT-d) y órdenes de invalidación (AMD-Vi) para cambiar mapas en marcha.
