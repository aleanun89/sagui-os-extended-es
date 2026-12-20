# Cipó, el navegador de SaguiOS

Motor de páginas propio (`userland/web/`, ver `docs/cipo-compatibilidad.md`), QuickJS para JavaScript, HTTP/HTTPS (TLS 1.2 y 1.3).

## Ventana
Pestañas arriba; debajo, la barra de herramientas (atrás, adelante, recargar/parar, inicio, dirección con candado y estrella, menú ≡) y, si se quiere, la barra de marcadores.

- **Pestañas:** favicon o icono genérico, × para cerrar, «+» para otra, clic central cierra, arrastrar reordena, botón derecho = menú (recargar, duplicar, cerrar, cerrar las demás). Hasta 16; la rueda sobre las pestañas pasa de una a otra.
- **Candado:** verde = HTTPS válido, ámbar = sin verificar, rojo = HTTP. Un clic muestra el certificado.
- **Dirección:** sugerencias de marcadores e historial al escribir; texto suelto = búsqueda con el motor elegido.
- **Estrella:** marca la página; si ya está marcada, editar o quitar.

## Atajos
Ctrl+T nueva · Ctrl+W cerrar · Ctrl+Tab siguiente · Ctrl+L dirección · Ctrl+D marcar · Ctrl+B menú de marcadores · Ctrl+Mayús+B gestor · Ctrl+H historial · Ctrl+J descargas · Ctrl+F buscar · F5/Ctrl+R recargar · Alt+Izq/Der atrás/adelante · Alt+Inicio página de inicio · Ctrl++ / Ctrl+- / Ctrl+0 (o Ctrl+rueda) acercar, alejar y tamaño normal. Esc cierra el panel.

## Paneles (menú ≡)
Marcadores (carpetas, abrir/editar/borrar, importar y exportar HTML «Netscape bookmark file»), Historial (búsqueda), Descargas (progreso, pausa, cancelar, abrir carpeta), y los ajustes General, Privacidad y Rendimiento.

## Ajustes (`/home/.config/cipo/cipo.conf`, `clave=valor`)
`inicio_modo` (0 página propia, 1 en blanco, 2 dirección), `inicio_url`, `buscador` (DuckDuckGo, Wikipedia, Google, Bing), `hilos` (descargas simultáneas, 1-12, recortado al leer), `descargas` (carpeta), `js`, `imagenes`, `barra_marcadores`. Otros ficheros: `marcadores`, `historial`, `posicoes`.

## Zoom, bloques con desplazamiento y medios (D489)

- **Zoom:** Ctrl++ y Ctrl+- (25 %…500 %), Ctrl+0 vuelve al 100 %, Ctrl+rueda; también en el menú ≡. El texto se reparte otra vez (no se estira la imagen) y es **por sitio**
  (`~/.config/cipo/zoom`).
- **Bloques con `overflow: auto/scroll`:** barra con carril y pulgar; la rueda mueve el bloque bajo el puntero y, cuando llega al tope, la página; arrastra el pulgar o haz clic en el carril.
- **`<video controls>` y `<audio controls>`:** barra de reproducir/pausa, tiempo, progreso (un clic salta) y volumen. `<audio>` abre WAV, MP3 y FLAC; `<video>`, MP4 H.264/AAC. Solo un medio a la vez. Un clic en el vídeo lo pausa.

## Pintura sin parpadeo (D441)

La página se pinta en un búfer aparte y se copia a la ventana de una vez (nunca se ve el fondo vacío). Durante la carga la
maquetación y el repintado se agrupan (como mucho cada 80 ms, más uno final). Al desplazarse se mueven las filas ya
pintadas y solo se pinta la franja nueva (si hay `fixed`/`sticky` o un vídeo, se repinta entera de una vez).

## Descargas simultáneas y red por hilos (D373, D522)
La ventana no espera a la red: cada pestaña tiene un gestor con su hilo que baja el documento, pide sus hojas de estilo en cuanto llega y lanza hasta N hilos hijos (el ajuste «hilos», 4 por defecto) para las imágenes y fuentes web; los hijos también decodifican las imágenes. Mientras llega el documento, la página anterior sigue a la vista y responde; otra navegación, Parar o cerrar la pestaña abandonan lo que esté en curso sin esperar. Con 1 hay un solo hijo (en serie). Si la memoria libre no alcanza (equipos de 128-256 MB), el valor efectivo baja y el panel Rendimiento lo dice. `cipo --hilos N [dirección]` lo fija solo esa vez. La TLS es reentrante: las conexiones HTTPS también van en paralelo. Medido (QEMU, 30 imágenes de 250 ms, D373): 1 → 7800 ms, 4 → 2080 ms, 12 → 870 ms.

**Panel Red** (F12, Ctrl+Mayús+E o el menú «≡»): a la derecha, una fila por petición de la página (estado HTTP, tipo, archivo, tamaño o «caché», el hilo que la bajó y una cascada de tiempos); al pulsar una fila, su dirección, inicio y duración; si es un WebSocket, sus tramas enviadas y recibidas con hora, tamaño y texto. Se actualiza mientras carga; abrirlo o cerrarlo no recarga la página.

## Red (D487)
- **Cookies** completas (Domain, Path, Expires, Max-Age, Secure, HttpOnly, SameSite); las persistentes se guardan por usuario en `/home/.config/cipo/cookies`. Panel Privacidad: cuántas hay y «Borrar cookies y caché».
- **Formularios** con `method=post` (urlencoded, `multipart/form-data` o `text/plain`) y redirecciones 301/302/303/307/308 con el método correcto.
- **JavaScript**: `fetch`, `XMLHttpRequest`, `FormData`, `Blob`, `AbortController`, CORS sencillo y `WebSocket` (`ws://` y `wss://`; la conexión se abre en un hilo, D522); `localStorage` persistente (`/home/.config/cipo/storage/`, 1 MB por origen) y `sessionStorage`, por origen.
- Respuestas **gzip, deflate y brotli**; **caché HTTP** en memoria (`Cache-Control`, `ETag`, `Last-Modified`); User-Agent `Mozilla/5.0 (X11; SaguiOS i686) Cipo/8.5 (like Gecko)`.
- `sobre:red` muestra el estado de la red; `sobre:red?recargar` (escrito en la barra) relee cookies y almacenamiento del disco.

## HTTP/2 (D676)
- Por **ALPN** se ofrece `h2` y `http/1.1`: si el servidor elige `h2`, el Cipó habla **HTTP/2** (cliente propio, RFC 9113, con **HPACK**
  propio, RFC 7541); si no, HTTP/1.1 como siempre. `cipo --http1` lo desactiva (para comparar).
- **Una conexión por servidor** y varias peticiones a la vez por ella (los hilos de descarga de D522 comparten la conexión): sin
  apretón de manos TLS por recurso y sin el tope de 6 conexiones por servidor de D635 (que sigue para HTTP/1.1).
- Cookies, redirecciones, gzip/deflate/brotli, caché, `fetch`/`XMLHttpRequest` y formularios van igual: por dentro la respuesta
  HTTP/2 se entrega como una de HTTP/1.1. Sin *server push* y sin prioridades.
- Robustez: tramas de hasta 16 KB, cabeceras de hasta 64 KB, tabla HPACK de 4 KB, ventana de 256 KB por petición; si el servidor
  rechaza una petición (REFUSED_STREAM, GOAWAY) o manda algo mal formado, la petición se repite por HTTP/1.1, y tras un error de
  protocolo ese servidor va por HTTP/1.1 diez minutos. Ninguna espera es sin plazo.
- El **panel Red** (F12) tiene la columna «Prot» (`h1`/`h2`) y el detalle dice «HTTP/2» o «HTTP/1.1»; `sobre:red` lista las
  conexiones HTTP/2 vivas, los servidores «solo HTTP/1.1» y los contadores.
- Medidas (QEMU con KVM): página local con 48 recursos y 12 hilos, 1720 ms por HTTP/1.1 y 820 ms por HTTP/2; es.wikipedia.org
  1460 -> 750 ms, github.com 1130 -> 200 ms, google.com 290 -> 70 ms.

## JavaScript y DOM (D488)
DOM mutable con remaquetado incremental, eventos completos, bucle de eventos, medidas e historial: ver la ayuda «Cipó: JavaScript y DOM» (`rootfs/ayuda/cipo-javascript.md`).

## Pendiente
Modo de compatibilidad; HTTP/3 (QUIC); `<input type=file>` en formularios; `<script src>` externos; los `@import` y el `fetch` de los scripts aún se bajan en el hilo principal; Web Workers.

Pruebas: `tests/h373_cipo_ui.py` (`ui` o `hilos` para una parte), `tests/h487_rede.py` (red), `tests/h488_cipo_js_dom.py` (JavaScript y DOM), `tests/h489_cipo_css_medios.py` (zoom, overflow, tablas, CSS y medios), `tests/h522_cipo_red.py` (panel Red y ventana que responde), `tests/h676_http2.py` (HTTP/2: HPACK en el PC, servidor h2 local, vuelta a HTTP/1.1 y medidas). Decisiones: D373, D487, D488, D489, D522, D676.
