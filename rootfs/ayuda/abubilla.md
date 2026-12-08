<!-- categoria: Juegos y aplicaciones; orden: 31; titulo: Abubilla -->
# Abubilla: mensajería

**Abubilla** (`/apps/bin/abubilla`, en **Inicio > Internet**) es la aplicación de mensajería de SaguiOS. En esta primera fase habla **Matrix**
(la red abierta de chat: tu propio servidor, matrix.org o el de tu organización; con los puentes del servidor llegas también a otros servicios). XMPP vendrá después.

    abubilla                          abre la ventana
    abubilla --iniciar-sesion SERVIDOR USUARIO [--cacert F]   inicia la sesión sin ventana (la contraseña, por la entrada estándar)
    abubilla --cerrar-sesion          cierra la sesión y borra el token
    abubilla --consola                la misma cuenta sin ventana, con las mismas órdenes (/ayuda)

## Iniciar sesión

Escribe el **servidor** (`matrix.org`, `https://chat.ejemplo.org` o `@tu_usuario:ejemplo.org`), tu **usuario** y tu **contraseña**. Abubilla busca el servidor real por
`/.well-known/matrix/client`, comprueba su certificado HTTPS y entra. **La contraseña no se guarda**: solo el *token* de acceso, cifrado en tu llavero (`~/.config/llavero`,
el mismo de las unidades de red). Si el llavero está cerrado, ábrelo con `dav llavero abrir`.

## La ventana

- **Izquierda**: tus salas y conversaciones directas, la más reciente arriba, con los mensajes **sin leer** entre paréntesis (`?` es una invitación; `#` una sala cifrada). Botones **Unirse...**, **Crear sala**, **Salir sala** y **Cerrar sesión**.
- **Centro**: la conversación. Pulsa una imagen para verla (miniatura) y un fichero para abrirlo; el botón derecho sobre un mensaje da *Responder*, *Copiar*, *Ver o abrir* y *Guardar*.
- **Abajo**: la caja de texto (Intro envía, Mayús+Intro otra línea). `**negrita**`, `*cursiva*` y `` `código` `` se envían con formato. **Adjuntar** sube una imagen o un fichero.
- **Ctrl+Abajo / Ctrl+Arriba** cambian de sala. **Esc** cierra la imagen o cancela la respuesta.

## Estilo Messenger

La ventana principal es la **lista de contactos**: arriba tu imagen (la inicial en un cuadrado de color), tu nombre, tu **estado** (pulsa para elegir Disponible, Ausente, Ocupado o Invisible) y tu **mensaje personal** (escribe y pulsa Intro). Debajo, el buscador y los contactos y salas
agrupados en **Favoritos, Conectados, Desconectados y Grupos**, cada uno con su estado de color, su mensaje personal y los mensajes sin leer. **Doble clic** abre la conversación; el botón derecho da *Abrir*, *Favorita* y *Salir*. En la conversación, **Emoticonos** abre el selector,
**N** y **C** ponen negrita y cursiva, **Zumbido** sacude la ventana del otro (en Matrix es un mensaje especial que otros clientes ven como «¡zumbido!») y **Favorita** marca la sala (etiqueta `m.favourite`). El botón derecho sobre la cabecera cambia el **tema de color**.
Órdenes: `/estado disponible|ausente|ocupado|invisible [mensaje]`, `/favorita`, `/zumbido`. En Matrix, el estado es tu *presencia* (Ocupado se ve como Ausente: Matrix solo tiene tres valores) y el mensaje personal su `status_msg`.

## Órdenes

`/salas`, `/sala N`, `/unirse #alias:servidor` (o sin nada, para aceptar una invitación), `/crear nombre`, `/salir`, `/subir ruta`, `/ver N`, `/abrir N`, `/guardar N [ruta]`, `/r N [texto]` (responder),
`/yo texto` y `/cerrar-sesion`. `N` cuenta los mensajes desde el final (1 = el último).

## Avisos y bandeja

Cuando llega un mensaje en una sala que no estás mirando, Abubilla muestra un **aviso del sistema** y toca el sonido de la acción **«mensaje»** (el canto de una abubilla; se elige, se silencia o se cambia
en *Configuración > Sonidos del sistema*). Mientras Abubilla está abierta, la **bandeja** muestra un globo con el número de mensajes sin leer; púlsalo para volver a la ventana.
La casilla **Abrir al iniciar la sesión** la abre sola al entrar.

## Salas cifradas

Las salas cifradas de extremo a extremo se muestran como tales, con el aviso «el cifrado aún no está disponible en Abubilla»: no se pueden leer ni escribir (Abubilla **nunca** envía en claro a una sala cifrada).
El cifrado llegará en una fase posterior.

## Créditos

El sonido de aviso es un recorte del canto de la abubilla (*Upupa epops*) de «Abubilla.ogg», de **Sternanita3**, licencia **CC BY-SA 4.0**
(<https://commons.wikimedia.org/wiki/File:Abubilla.ogg>), modificado (recortado, filtrado y normalizado).
