<!-- categoria: Conoce SaguiOS; orden: 20; titulo: Administrador de tareas -->
# Administrador de tareas

El **Administrador de tareas** muestra los programas y procesos que están en marcha, cuánta CPU y memoria usan, las
ventanas abiertas, las conexiones de red y los servicios del sistema. También sirve para cerrar un programa que no
responde.

## Cómo se abre

- **Inicio > Sistema > Administrador de tareas**.
- Con el teclado: **Ctrl+Alt+Supr** (lo trae al frente si ya está abierto) o **Ctrl+Mayús+Esc**.
- Desde el Terminal, `tareas -t` imprime una sola muestra de un segundo, como un `top` de una pasada.

La ventana cambia de tamaño y las tablas usan todo el espacio que haya.

## Las pestañas

| Pestaña | Qué muestra |
|---------|-------------|
| **Procesos** | La tabla de procesos. Es la de siempre. |
| **Rendimiento** | Una miniatura por recurso (CPU, Memoria, Swap, Disco, Red, GPU y Sensores) y, a la derecha, el gráfico del recurso elegido de los últimos 60 segundos. |
| **Ventanas** | Las ventanas abiertas, con el botón **Cerrar ventana** (lo mismo que la X). |
| **Red** | Cada interfaz (por ejemplo `eth0` y `lo`): estado, driver, MAC, direcciones, contadores y velocidad. Debajo, las conexiones con el programa que las abrió. |
| **Servicios** | Los servicios del supervisor: estado, PID, memoria, tiempo en marcha, reinicios y si arrancan solos. |
| **Detalles** | El proceso elegido en Procesos: planificador, pila e hilos. |

Solo se consultan el kernel y los sensores de la pestaña que está a la vista, una vez por segundo.

## Procesos

Las columnas son PID, Nombre, Usuario, Padre, Estado, CPU %, T. CPU (tiempo de CPU), Memoria, Ventana, Núcleo,
Hilos y Prior. (prioridad). Por defecto salen las de siempre; **Hilos** y **Prior.** se añaden con el botón derecho
sobre la cabecera, igual que las demás.

- **Ordenar:** pulsa el título de una columna. Pulsa otra vez para invertir el orden. En las columnas numéricas, lo primero es el valor mayor.
- **Buscar:** escribe; la tabla se filtra por nombre o PID, y por usuario si la columna Usuario está visible. **Esc** borra la búsqueda.
- **Agrupar:** el botón derecho sobre la cabecera ofrece **Árbol de procesos** (cada proceso debajo del que lo creó)
  y **Agrupar por tipo** (Aplicaciones, Procesos en segundo plano y Procesos del sistema).
- **Colores de calor:** cuanto más CPU o memoria usa un proceso, más llamativo sale su color.
- **Botón derecho sobre un proceso:**
  - **Finalizar proceso** (también **Supr**).
  - **Prioridad más alta** y **Prioridad más baja**. Para subir la prioridad hace falta ser administrador.
  - **Detalles e hilos**.
  - **Afinidad**: si el equipo tiene varias CPU, deja el proceso en todas o solo en la CPU 0.
  - **Plegar grupo** y **Desplegar grupo**, cuando el árbol está activo.
  - **Abrir ubicación del archivo**: abre la carpeta del programa.

### Finalizar un proceso

Antes de cerrarlo, el Administrador pregunta. Si el proceso es un shell o el Terminal, avisa de que se perderá lo que
esté haciendo. Los procesos del kernel (el PID 0 y los que no tienen usuario) no se pueden finalizar.

Si un programa no responde, finalízalo desde aquí. Si lo cierras, lo que no estuviera guardado se pierde.

## Red

En la pestaña **Red** sale cada interfaz con sus datos. Para una interfaz que no es de bucle (`lo`) hay dos botones:

- **Renovar DHCP**: pide una dirección nueva al servidor.
- **Desactivar interfaz** (o **Activar interfaz**, si ya está desactivada).

Debajo están las conexiones abiertas, con el programa que las usa. Para cerrar una, elígela y pulsa **Supr**, o usa el
botón derecho y **Cerrar conexión**; en los dos casos pide confirmación. Si no hay interfaces, la pestaña lo dice.

## Servicios

La pestaña **Servicios** lista los servicios del supervisor. Con el servicio elegido:

- **Iniciar** o **Parar**, según esté en marcha.
- **Reiniciar**.
- **Activar** o **Desactivar** el arranque automático.

Son las mismas acciones que da la orden `servicio` del Terminal.

## Lo que no muestra todavía

Los argumentos y los archivos abiertos de cada proceso no aparecen: el kernel todavía no los expone.
