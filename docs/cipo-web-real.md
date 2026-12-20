# Cipó frente a la web real: diagnóstico medido (fase 0, 2026-12-20)

Rama `v8.5.9.3-cipo-real`. Cipó ya pasa 308/316 filas de `docs/cipo-compatibilidad.md`; esto mide lo que falta en la web de verdad.

## Cómo se midió

- `tests/cipo_web_real.py NOMBRE URL`: arranca el SaguiOS en QEMU (KVM, 1 GB, red de usuario `e1000`, VESA 1024x768), abre `cipo URL`, espera «pronto» y «recursos listos», captura y resume el registro serie. Sin datos personales ni sesiones. `--local`, `--apis`, `--arreglos` y `--redir-https` son autopruebas sin Internet.
- Cipó ahora escribe en el serie: `cipo: medida inicio|pronto|recursos N ms, memoria libre K KB`, una línea `cipo: rec ESTADO CODIGO MIME [error] detalle URL` por recurso y `cipo: imagem no decodificada: motivo, formato F, N bytes`. Los errores de JavaScript ya salían (`qjs: erro em ...`).
- «Pronto» = documento y CSS maquetados y primera pintura; «recursos» = imágenes y fuentes terminadas. La memoria es la que baja del total libre del sistema (incluye pilas de hilos, montón de QuickJS y búferes de imagen).
- Las URL largas entran por una redirección local 302 (la orden de arranque de pruebas corta a 63 caracteres).
- Las cifras de la tabla son de la corrida final (KVM, 1 GB), después de los arreglos de la sección «Arreglado». Los «antes» están en la columna de resultado y en la sección de arreglos.

## Tabla (16 webs, KVM, después de los arreglos)

Uso 0-5: 0 no sirve, 3 se lee con carencias, 5 como un navegador moderno. «Antes» = primera medición. Capturas: `docs/capturas/HCIPO-REAL-*.png`.

| Web | Pronto / recursos (ms) | Memoria | Qué falla ahora | Uso antes -> ahora |
| --- | --- | --- | --- | --- |
| es.wikipedia.org (artículo) | 1340 / 4650 | 137 MB | 1 WebP | 5 -> 5 |
| html.duckduckgo.com | 2410 / 3480 | 22 MB | favicon externo 404 | 4 -> 4 |
| duckduckgo.com (JS) | 1850 / 3950 | 26 MB | 1 WebP | 3 -> 4 (jQuery arranca) |
| news.ycombinator.com | 1510 / 2110 | 15 MB | nada | 5 -> 5 |
| developer.mozilla.org | 1930 / 2570 | 33 MB | nada (antes «Redirección no válida») | 0 -> 4 |
| github.com/torvalds/linux | 4890 / 5500 (fase 2: 3600 / 4200) | 73 MB (fase 2: 87 MB) | fase 2: **arreglada** la maqueta (índice de reglas lleno); quedan 7 WebP y la lista de archivos sin rellenar | 1 -> 1 (fase 2: 4) |
| elpais.com portada | 820 / 8840 | 517 MB | memoria; nada más | 3 -> 4 (94 fotos) |
| as.com portada | 7740 / 14380 | 146 MB | lento; sin errores JS | 2 -> 3 (portada con fotos) |
| bbc.com/news | 6440 / 8130 | 36 MB | 22 WebP; `tinypass.min.js` (`substr`) | 2 -> 2 |
| books.toscrape.com (tienda) | 2140 / 4750 | 292 MB | memoria (20 miniaturas) | 3 -> 4 (20 portadas) |
| wordpress.org/news (blog) | 2930 / 4220 | 34 MB | nada | 3 -> 4 |
| google.com/search | 630 / 1170 | 11 MB | solo el aviso de consentimiento | 2 -> 2 |
| stackoverflow.com | 1080 / 1080 | 8 MB | desafío de Cloudflare («Just a moment...») | 0 -> 0 |
| old.reddit.com | 1390 / 2360 | 38 MB | pantalla de bienvenida (muro) | 0 -> 0 |
| openstreetmap.org | 980 / 1480 | 40 MB | Leaflet no arranca (`L`, `i18n.store`) | 1 -> 1 |
| youtube.com | 3390 / 3910 | 109 MB | `webcomponents-all-noPatch`, módulos ES | 1 -> 1 |

Ninguna web colgó ni tumbó a Cipó (0 de 16 caídas). DNS y TLS 1.2/1.3 fueron bien en todos los sitios; gzip y brotli, sin un solo fallo. Errores de JavaScript en las 16 webs: **71 antes, 6 después** (BBC 1, OSM 3, YouTube 2).

## Sonda de APIs de JavaScript (`tests/webreal/apis.html`)

335 expresiones probadas dentro de QuickJS: **faltaban 182, faltan 99** tras los arreglos (`python3 tests/cipo_web_real.py --apis` da la lista exacta). Siguen faltando, por frecuencia de uso: `Range`/`Selection` reales, `XMLSerializer`, `ReadableStream`/`WritableStream`/`TransformStream`, `crypto.subtle`, `FileReader`, `EventSource`, `Worker`/`SharedWorker`/`ServiceWorker`, `WebAssembly`, `indexedDB`, `caches`, `Notification`, `ShadowRoot`/`attachShadow`, `Element.animate`, `OffscreenCanvas`/`Path2D`/`ImageData`/`createImageBitmap`, `CanvasRenderingContext2D`/`WebGL*` como constructores globales, `AudioContext`, `RTCPeerConnection`, `document.evaluate` (XPath), `visualViewport`, `PerformanceObserver` real, `document.all`, `window.event`.

## Ranking de causas (webs de las 16 que mejoraría cada una)

Primera columna: estado tras esta fase.

| # | Causa | Webs | Estado |
| --- | --- | --- | --- |
| 1 | **JPEG progresivo sin decodificar** | 5 (elpais, as, tienda, wordpress, ddg) | **ARREGLADO** (decodificador SOF2) |
| 2 | **WebP sin decodificar** (descartado a propósito en `motor.c`) | 5 (bbc, github, wikipedia, ddg, ddg-html): 22+7+1+1+1 imágenes | **ARREGLADO** (D681: decodificador propio) |
| 3 | **APIs de JavaScript que faltaban** (`Intl`, `MessageChannel`, `customElements`...) | 6 (as, oldreddit, youtube, bbc, osm, ddg) | **ARREGLADO** lo más usado; quedan módulos ES y Web Components reales |
| 4 | **Límites del motor CSS** (256 declaraciones por regla, 512 candidatas por elemento, 12 hojas, `@layer` sin precedencia; fase 2: índice de reglas fijo de 4096 claves, 12 clases por elemento, escapes de Tailwind) | github (todos), sitios con Tailwind o temas grandes | **ARREGLADO** (fase 2: D680, GitHub ya se maqueta bien) |
| 5 | **Scripts no JavaScript ejecutados** (`application/json`, `ld+json`...) | 8 (58 errores) | **ARREGLADO** |
| 6 | **DOM que pide jQuery 1.x y Bootstrap** | 2 (ddg, tienda) | **ARREGLADO** |
| 7 | **Redirección con `Location` relativo desde HTTPS** | mdn y cualquier sitio que las use | **ARREGLADO** |
| 8 | **Memoria** (100-520 MB). La causa no eran las imágenes, sino la **maquetación**: cada una dejaba 1-10 MB en la arena del motor | elpais 517 MB, tienda 292 MB, as 146 MB, wikipedia 137 MB | **ARREGLADO** (D681): 26-119 MB, ver «WebP y memoria» |
| 9 | Muros anti-bot (Cloudflare, consentimiento, Reddit) | 3 | no es de Cipó |
| 10 | Aplicaciones JS pesadas (módulos ES, Web Components, Workers, mapas) | youtube, osm | pendiente (fase 3) |
| 11 | Latencia total (as.com 14 s, 117 recursos) | as, elpais, bbc | HTTP/2 (otro agente) y menos viajes |

## WebP y memoria (D681, rama `v8.5.9.3-cipo-imagenes`)

Misma herramienta y máquina (KVM, 1 GB), 2026-12-20. «Memoria» = lo que baja la memoria libre del sistema al acabar de cargar
(«recursos»); «montón» = lo que tiene el `aloca` de Cipó en ese momento (línea nueva en el registro: `memoria_total()`).
«Antes» son las cifras de la tabla de arriba.

| Web | Memoria antes -> ahora | Montón | Píxeles de imagen (presupuesto 48 MB) | Imágenes decodificadas | WebP que fallaban |
| --- | --- | --- | --- | --- | --- |
| elpais.com | 517 -> **119 MB** | 118 MB | 47 MB (11 liberadas, 108 reducidas) | 152 (antes 94) | 0 |
| books.toscrape.com (tienda) | 292 -> **26 MB** | 25 MB | 1,2 MB | 20 | 0 |
| as.com | 146 -> **101 MB** | 99 MB | 47 MB (47 liberadas) | 265 | 0 |
| es.wikipedia.org | 137 -> **58 MB** | 48 MB | 1,8 MB (25 reducidas) | 28 | 1 -> 0 |
| github.com/torvalds/linux | 73 -> **69 MB** | 68 MB | 4 MB | 8 | 7 -> 0 |
| bbc.com/news | 36 -> **34 MB** | 33 MB | 6,8 MB (20 reducidas) | 23 (antes 1) | 22 -> 0 |
| duckduckgo.com | 26 -> **17 MB** | 17 MB | 0 | 0 (hoy no sirvió el WebP) | 1 -> 0 |

**Lo que pasaba de verdad.** Con el montón en el registro se vio que en la tienda las 20 portadas ocupaban 1,2 MB de píxeles y el
montón crecía **10 MB en cada maquetación** (una por imagen que llegaba). Contado por quién pedía a la arena del motor (que
solo se devuelve al cerrar la página): `tabela()` pedía 88 KB por llamada aunque la tabla estuviera vacía y el *clearfix* de
Bootstrap (`::before`/`::after` con `display:table`) la llama cientos de veces (5,6 MB por maquetación); los contextos de floats
de `fluxo()`, 0,5 MB; los fragmentos de línea, ~800 KB en El País. Arreglado: `tabela()` del tamaño de la tabla, contextos y
fragmentos que se reusan. Las imágenes sí pesaban en El País y AS (más de 48 MB de fotos): ahí entra el gestor de memoria de
imágenes (reducir al tamaño mostrado, liberar lo lejano, decodificar de nuevo al volver).

**Lo que queda.** Unos 100-150 KB por maquetación siguen yendo a la arena (enlaces `alvo_link`, `achatar`, `flex`/`grid`):
una página que se maqueta sin parar (animaciones por JS) sigue creciendo, más despacio. El arreglo de fondo es una arena de
maquetación que se vacía en cada una (con cuidado: `cmds`, `alvos` y `regs` viven entre maquetaciones). GitHub (68 MB) y AS
(52 MB sin contar fotos) son ya hoja de estilo, DOM y QuickJS.

## Arreglado en la fase 0-1 (cada uno con prueba sin red; antes -> después)

1. **Scripts que no eran JavaScript** (`application/json`, `ld+json`, `importmap`...) se ejecutaban: `SyntaxError` en 8 webs. Ahora no se ejecutan. `tests/cipo_web_real.py --arreglos`.
2. **DOM para jQuery 1.x/Bootstrap**: `el.attributes['x']`, `document.implementation.createHTMLDocument`, `Image`/`Option`/`Audio`, `NodeFilter`, `performance.timing`, `document.readyState` inicial. jQuery arranca en DuckDuckGo y la tienda (7 errores -> 0 en cada una). Misma prueba.
3. **Redirecciones con `Location` relativo desde HTTPS** daban «Redirección no válida» (`juntar_url` solo entendía `http://`): MDN 0 -> 4. `--redir-https` (servidor TLS local con autoridad propia en el ramdisk).
4. **JPEG progresivo** (`userland/libsagui/imagem_jpeg.c`, escaneos DC/AC con aproximaciones sucesivas, sin entrelazar y entrelazado; la IDCT es la de siempre): imágenes decodificadas en elpais 6 -> 94, as 51 -> 91, tienda 0 -> 20, wordpress 1 -> 6. Prueba: `tests/jpeg_progresivo.py` (compila el decodificador en el anfitrión y compara con libjpeg: diferencia media 0.4-3 sobre 255; una foto real de 125x155: 0.43) y el navegador (`--arreglos`).
5. **APIs de JavaScript** (`userland/web/quickjs/qjs_extra.js`, se evalúa tras el DOM): `Intl` (NumberFormat, DateTimeFormat, PluralRules, Collator, RelativeTimeFormat, ListFormat, Segmenter), `toLocaleString`, `MessageChannel`/`MessagePort`/`BroadcastChannel` mínimo, `structuredClone`, `crypto.getRandomValues`/`randomUUID`, `DOMParser`, `createTreeWalker`/`createNodeIterator`, `CSS.escape`/`supports`, `customElements` mínimo (define/get/whenDefined, sin mejora de elementos existentes), y piezas de window/document/navigator. Sonda 182 -> 99 faltantes; as.com pasa de portada vacía a portada con fotos. Prueba: `--arreglos` (valores comprobados: `Intl.NumberFormat('es-ES')` da «1234,50» como Chrome).
6. **Límites del motor CSS** (`motor.c`): hasta 4096 declaraciones por regla (eran 256), 4096 candidatas por elemento (512), 48 hojas por página (12) y `@layer` pierde frente a lo que no está en capa (la cascada de capas, simplificada a dos niveles). Antes -> después con la misma prueba: 2000 variables, la última no se resolvía (fondo rojo de reserva) -> verde; 30 hojas, fallaban de la 13 a la 30 -> todas; regla en capa con más especificidad ganaba -> pierde. Pruebas: `--muchas-vars`, `--muchas-hojas`, `--capas`.

Regresiones vigiladas: `h271_cipo_css` 311/316 filas (antes 305-308), `h123_cipo_imagens`, `h488_cipo_js_dom` y `h489` (tablas, css) pasan.

## GitHub sin maquetarse bien (resuelto en la fase 2, ver abajo)

Con el repositorio de Linux, GitHub carga sus 21 hojas (hay 31; las otras 10 son temas de daltonismo), sin errores de JavaScript, pero el menú de navegación (`h2.visuallyHidden__...`) se ve en lugar de estar oculto y la cabecera de marketing (oscura por diseño) ocupa toda la pantalla. Se reprodujo **sin red** guardando el HTML y las 31 hojas en local (la página con todas las hojas deja `position:static`; con solo las hojas `*.module.css` sí es `absolute`): el culpable es una regla de las hojas que no son módulos (`github`, `global`, `primer-tailwind-compatible`, `tailwind`, `repository`...). Falta la bisección fina (no se hizo por tiempo). Es el mejor candidato para la fase 2.

## ¿Motor de maquetación nuevo, o ampliar el actual?

**Ampliar el actual.** Todo lo que falló en las 16 webs fue de dos clases: (a) límites fijos o simplificaciones del motor actual (256/512/12, `@layer`, `<details>`, imágenes) y (b) APIs de JavaScript que faltan. Ninguna web falló por la arquitectura (una pasada, flex/grid/tabla, cascada con buckets): Wikipedia, MDN, Hacker News, El País, DuckDuckGo y la tienda se ven bien, y h271 pasa 311/316. Lo que sí hay que vigilar es el **rendimiento** del motor con CSS grande: GitHub trae 15 057 reglas y 16 355 usos de `var()`, y la búsqueda de variables es una lista enlazada por elemento recorrida hasta el `html` (hasta 1900 nodos de lista por consulta): `pronto` pasó de 1,5 s a 4,9 s al aplicarse todas las hojas. Antes de fiarse de las páginas grandes hay que indexar las variables (tabla hash por nombre en el nodo que las define) y el recorrido de reglas. Un motor nuevo solo se justificaría por Shadow DOM, módulos ES y Web Components reales (YouTube, Reddit nuevo), que son del lado de JavaScript/DOM y no de la maquetación.

## Red del kernel (TCP) para lanzar el encargo con datos

**Hecho (2026-12-20, D679, rama `v8.5.9.3-tcp-rendimiento`):** SACK y cola fuera de orden, NewReno, marcas de tiempo, RTO de la RFC 6298 y anillos de hasta 512 KB; con 50 ms de ida y vuelta la descarga pasa de 2,2 a 5,0 MB/s y con 1 % de pérdida de 105 a 400-1 080 KB/s (`tests/h677_tcp_perdida.py`). Lo de abajo es el estado de antes. (El «sin ACK diferido» era un error: el ACK retrasado existe desde la D437.)

Medido (guest -> servidor Python del anfitrión por `-nic user,model=e1000`, KVM): descarga de 24 MB a **70-72 MB/s**, es decir que el TCP del kernel (`kernel/rede/tcp.c`) no limita en la red local de QEMU. Lo que dice el código (cabecera de `tcp.c`) y el registro `[REDE] TCP` y condiciona el rendimiento en Internet real:

- Recepción en un anillo de **128 KB**; la escala de ventana (RFC 7323, D437) solo se usa si el otro lado la ofrece (el slirp de QEMU no la ofreció: «sin escala de ventana», ventana efectiva 64 KB). Con RTT de 50 ms, 128 KB limitan a ~2,6 MB/s (21 Mbit/s) y 64 KB a ~1,3 MB/s.
- Envío: anillo de **64 KB**, que con RTT alto limita lo subido igual.
- **Sin control de congestionamiento** («manda lo que la ventana del otro lado permita»): en redes reales con pérdidas o buffers pequeños es mal ciudadano y se autolimita por timeouts.
- Retransmisión «vuelve al primer byte no confirmado» (go-back-N) + retransmisión rápida con 3 ACK repetidos, **sin SACK**: una pérdida reenvía toda la ventana.
- RTO mínimo 200 ms (Jacobson/Karn), sin marcas de tiempo (RFC 7323 TS), sin ACK diferido.

Encargo propuesto (medio, `trabajador-opus`, toca el kernel): anillos de 256-512 KB con escala de ventana ofrecida siempre; SACK (RFC 2018) con reenvío selectivo; control de congestionamiento (Reno/CUBIC simple con ventana inicial 10 MSS); medir con un `tc netem` de 50 ms y 1 % de pérdida entre el QEMU y el servidor, y con descargas de 100 MB. El beneficio para Cipó se verá sobre todo en descargas grandes y páginas de 100+ recursos con latencia real (as.com tarda 14 s con 117 recursos); en esta medición con red local, la causa de la lentitud es el número de conexiones/TLS y el RTT, no el ancho de banda, así que HTTP/2 (otro agente) rinde más que tocar el TCP para la navegación.

## Propuesta de fases (desde aquí)

| Fase | Contenido | Esfuerzo | Modelo |
| --- | --- | --- | --- |
| 2 | GitHub: bisección de la regla que anula `visuallyHidden` (hojas no módulo) y revisión de `<details>`/`<dialog>` | pequeño-medio | Sonnet |
| 2 | ~~Memoria de imágenes y de la maquetación~~ **hecho (D681)**; queda: arena de maquetación que se vacía en cada una, perfil del montón de QuickJS | medio | Opus |
| 2 | Rendimiento de CSS grande: índice hash de variables y de reglas (pronto 4,9 s en GitHub) | medio | Opus |
| 3 | ~~Decodificador WebP (lossy VP8 + lossless VP8L + alfa)~~ **hecho (D681)** | grande | Opus |
| 3 | Módulos ES (`<script type=module>`, `import`), Shadow DOM y Web Components reales, Worker: YouTube, Reddit, OSM | grande | Opus |
| 3 | `Range`/`Selection` reales, `FileReader`, streams, `crypto.subtle`, `XMLSerializer` | medio | Sonnet |
| aparte | HTTP/2 (rama `v8.5.9.3-cipo-http2`, otro agente); TCP del kernel (ver arriba) | grande / medio | Opus |

## Fase 2: motor CSS (2026-12-20, rama `v8.5.9.3-cipo-css`, D680, h678)

**Causa de GitHub, hallada.** El índice de reglas (baldes por id, clase o etiqueta del compuesto de la derecha)
era una tabla hash **fija de 4096 entradas**. GitHub trae **6963 claves distintas**: la tabla se llenaba y las
reglas de las hojas que llegaban después **no se indexaban** (se perdían sin aviso), entre ellas
`.visuallyHidden__TIbnmb{position:absolute...}`. Con solo las hojas `*.module.css` había menos clases y cabían:
por eso la bisección por hojas no encontraba una regla culpable (era la suma). Con la tabla llena, además,
cada búsqueda de una clase ausente recorría las 4096 entradas. Ahora la tabla crece.

Arreglos (cada uno en `tests/h678_cipo_motor_css.py`, sin red):

1. Índice que crece; reglas de solo atributo al balde `[nombre`, `:root` al de `html`; las que no casan nunca
   (`:hover`, `::placeholder`) fuera del índice; hasta 48 clases por elemento (eran 12; Tailwind pone 20 o más).
2. Clases con escapes (`.md\:flex`, `.w-1\/2`, `.\31 0`): se guardaban con la barra y no casaban nunca.
3. Variables CSS: tabla hash por nodo con la ganadora de la cascada, que se vacía en cada cascada (antes,
   lista enlazada que no se vaciaba: crecía y, al quitar por JS la clase que definía una variable, quedaba el
   valor viejo).
4. `<details>` cerrado ya no enseña su texto suelto; un clic en `<summary>` lo abre (evento `toggle`).
5. `<dialog>`: `show`, `showModal` (fijo y centrado), `close` con `returnValue` y `close`, Escape.

**Medidas** (KVM, 1 GB, la misma imagen y el mismo kernel; «antes» = el Cipó de main con solo las líneas de
tiempo añadidas; tres corridas de cada uno, red real). «Cascada» = primera lectura de hojas más cascada
completa (dos pasadas por el árbol), del serie; «pronto» incluye la red y el JavaScript.

| Web | Cascada antes | Cascada después | Pronto antes (ms) | Pronto después (ms) | Recursos antes / después (ms) | Maqueta |
| --- | --- | --- | --- | --- | --- | --- |
| GitHub (2497 nodos, 15 058 reglas) | 210, 210, 310 ms | 120, 110, 140 ms | 3740, 4290, 3800 | 3590, 3560, 3700 | ~4300-4830 / ~4180-4280 | rota -> bien (captura `HCIPO-REAL-github.png`) |
| El País (3618 nodos, 1455 reglas) | 30, 10, 20 ms | 20, 10, 20 ms | 1220, 760, 830 | 790, 680, 820 | 11100-12860 / 8310-9890 (red) | igual (1473 líneas) |
| MDN (4104 nodos, 961 reglas) | 10 ms | 10 ms | 1930-2450 | 1880-2480 | 2600-3120 / 2530-3170 | igual (1017 líneas) |
| GitHub sin red (HTML y 31 hojas guardados) | 270-340 ms | 130-180 ms | 3320-4140 | 1880-2490 | | rota -> bien |

En GitHub la cascada después casa **todas** las reglas (antes se perdían las de las últimas hojas) y aun así
tarda la mitad: 1,3 millones de candidatas, 22 000 reglas que casan, 6761 `var()` resueltas con una media de
23 antepasados cada una. El `pronto` de GitHub ya no lo marca el CSS (unos 250 ms de maquetación en total)
sino la red y el JavaScript. La memoria de GitHub sube de ~72 a ~87 MB: son los estilos y variables que antes
no se aplicaban. El País y MDN no cambian (sus hojas caben de sobra en el índice antiguo): su tiempo es red.

**Queda** (para otra fase):

- 404 reglas universales en GitHub (`:where(.a,.b)`, `:is(...)`, `*`): indexarlas en varios baldes con marca de
  «ya vista» por elemento; hoy cuestan ~1/3 de las candidatas.
- `:has()` agota su presupuesto (200 000 nodos visitados por pasada) en GitHub: lo que quede después deja de
  casar. Hace falta una caché por elemento o invalidación por subárbol.
- Las hojas se releen enteras al cambiar el ancho de la ventana (90-290 ms en GitHub); se podría guardar el
  análisis y releer solo las reglas de `@media`.
- `<summary>` sin el triángulo de apertura (`::marker`), y el resto de la página sigue activa detrás de un
  `<dialog>` modal (sin `inert` ni `::backdrop`).
- Sin JavaScript (Cipó con JS apagado) el clic en `<summary>` no abre el `<details>`.

