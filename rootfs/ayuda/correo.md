<!-- categoria: Juegos y aplicaciones; orden: 58; titulo: Correo -->
# Correo

**Inicio > Internet > Correo**, o `correo` en el Terminal. Es un cliente de correo con ventana: recibe con **POP3** o
**IMAP** y envía con **SMTP**.

## Configurar la cuenta

La primera vez, `correo` abre la ventana de cuenta. Hay que indicar:

- El servidor que **recibe** (POP3 o IMAP) y su puerto. Lo normal es 110 para POP3 y 143 para IMAP.
- El servidor que **envía** (SMTP) y su puerto: normalmente 587 o 25. Son puertos distintos a los de recibir.
- El usuario y la contraseña, y si quieres cifrar la conexión (TLS).

La cuenta se guarda en `/home/.config/correo`. Ese archivo contiene la contraseña, así que no lo compartas.

Desde el Terminal, las mismas opciones se pasan como argumentos:

```sh
correo --proto imap --host correo.ejemplo.org --porta 143 --porta-envio 587 --utilizador ana --tls
```

## Usarlo

- Los mensajes recibidos se guardan en `/home/correo/`, un archivo por mensaje, para leerlos sin conexión.
- Los mensajes pueden venir en texto plano o en HTML básico; el HTML se convierte a texto.
- Puedes enviar archivos adjuntos.

## Límites

- La red bloquea la ventana mientras espera al servidor: si el servidor tarda, el programa se queda parado un momento.
- El texto llega en UTF-8 y se muestra en Latin-1: los caracteres que no existen en Latin-1 salen mal.

## Otras guías

- [Navegadores: Cipó y NetSurf](navegadores.md)
- [Escritorio remoto y VPN](remoto.md)
