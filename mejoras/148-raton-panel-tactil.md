# 148 - Sección «Ratón y panel táctil» en Configuración

- **Estado:** propuesta (se lanza cuando termine el arreglo de los botones del touchpad I2C del U7411, D514)
- **Prioridad:** media
- **Alta:** 2026-11-28

## Problema / motivación

Las opciones del panel táctil (D407) están en un bloque dentro de **Configuración → Teclado**: toque, dos dedos, borde, natural,
sensibilidad, ignorar al escribir, sin USB y modo PS/2 (`configuracion panel …`). Se hicieron para los paneles PS/2; con el panel
I2C-HID de precisión (D514, probado en el Fujitsu U7411: Synaptics `06cb:ce2b`, 5 dedos, 94 × 44 mm) hacen falta más ajustes y un
sitio propio. El mantenedor lo pidió el 2026-11-28 tras ver que los botones físicos del U7411 salían cambiados.

## Propuesta

Sección nueva **«Ratón y panel táctil»** en Configuración (se mueve allí el bloque de D407; en Teclado queda un enlace), con:

1. **Puntero:** velocidad y aceleración (ratón y panel por separado).
2. **Botones:** intercambiar izquierdo/derecho; en clickpads, **zonas** (abajo a la derecha = derecho, centro = medio) o «clic con
   dos dedos = derecho»; botones físicos separados.
3. **Gestos:** toque (uno = clic, dos = derecho, tres = medio), arrastrar con toque, desplazamiento con dos dedos (vertical y
   **horizontal**, velocidad, natural), **tres dedos** (cambiar de ventana / mostrar el escritorio).
4. **Comportamiento:** ignorar al escribir, desactivar con ratón USB, rechazo de palma.
5. **Prueba en vivo:** un recuadro que dibuja los dedos (posición, presión) y los clics, para comprobar el panel sin adivinar.
6. **Información:** qué panel es (PS/2 Synaptics/ALPS/Elantech o I2C-HID con su VID:PID, dedos y tamaño) y en qué modo va.

Todo se aplica al momento y se guarda en `sagui.conf` como hoy (claves `panel_*` y nuevas `raton_*`); la orden `configuracion
panel …` gana las opciones nuevas. Traducciones `en` y `pt_BR`.

## Historias de usuario

- **HU-148.1** Como usuario de portátil, quiero ajustar la velocidad del puntero y del desplazamiento, para que el panel vaya a mi
  gusto.
- **HU-148.2** Como usuario de un clickpad o de un portátil con botones físicos, quiero elegir qué hace cada zona o botón, para que
  el clic derecho sea donde yo espero.
- **HU-148.3** Como usuario, quiero gestos de tres dedos y desplazamiento horizontal, como en otros sistemas.
- **HU-148.4** Como quien prueba SaguiOS en un portátil nuevo, quiero ver en vivo lo que lee el panel, para saber si funciona y
  qué falla.

## Criterios de aceptación

- [ ] La sección existe, con las opciones de arriba, y se aplican al momento sin reiniciar.
- [ ] En el U7411 los botones físicos quedan bien con la opción por defecto y se pueden intercambiar.
- [ ] La prueba en vivo dibuja los dedos de un panel I2C y de uno PS/2 (en QEMU, el ratón).
- [ ] Prueba automática (como la de Configuración de D407) y captura en `docs/capturas`.
- [ ] Decisión registrada en `docs/decisoes.md`.

## Notas

Depende de D407 (gestos PS/2) y D514 (I2C-HID). Para el puntero y la aceleración, mirar `kernel/` del ratón y de D407; no tocar
el driver I2C a la vez que el depurador.
