<!-- categoria: Juegos y aplicaciones; orden: 31; titulo: Abubilla -->
# Abubilla: messaging

**Abubilla** (`/apps/bin/abubilla`, in **Start > Internet**) is the SaguiOS messaging app. In this first phase it speaks **Matrix**
(the open chat network: your own server, matrix.org or your organisation's; with the server bridges you also reach other services). XMPP comes later.

    abubilla                          opens the window
    abubilla --iniciar-sesion SERVER USER [--cacert F]   logs in without a window (the password comes from standard input)
    abubilla --cerrar-sesion          logs out and deletes the token
    abubilla --consola                the same account without a window, with the same commands (/ayuda)

## Logging in

Type the **server** (`matrix.org`, `https://chat.example.org` or `@your_user:example.org`), your **user** and your **password**. Abubilla finds the real server through
`/.well-known/matrix/client`, checks its HTTPS certificate and signs in. **The password is not saved**: only the access *token*, encrypted in your keyring (`~/.config/llavero`,
the same one the network drives use). If the keyring is closed, open it with `dav llavero abrir`.

## The window

- **Left**: your rooms and direct conversations, the most recent on top, with **unread** messages in brackets (`?` is an invitation; `#` an encrypted room). Buttons **Join...**, **Create room**, **Leave room** and **Log out**.
- **Centre**: the conversation. Click an image to see it (thumbnail) and a file to open it; right-click a message for *Reply*, *Copy*, *View or open* and *Save*.
- **Bottom**: the text box (Enter sends, Shift+Enter adds a line). `**bold**`, `*italic*` and `` `code` `` are sent formatted. **Attach** uploads an image or a file.
- **Ctrl+Down / Ctrl+Up** switch room. **Esc** closes the image or cancels the reply.

## Messenger style

The main window is the **contact list**: at the top your picture (the initial in a coloured square), your name, your **status** (click to choose Available, Away, Busy or Appear offline) and your **personal message** (type and press Enter). Below, the search box and the contacts and rooms
grouped into **Favourites, Online, Offline and Groups**, each with its coloured status, its personal message and its unread messages. **Double-click** opens the conversation; right-click gives *Open*, *Favourite* and *Leave*. In the conversation, **Emoticons** opens the picker,
**N** and **C** apply bold and italic, **Nudge** shakes the other person's window (in Matrix it is a special message that other clients show as "¡zumbido!") and **Favourite** marks the room (`m.favourite` tag). Right-click the header to change the **colour theme**.
Commands: `/estado disponible|ausente|ocupado|invisible [message]`, `/favorita`, `/zumbido`. In Matrix the status is your *presence* (Busy shows as Away: Matrix only has three values) and the personal message is its `status_msg`.

## Commands

`/salas`, `/sala N`, `/unirse #alias:server` (or nothing, to accept an invitation), `/crear name`, `/salir`, `/subir path`, `/ver N`, `/abrir N`, `/guardar N [path]`, `/r N [text]` (reply),
`/yo text` and `/cerrar-sesion`. `N` counts messages from the end (1 = the last one).

## Notifications and tray

When a message arrives in a room you are not looking at, Abubilla shows a **system notification** and plays the sound of the **"message"** action (the call of a hoopoe; you can choose, mute or
change it in *Settings > System sounds*). While Abubilla is open, the **tray** shows a bubble with the number of unread messages; click it to come back to the window.
The **Open at login** checkbox starts it on its own when you sign in.

## Encrypted rooms

End-to-end encrypted rooms are shown as such, with the notice "encryption is not yet available in Abubilla": they cannot be read or written (Abubilla **never** sends plain text to an encrypted room).
Encryption will come in a later phase.

## Credits

The notification sound is a clip of the hoopoe (*Upupa epops*) call from "Abubilla.ogg" by **Sternanita3**, licence **CC BY-SA 4.0**
(<https://commons.wikimedia.org/wiki/File:Abubilla.ogg>), modified (trimmed, filtered and normalised).
