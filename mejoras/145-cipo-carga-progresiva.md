# 145 - Cipó: carga progresiva (ver la página antes de que baje todo)

- **Estado:** en curso (historias 6, 8, 9 y 10 hechas en la rama `v8.5.8-cipo-carga`, D522)
- **Prioridad:** alta
- **Alta:** 2026-11-28

## Problema / motivación

En Firefox la página se empieza a ver mientras todavía llega el resto: el texto se pinta en cuanto
hay HTML y estilos suficientes, las imágenes ocupan su hueco y aparecen cuando bajan, y lo que está en
pantalla se descarga antes que lo de abajo. En el Cipó, según el código, la primera pintura espera a los
recursos que bloquean la maquetación y las imágenes se bajan y se pintan después, una a una en el bucle
de eventos, sin prioridad por lo visible ni carga diferida.

**Lo que hace hoy el Cipó (según el código leído, rama `v8.5.8-cipo-carga`):**

- `userland/programas/cipo.c`, `carregar()`: la página se baja entera (`baixar`) antes de maquetarla.
  La primera pintura se programa (`pintura_pendente = true`, línea ~1099) y se hace en un búfer aparte;
  la ventana solo cambia cuando la página entera está lista (D441). El texto, por tanto, espera a
  que estén los recursos que bloquean la maquetación (CSS y scripts, que se bajan en serie).
- Después, `processar_recurso()` baja **una imagen por vuelta** del bucle de eventos con
  `motor_imagens(motor, 1)`, y rehace la maquetación y repinta como mucho cada 80 ms (`REPINTA_MS`, D441).
  Cuando termina, `desenhar_pagina()` muestra el resultado final. El rótulo es solo «Cargando recursos de la página...»,
  sin contar cuántos faltan.
- Descargas en paralelo (D373, `pf_lote`/`pf_trabalhador`): hilos que bajan **solo imágenes y fuentes web**
  por adelantado; el valor por defecto es 4 (`conf.hilos`, línea ~3988) y con 1 todo va en serie.
  El orden es el de `motor_urls_pendentes()`: fuentes web, luego fondos CSS (`prio = 1`), luego fotos
  (`prio = 0`), y dentro de cada grupo, el orden del documento. No se mira si la imagen está en pantalla.
- Decodificación: `imagem_decodificar` / `web_imagem_decodificar` decodifican la imagen **entera de una vez**
  (en el hilo principal). Límites: 4 MB por archivo (`IMG_MAX_BYTES`) y 800 x 600 píxeles escalados
  (`IMG_MAX_PIXELS`). No consta decodificación por pasadas: la imagen aparece cuando está completa.
- `loading="lazy"`: no aparece en `cipo.c` ni en `motor.c`. Todas las imágenes se bajan.
- Tamaño de las imágenes: `motor.c` (línea ~4162) usa los atributos `width` y `height` del HTML como
  dato para reservar el hueco antes de que llegue la imagen. Sin ellos, la maquetación se rehace al llegar.
- `docs/cipo.md` y `docs/decisoes.md` (D373, D441, D487, D489) recogen el mismo estado. En
  `docs/cipo-compatibilidad.md` ya está anotado el caso de as.com: la foto de apertura grande llega
  tarde, la zona queda en blanco y no se bajan primero las imágenes visibles.
- Nota: `docs/traspaso-cipo-ui.md` dice «hilos por defecto = 1», pero el código y D373 dicen 4.
  El 1 es solo el valor de `--hilos` en la línea de órdenes. El traspaso está desfasado.

**Cómo lo hace Firefox (resumen; fuentes al final):**

- El parser especulativo descubre imágenes, CSS y scripts mientras analiza el HTML y los pide en paralelo
  (Mozilla Hacks). Un script síncrono para el parseo; el CSS bloquea el pintado pero no el parseo.
- Las imágenes son recursos no bloqueantes: no detienen la maquetación del texto.
- `loading="lazy"` difiere la carga hasta acercarse al viewport; en Gecko se añadió en Firefox 75 (bug 1542784).
  Las imágenes lazy llevan prioridad de red baja (bug 1926871). El LCP (imagen de apertura) no debe ser lazy.
- `width`/`height` del HTML se usan para calcular la proporción y reservar el hueco (MDN, web.dev).
- Las JPEG progresivas se pintan por pasadas: se ve la imagen borrosa y se afina al llegar más datos
  (bug 1588310; Jake Archibald). Con `decoding="async"` (MDN) el navegador puede decodificar después de
  pintar el resto de la página, para que el repintado no espera a la decodificación.

## Historias de usuario

Ordenadas por lo que más se nota al usar el navegador.

1. **Ver el texto antes que las imágenes**
   Como usuario de Cipó, quiero que el texto de la página aparezca en cuanto está el HTML y los estilos,
   para leer mientras bajan las fotos.
   - [ ] Con las imágenes retenidas 3 s en el servidor de la prueba, el primer texto legible aparece
         antes de 1 s desde el primer byte del HTML (medido en el registro del serie o en una captura).
   - [ ] La captura de la primera pintura (sin imágenes) ya contiene los titulares y párrafos.
   - [ ] Test `tests/hNNN_cipo_carga.py` (nuevo) que compara el instante de la primera pintura con el de la última imagen.

2. **Que la página no salte al llegar las imágenes**
   Como usuario de Cipó, quiero que cada imagen ocupe su sitio desde el principio, para no perder la lectura
   cuando llega.
   - [ ] Con `width` y `height` en el `<img>`, la posición vertical (y) del texto que sigue a la imagen no cambia
         entre la captura de antes y la de después de bajar la imagen (tolerancia 0 px).
   - [ ] Sin atributos, el hueco se toma de la proporción de la imagen en cuanto se conoce, y el salto se cuenta en el registro (`est_layouts`).
   - [ ] Test: página con tres imágenes con y sin atributos; comprobar las coordenadas en la captura.

3. **Que lo que se ve baje antes que lo de fuera de pantalla**
   Como usuario de Cipó, quiero que las imágenes visibles en la ventana se bajen primero, para que lo que miro
   esté listo antes que el pie de la página.
   - [ ] Con 12 imágenes (una visible en la primera pantalla y el resto debajo), la visible se completa antes
         que cualquiera de las de abajo (orden de «baixando URL» en el registro).
   - [ ] Las imágenes fuera del área visible se piden después de las visibles (no antes), aunque estén antes en el HTML.
   - [ ] Test: `tests/hNNN_cipo_carga.py` mira el orden de las líneas `cipo: baixando URL` del serie.

4. **Que las imágenes de fuera de pantalla no frenen lo visible**
   Como usuario de Cipó, quiero que las imágenes marcadas con `loading="lazy"` no se bajen hasta que me acerco,
   para no esperar datos que no voy a ver.
   - [ ] Con `loading="lazy"` en 30 imágenes, solo se bajan las que caen dentro de la ventana más un margen fijo
         (por ejemplo, una pantalla) al cargar la página.
   - [ ] Al desplazarse, las que entran en ese margen se bajan; las demás no.
   - [ ] Test: contar las peticiones HTTP de las imágenes en el servidor de la prueba antes y después de desplazarse.

5. **Ver la imagen a medias mientras baja**
   Como usuario de Cipó, quiero ver una versión borrosa o parcial de una foto mientras baja, en vez de un hueco
   vacío, para saber qué es y cuánto falta.
   - [ ] Con una JPEG progresiva (o PNG entrelazado) servida por partes, se pinta una vista previa antes de tener
         los datos completos.
   - [ ] Una imagen no progresiva sigue mostrando el hueco (con el color de fondo) hasta completarse, sin errores.
   - [ ] Test: servidor de la prueba que corta la imagen a la mitad; captura con la mitad superior visible.

6. **Poder desplazar y hacer clic mientras carga** (hecha, D522)
   Como usuario de Cipó, quiero poder desplazarme, usar las pestañas y pulsar enlaces mientras bajan imágenes,
   para no esperar a que termine la carga.
   - [x] Con una imagen que tarda 20 s en bajar, Av Pág desplaza la página en 0,08 s (medido desde la prueba; en
         QEMU el tiempo incluye el envío de la tecla por el monitor) y la carga sigue.
   - [x] Otra navegación abandona la anterior sin esperarla (1,2 s con una página de 25 s en curso).
   - [x] Test: `tests/h522_cipo_red.py`.

7. **Saber cuánto falta**
   Como usuario de Cipó, quiero que la barra de estado diga «Cargando imagen 5 de 12», para saber si la carga
   avanza o se ha atascado.
   - [ ] La barra muestra el número y el total de recursos pendientes y se actualiza al bajar cada uno.
   - [ ] Test: la captura de la barra en mitad de carga contiene el contador.

8. **Decodificar sin bloquear la ventana** (hecha en parte, D522)
   Como usuario de Cipó, quiero que decodificar una imagen grande no congele la ventana, para seguir usando el
   navegador aunque la foto pese mucho.
   - [x] Los hilos hijos decodifican PNG, JPEG, GIF y BMP; la interfaz solo coloca los píxeles. SVG y fuentes siguen
         en el hilo principal (las trata el motor).
   - [x] Los tiempos quedan en el registro (`cipo: imagen decodificada en el hilo N en M ms`).
   - [ ] Medir con una imagen de 4 MB que la ventana responde en menos de 100 ms (en un solo núcleo, depende del
         reparto del planificador).

9. **Panel Red de desarrollo** (hecha, D522)
   Como quien hace o depura páginas, quiero ver qué pide la página y cuánto tarda cada cosa, como en la pestaña
   «Red» de Firefox o Chrome, para saber por qué carga despacio.
   - [x] F12 (o Ctrl+Mayús+E, o el menú «≡») abre un panel a la derecha; la página se maqueta con el ancho que
         queda, sin recargar; se cierra igual.
   - [x] Una fila por petición: estado HTTP, tipo (documento, CSS, JS, imagen, fuente, fetch, icono), archivo,
         tamaño o «caché», el hilo que la bajó y una cascada de tiempos; al pulsar una fila, la dirección entera,
         el inicio y la duración.
   - [x] Se actualiza solo mientras carga.
   - [x] Test: `tests/h522_cipo_red.py` (y la captura `docs/capturas/H522-cipo-red.png`).

10. **La interfaz no espera a la red (modelo de hilos)** (hecha, D522)
    Como usuario de Cipó, quiero que la ventana responda siempre, también mientras llega el documento, para poder
    cancelar, cambiar de pestaña o cerrar sin esperar.
    - [x] Hilo principal = interfaz; por pestaña, un gestor con su hilo que lanza hijos en paralelo (hasta
          `hilos_efectivos()`), recogidos con `thread_join`; mensajes por la cola del gestor.
    - [x] El documento lo baja un hilo; la página vieja sigue a la vista y responde (F12 durante un documento de 4 s).
    - [x] Las hojas de estilo se piden en cuanto llega el documento (como el analizador especulativo de Firefox).
    - [x] Cancelar no espera a nadie; los hilos abandonados acaban solos (plazo de lectura de 30 s).
    - [x] HTTPS en paralelo: la libtls es reentrante (sin `tls_trava`); `tests/h59_tls.py cipo_paralelo`.

## Notas

**Lo difícil en SaguiOS:**

- El kernel corre en **un solo núcleo** (modelo maestro/esclavo, D164). Los hilos de descarga solo bajan bytes;
  el análisis, la maquetación, la decodificación y el pintado siguen en el hilo principal. Por eso la
  decodificación por trozos es la parte más cara: en un solo núcleo no se gana en paralelo, solo se gana en que la ventana responda.
- **32 bits** y memoria limitada: equipos de 128-256 MB ya bajan el número de hilos (`hilos_efectivos`). La
  caché de imágenes y el búfer de la página compiten con el resto del sistema. El límite de 800 x 600 se mantiene.
- **TLS no es reentrante**: las conexiones HTTPS se serializan (`tls_trava`). Las imágenes por HTTPS van de una en una
  aunque haya varios hilos. Las cifras de D373 (1 → 7800 ms, 4 → 2080 ms, 12 → 870 ms) son de QEMU y no
  dicen qué protocolo se usó. Conviene medir por HTTP y por HTTPS por separado.
- **CSS y JS en serie**: son lo que más retrasa el primer texto. Pasarlos al paralelo es un trabajo aparte (ya en
  el apartado «Pendiente» de `docs/cipo.md`) y tiene riesgo: el orden de los scripts debe respetarse.
- **Progresivo**: el decodificador de `libsagui` (`imagem.c`) entiende PNG entrelazado (Adam7) y GIF entrelazado,
  pero no se ha comprobado que decodifique JPEG progresivo por pasadas. Antes de la historia 5, medirlo.
- **Pruebas**: el QEMU en TCG no mide bien el tiempo real; para tiempos, como en D373, usar un servidor con retardo
  fijo y comparar medidas relativas. Lanzar cada prueba sola (AGENTS.md: batería con cuidado).

**Orden recomendado:**

1. Historia 1 (texto primero): es la de mayor efecto y no cambia el formato de las imágenes.
2. Historia 2 (hueco reservado) y 3 (visibles primero): cambian solo el orden de descarga y la maquetación.
3. Historia 6 (responder mientras carga) y 7 (contador): sencillas, y permiten medir lo anterior.
4. Historia 4 (`loading="lazy"`): depende de conocer la ventana al maquetar; ya hay `IntersectionObserver` en el preludio de JS (D488), pero solo avisa una vez.
5. Historias 5 y 8 (progresivo y decodificación por trozos): las más difíciles; primero comprobar qué decodifica `libsagui`.

## Fuentes

- Mozilla Hacks, «Building the DOM faster: speculative parsing, async, defer and preload»: https://hacks.mozilla.org/?p=31239
- MDN, `<img>` y el atributo `loading`: https://developer.mozilla.org/en-US/docs/Web/HTML/Reference/Elements/img#loading
- web.dev, «Browser-level image lazy loading for the web»: https://web.dev/articles/lazy-loading-images
- Bugzilla 1542784, soporte de `loading="lazy"` en Gecko (Firefox 75): https://bugzilla.mozilla.org/show_bug.cgi?id=1542784
- Bugzilla 1926871, prioridad de red de las imágenes lazy en Firefox: https://bugzilla.mozilla.org/show_bug.cgi?id=1926871
- Bugzilla 1588310, render progresivo de JPEG incompletos: https://bugzilla.mozilla.org/show_bug.cgi?id=1588310
- Jake Archibald, «The present and potential future of progressive image rendering» (2025): https://jakearchibald.com/2025/present-and-future-of-progressive-image-rendering/

Notas sobre las fuentes: el artículo de Hacks es de 2017 y describe el parser de Gecko de entonces; los
enlaces de Bugzilla son informes de comportamiento, no documentación oficial. No se consultó la
documentación de Firefox Source Docs sobre la capa de imágenes y maquetación; conviene revisarla antes de fijar el diseño.
