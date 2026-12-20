<!-- categoria: Conoce SaguiOS; orden: 21; titulo: Configuración -->
# Configuración

**Configuración** es el panel donde se cambian las opciones de SaguiOS: la pantalla, el idioma, la fecha, el aspecto,
el teclado, el sonido, la red y las cuentas de usuario. Se abre desde **Inicio > Sistema > Configuración**.

Casi todas las opciones se aplican al momento. Las que tocan el arranque, la red o las cuentas piden permisos de
administrador cuando hace falta.

## El panel

A la izquierda hay una lista de **secciones**, agrupadas en cinco bloques. Pulsa una para verla a la derecha:

| Bloque | Secciones |
|--------|-----------|
| **Sistema** | Pantalla, Aceleración gráfica, Energía y pantalla, Kernel, Fecha y hora, Idioma, Usuarios |
| **Escritorio** | Colores y fondo, Estilos, Barra y menú Inicio, Widgets, Lince (GitHub), Fuentes, Capturas, Sonidos del sistema, Cursor del ratón |
| **Dispositivos** | Teclado, Mandos, Sonido, Impresoras |
| **Red** | Interfaces, Publicidad (DNS), VPN (WireGuard), Unidades de red, Escritorio remoto, Acceso remoto de pruebas |
| **IA** | IA local: modelos |

Algunas secciones no salen en todos los equipos: depende del hardware o de los programas instalados.

## Abrir una sección directamente

Desde el Terminal, `configuracion --ventana SECCION` abre el panel en esa sección. Los nombres de antes también valen:
`pantalla`, `fecha`, `hora`, `fondo`, `colores`, `apariencia`, `esquemas`, `temas`, `fuente`, `sonido`, `teclado`,
`mandos`, `joystick`, `usuarios`, `idioma`, `bloqueo`, `interfaz`, `ifconfig`, `kernel`, `cursor`, `webdav` o `dav`.
Para las cuentas: `configuracion --usuarios`.

## Órdenes del Terminal

Casi todo lo del panel se puede hacer también con órdenes. La más útil para empezar es `configuracion mostrar`, que
enseña el estado de las opciones. Las principales son:

```sh
configuracion teclado es               # distribución del teclado (es, abnt2, la, pt, us, us-intl, uk, fr, de, it)
configuracion idioma es                # idioma de la interfaz (es, pt_BR o en); --sistema vuelve al del sistema
configuracion volumen 50              # volumen del sonido
configuracion zona NOMBRE             # zona horaria
configuracion estilo lista             # los estilos de apariencia (ver la guía Estilos de apariencia)
configuracion barra mostrar            # opciones de la barra de tareas y del menú Inicio
configuracion --aplicar                # vuelve a aplicar la configuración guardada
```

`configuracion` sin nada más abre el panel. Si una orden está mal escrita, sale el uso con todas las opciones.

## Tareas frecuentes

- **Cambiar el idioma:** Sistema > Idioma. Elige el idioma de la interfaz y el programa lo aplica.
- **Fecha y hora:** Sistema > Fecha y hora. Ahí se elige la zona horaria.
- **Teclado:** Dispositivos > Teclado. Hay vista previa, prueba y la opción de cambiar rápido de distribución; con
  **Alt+Mayús** se alterna entre dos distribuciones si lo activas.
- **Sonido:** Dispositivos > Sonido. Volumen, balance, salida y micrófono.
- **Fondo y colores:** Escritorio > Colores y fondo. Degradado, color sólido, imagen o una presentación que cambia
  el fondo cada cierto tiempo.
- **Aspecto de las ventanas:** Escritorio > Estilos. Ver la guía [Estilos de apariencia](estilos.md), que incluye el
  estilo Cristal con ventanas translúcidas.
- **Barra y menú Inicio:** Escritorio > Barra y menú Inicio. Posición (arriba o abajo), tamaño de los iconos, si se oculta
  sola, si agrupa las ventanas, qué se ve en cada botón, el reloj y la fecha, y el aspecto del menú Inicio
  (SaguiOS, Clásico, Dos columnas o Moderno).
- **Energía:** Sistema > Energía y pantalla. Salvapantallas, bloqueo y apagado de la pantalla. Ver
  [Energía y pantalla](energia.md).
- **Red:** Red > Interfaces para ver y cambiar las conexiones; Red > Publicidad (DNS) para bloquear anuncios y rastreo.
  El Wi-Fi tiene su propia ventana, que se abre con el icono de red de la barra (ver la guía [Wi-Fi](wifi.md)).
  El estado de cada interfaz también sale en el [Administrador de tareas](tareas.md), en la pestaña Red.
- **Unidades de red:** Red > Unidades de red. Ver la guía [Unidades de red](unidades-red.md).
- **Cuentas:** Sistema > Usuarios. Se pueden crear cuentas, cambiar la contraseña o el nombre, dar o quitar el
  papel de administrador y borrar una cuenta.
- **Capturas de pantalla:** Escritorio > Capturas. Carpeta y sonido al capturar (ver [Atajos de teclado](atajos.md)).

## Si algo no se aplica

Abre `configuracion mostrar` en el Terminal: dice qué opciones están guardadas. Si una opción no se puede guardar,
el panel lo avisa con un mensaje. Algunas secciones tienen un botón **Predeterminado** que vuelve a los valores de
fábrica. Después de editar a mano un archivo de configuración, `configuracion --aplicar` vuelve a aplicar lo guardado.
