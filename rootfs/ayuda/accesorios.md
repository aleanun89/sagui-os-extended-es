<!-- categoria: Juegos y aplicaciones; orden: 50; titulo: Accesorios -->
# Accesorios: calculadora, editor, recortes, iconos y fecha

Los programas pequeños del menú **Inicio > Accesorios** (y **Inicio > Sistema** para la fecha). Cada uno es una ventana
sola, de uso directo.

## Calculadora

**Inicio > Accesorios > Calculadora.** Calcula con números de hasta 12 cifras enteras y 4 decimales.

- Pulsa los botones con el ratón, o escribe en el teclado: dígitos, coma, `+`, `-`, `*`, `/` e `=` (o Intro).
- **C** (o la tecla Esc) borra todo. **<-** borra la última cifra.
- Avisa si divides entre cero o si el resultado es demasiado grande.

Calcula con enteros, no con números de coma flotante: el resultado puede tener un redondeo de 4 decimales.

## Editor de texto

**Inicio > Accesorios > Editor de texto**, o `editor archivo.txt` en el Terminal.

- Barra de botones: **Nuevo**, **Abrir**, **Guardar** y **Guardar como**.
- **Ctrl+S** guarda. El título muestra un `*` cuando hay cambios sin guardar; al cerrar con cambios, pregunta si quieres
  guardarlos.
- **Ctrl+X**, **Ctrl+C**, **Ctrl+V** y **Ctrl+A** (cortar, copiar, pegar y seleccionar todo). El botón derecho del ratón
  sobre el texto ofrece lo mismo.
- Seleccionas con Mayús y las flechas, o arrastrando el ratón.
- El botón **Vista** muestra el documento con las letras elegidas en Configuración > Fuentes (para el cuerpo y para los
  títulos de la primera línea), con ajuste de línea. Con **A-** y **A+** cambias el tamaño y con la rueda te desplazas.
  **Edición** vuelve al modo de escribir.

El texto se guarda en Latin-1, como el resto del sistema. Si pegas caracteres que no existen en Latin-1 (por ejemplo, una
flecha), saldrán mal.

## Recortes

**Inicio > Accesorios > Recortes.** Hace capturas de una parte de la pantalla.

- Pulsa **Windows+Mayús+S** para empezar. La pantalla se congela y se oscurece.
- Arrastra un rectángulo con el ratón, haz clic en una ventana (captura su marco entero) o pulsa **Intro** para toda la
  pantalla. **Esc** cancela.
- Al soltar aparece la vista previa con los botones **Guardar**, **Copiar**, **Abrir en Paint** y **Nuevo recorte**.
  **Copiar** deja la imagen en el portapapeles: en Paint se pega con Ctrl+V.
- Sin atajo, la ventana **Recortes** tiene un retardo de 3, 5 o 10 segundos, para capturar un menú abierto.

Las capturas de toda la pantalla (Impr Pant) están explicadas en [Atajos de teclado](atajos.md).

## Iconos

**Inicio > Accesorios > Iconos.** Muestra todos los iconos de la biblioteca del sistema en una rejilla, cada uno con su
nombre. Al pulsar uno, su nombre sale en la barra de abajo. Sirve para ver qué iconos puedes usar en tus programas.

## Fecha y hora

**Inicio > Sistema > Fecha y hora**, o `zona --ventana` en el Terminal. Muestra la zona horaria, la hora local y la UTC.

En el Terminal:

```sh
zona                          # zona, hora local, UTC y el próximo cambio de horario
zona lista Madrid             # busca zonas por nombre o por país
zona Europe/Madrid            # cambia la zona (y la guarda)
zona --formato 24             # reloj de la barra en 24 horas (o 12)
zona --ajustar "2026-12-17 10:30"   # ajusta la hora local
```

- La configuración se guarda al cambiarla. Si el equipo no tiene un disco de datos persistente, la elección se pierde al
  reiniciar, y el programa lo avisa.
- `zona --rtc utc` o `zona --rtc local` cambia la forma en que el reloj de la placa guarda la hora.

## Límites

- La calculadora no hace funciones científicas ni números de más de 12 cifras.

## Otras guías

- [Atajos de teclado](atajos.md)
- [Imágenes: Paint y visor](imagenes.md)
- [Oficina](oficina.md)
- [Configuración](configuracion.md)
