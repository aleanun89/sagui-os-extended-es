<!-- categoria: Juegos y aplicaciones; orden: 54; titulo: Multimedia -->
# Multimedia: música, vídeo, grabación, conversión y cámara

SaguiOS trae varios programas para oír música, ver vídeo, grabar sonido y usar una cámara web. Están en el menú **Inicio**
según su tipo.

| Programa | Dónde está | Para qué |
|----------|-----------|----------|
| **Música** | Accesorios | Reproduce WAV, MP3, FLAC y MIDI. |
| **MIDI** | Accesorios | Reproduce archivos MIDI, con la vista de los 16 canales. |
| **Sintonía** | Multimedia | Reproductor con ecualizador y lista de reproducción. |
| **Reproductor de vídeo** | Gráficos | Reproduce vídeo y audio. |
| **Grabadora de sonido** | Multimedia | Graba el micrófono y lo guarda en WAV. |
| **Conversor de audio** | Multimedia | Convierte entre WAV, MP3 y FLAC. |
| **Cámara** | Gráficos | Vista de la cámara web y fotos. |

## Música

```sh
musica cancion.mp3          # abre el archivo
musica carpeta              # abre una carpeta entera como lista
```

- Formatos: WAV (PCM e IMA ADPCM), MP3, FLAC y MIDI. El Ogg Vorbis todavía no está.
- **Espacio**: reproducir o pausa. **Flechas izquierda y derecha**: 5 segundos atrás o adelante. **N** y **P**: siguiente
  y anterior. **S**: parar. **+** y **-**: volumen. **Ctrl+O**: abrir. **Intro**: tocar la pista elegida.
- Muestra el formato, la frecuencia, los canales y el título, artista y álbum de las etiquetas.
- Un clic o arrastrar sobre la barra de progreso salta a ese punto.

## MIDI

Toca archivos `.mid`, `.midi`, `.kar` y `.rmi` sintetizándolos en el propio equipo.

- Muestra el título y el autor del archivo, y la letra de los `.kar`, sílaba a sílaba.
- La vista de **16 canales** enseña el instrumento de cada uno, un teclado de 88 notas que se enciende con lo que suena y un
  medidor de actividad.
- Las teclas son las de Música (espacio, flechas, N y P).

## Sintonía

Reproductor con aspecto de los clásicos de escritorio, con visualizador (espectro u osciloscopio; un clic cambia el modo),
barra de posición, volumen, balance y botones de anterior, reproducir, pausa, parar, siguiente y abrir. Además: aleatorio,
repetir, ecualizador de 5 bandas con preajustes, lista y modo mini.

- Puedes abrirlo con archivos, carpetas, listas `.m3u` y `.pls`, o una emisora de internet (`http://`).
- En la lista se añaden, quitan, ordenan y buscan pistas, y la lista se puede guardar.

## Reproductor de vídeo

Reproduce MJPEG dentro de AVI, MPEG-1 en MPEG-PS y MP4 con H.264 (perfiles Baseline y Main) y audio AAC-LC.

- Barra de menús con **Archivo**, **Ver**, **Reproducir** y **Ayuda**. El vídeo conserva su proporción.
- Panel de controles abajo: barra de posición arrastrable, anterior, parar, reproducir o pausa, siguiente, silencio, volumen
  y pantalla completa.
- **Ctrl+L** muestra u oculta la lista. Al terminar una pista, pasa sola a la siguiente.
- El audio puede ser MP3, FLAC, WAV, ADPCM o MIDI.

## Grabadora de sonido

Graba el micrófono a 44100 Hz, mono, 16 bits.

- Mira el medidor de nivel antes de grabar: funciona también sin grabar.
- **<** y **>** eligen la entrada (micrófono interno, externo o línea).
- Una grabación dura como máximo **120 segundos** (unos 10 MB). Se guarda como WAV con el diálogo de guardar.
- `grabadora -p` empieza con la fuente de prueba: un tono de 1 kHz, para probar sin micrófono.

## Conversor de audio

```sh
convertir-audio entrada.wav salida.mp3 --kbps 192
convertir-audio cancion.wav cancion.flac
```

- El formato de salida sale de la extensión: `.mp3`, `.flac` o `.wav`.
- Con varias entradas, la última es la carpeta de destino; el formato se pone con `--formato mp3|flac|wav`.
- Sin nombres, o con uno solo desde Archivos (**Abrir con**), abre una ventana con la lista de archivos, el formato, la
  calidad y la carpeta de destino.
- MP3: tasa de bits constante de 64 a 320 kbps.

## Cámara

Muestra la imagen de la cámara web (integrada o enchufada por USB).

- **Foto** guarda la imagen en PNG; con cámaras que dan MJPEG, también en JPEG.
- **<** y **>** cambian el tamaño y el formato. Si la cámara tiene brillo y contraste, la ventana los ofrece.
- `camara --info` muestra en el Terminal la cámara, sus modos y su estado.
- `camara --foto archivo.png` guarda una foto sin abrir la ventana.
- Sin cámara, la ventana lo dice y ofrece la fuente de prueba (`camara -p`).

## Límites

- El vídeo de MP4 solo se reproduce con los perfiles H.264 Baseline y Main y el audio AAC-LC indicados arriba.
- Sin micrófono, la grabadora graba silencio; la fuente de prueba sirve para comprobar que la grabación funciona.

## Otras guías

- [Imágenes: Paint y visor](imagenes.md)
- [Configuración](configuracion.md)
- [Emuladores](emuladores.md)
