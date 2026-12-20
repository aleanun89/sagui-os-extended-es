# Estilos de apariencia

Un **estilo** (o esquema de apariencia) cambia a la vez los colores de todo el sistema: las ventanas y sus
títulos, los menús, los botones, los campos y las listas, la selección, las barras de desplazamiento, la barra de
tareas, el menú Inicio y el escritorio. Se elige en **Configuración > Escritorio > Estilos** y se aplica al
momento: las ventanas abiertas se repintan solas.

## Estilos incluidos

| Estilo | Cómo es |
|---|---|
| **SaguiOS** | El de siempre (verde y turquesa). Es el de serie; aquí manda el color de acento que se elige en *Colores y fondo*. |
| **SaguiOS clásico** | Gris con biseles y títulos azules, a la manera de los escritorios de los años noventa. |
| **Desierto** | Arena, ocre y marrón; títulos marrones con degradado. |
| **Berenjena** | Violetas oscuros y claros. |
| **Pizarra** | Grises azulados. |
| **Marino** | Azules marinos. |
| **Ladrillo** | Rojos de ladrillo y arcilla. |
| **Lluvia** | Grises azules claros, con los títulos claros y el texto oscuro. |
| **Bosque** | Verdes de bosque. |
| **Alto contraste negro** | Fondo negro, texto blanco y selección amarilla: contraste de 7:1 o más (accesibilidad). |
| **Alto contraste blanco** | Fondo blanco, texto negro y selección azul marino: contraste de 7:1 o más. |
| **Oscuro** | Fondos oscuros y texto claro; los iconos de trazo oscuro se aclaran solos. |

Cada estilo trae su propio acento. En **SaguiOS** el acento elegido en *Colores y fondo* es el que se ve; en los
demás estilos, elegir otro acento recolorea también los títulos y el estilo pasa a ser personalizado.

Más estilos: **Arce** (otoñal), **Lavanda**, **Océano**, **Cereza**, **Grafito** (oscuro con acento naranja), **Nórdico**
(azul grisáceo claro), **Terminal** (verde fósforo sobre negro), **Solarizado claro**, **Solarizado oscuro** y **Alto contraste amarillo**
(amarillo sobre negro) y **Cristal** (ventanas translúcidas, más abajo).

## Cristal: ventanas translúcidas

**Cristal** tiene los controles de «SaguiOS», pero la barra de título, los bordes y la barra de tareas son de
**cristal**: dejan ver lo que hay detrás (el escritorio y las otras ventanas) **desenfocado** y teñido con el color de
acento, con un reflejo claro arriba y las esquinas de arriba redondeadas. La ventana activa lleva más color y más
brillo que las inactivas; el botón de cerrar se pone rojo al pasar el ratón por encima. Como en «SaguiOS», el acento que
eliges en *Colores y fondo* es el color del cristal (con un acento claro, el texto del título pasa a oscuro).

Al elegir **Cristal** aparecen dos opciones bajo la fuente:

- **Transparencia**: sin marcar, el cristal es **opaco** (un degradado con el mismo reflejo, sin dejar ver lo de
  detrás). Es más rápido: úsalo en equipos lentos.
- **Desenfoque**: **Suave**, **Medio** (el de serie) o **Fuerte**. Solo se puede cambiar con la transparencia activada.

Desde el terminal: `configuracion estilo cristal`, `configuracion estilo transparencia 0|1` y
`configuracion estilo desenfoque 1-3`. Se recuerda con el estilo, en `estilo.conf`, en una línea `cristal=TD`: T es la transparencia (0 o 1) y D el desenfoque
(1, 2 o 3). Por ejemplo, `cristal=12` es translúcido con desenfoque medio.

## Fuente del sistema

Bajo la miniatura se elige la fuente de mapa de bits que usan el kernel (títulos, menús, barra, avisos) y la libsagui: **Normal (SaguiOS)**,
**Terminus**, **Terminus negrita** y **Fixed** (todas 8x16 con acentos, ñ y ç). Se aplica en vivo, se guarda por cuenta y cambiar de estilo no la
toca. Desde el terminal: `configuracion estilo fuente 0-3`.

## Vista previa y cambio en vivo

A la derecha de la lista hay una **miniatura** con una ventana activa, otra inactiva, un menú abierto, un botón y
un campo dibujados con el estilo elegido. Al pulsar un estilo de la lista se aplica en vivo y se recuerda para la
próxima vez que entres (se guarda por cuenta, en `/home/.config/estilo.conf`). **Cancelar** devuelve el que había al
abrir Configuración; **Predeterminado** vuelve a «SaguiOS».

## Personalizar

**Personalizar...** abre una lista de elementos (el escritorio arriba y abajo, el título activo con sus dos
colores del degradado, el texto del título, el marco de la ventana, la ventana, el texto, los controles, el campo, la
selección, el menú y su resaltado, la barra de tareas, el acento, la información o tooltip, el texto
deshabilitado y la barra de desplazamiento). Elige uno, pulsa **Cambiar color...** (el selector de color de siempre) y
se aplica al momento. Para quedarte con el resultado, escribe un **nombre** y pulsa **Guardar estilo**: aparece en la
lista (con un asterisco) y se guarda en `/home/.config/estilos.lista`. **Borrar** quita uno guardado.

## Pantalla de inicio de sesión

**Usar en el inicio de sesión** guarda el estilo actual en `/etc/estilo.conf` (pide permisos de administrador); es el
que se ve antes de entrar y al cerrar la sesión. Cada cuenta recupera el suyo al entrar.

## Desde el terminal

```
configuracion estilo                       # el estilo vigente
configuracion estilo lista                 # los incluidos y los guardados
configuracion estilo desierto              # aplica un estilo incluido (clave en minúsculas) o uno guardado
configuracion estilo color 19 123456       # cambia el elemento 19 (barra de tareas) a 123456 (0-25, como en la lista)
configuracion estilo guardar "Mi estilo"   # guarda el vigente con ese nombre
configuracion estilo inicio                # lo usa también en la pantalla de inicio de sesión
configuracion estilo transparencia 0       # Cristal: cristal opaco (1 = translúcido)
configuracion estilo desenfoque 3          # Cristal: desenfoque suave (1), medio (2) o fuerte (3)
```

## Cursor del ratón

En **Configuración > Escritorio > Cursor del ratón** se elige el **tema** de la flecha (**clásico** negro y blanco,
**oscuro** o **moderno**, azul translúcido) y su **tamaño** (**normal**, **grande** y **muy grande**, el doble y el triple;
útil en pantallas grandes o si cuesta ver el cursor). El cambio se ve al momento, hay una vista previa y se guarda en
la configuración de la cuenta (`cursor_tema=` y `cursor_tamano=` en `sagui.conf`). Por la línea de órdenes:
`configuracion cursor oscuro grande` (temas `clasico`, `oscuro`, `moderno`; tamaños `normal`, `grande`, `muygrande`) y
`configuracion cursor mostrar`. Programas: `cursor_op(CURSOR_OP_FIJAR, tema, tamano)` (..

