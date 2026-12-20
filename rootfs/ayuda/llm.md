# IA local: `llm`

`llm` ejecuta **modelos de lenguaje en este equipo**, sin red ni servidores: el motor es
propio de SaguiOS y lee modelos GGUF. Sabe ejecutar **LFM3 1.7B** de Liquid AI
(Q4_K_M, ~1 GB) y, para equipos lentos, dos más pequeños: **Qwen3.5 0.8B** (Q4_0, 563 MB, con
herramientas) y **Gemma 3 270M** (Q8_0, 292 MB, el más rápido; solo texto). Con contexto largo,
**Gemma 4 E2B** (Q4_K_S, 3 GB en el disco): hasta **40k** de contexto, solo texto y sin herramientas aún.

## Qué hace falta

- **Más de 1,5 GB de memoria.** Con menos, `llm` lo dice y no carga nada.
- **Un modelo** (`.gguf`) en `/home/compartido/modelos` o en `~/modelos`. Los modelos nunca
  vienen con el sistema ni se guardan dentro de él: se bajan en Configuración > IA o se copian
  ahí desde un pendrive.

Cuando las dos cosas se cumplen, el escritorio muestra el logo **IA Powered** abajo a la izquierda.

## Uso

    llm                          chat con el modelo (/nuevo empieza otra conversación, /salir sale)
    llm -p "¿Qué es un sagui?"   una sola pregunta
    llm --info                   el modelo, su cuantización y cuánta memoria necesita
    llm --modelos                los modelos que hay (* = el activo)
    llm --activar FICHERO.gguf   el que se usa sin -m
    llm -m FICHERO.gguf ...      otro modelo solo esta vez

## Bajar modelos

En **Configuración > IA > IA local: modelos** está la lista de modelos que se pueden bajar
(LFM3 1.7B y LFM3-VL 2B en Q4_K_M, Q4_0 y Q8_0, el proyector de imágenes del VL, Qwen3.5 0.8B y
Gemma 3 270M y Gemma 4 E2B): elige uno y
pulsa **Descargar**; la barra enseña el avance. **Usar este modelo** lo deja como el activo. Lo
mismo en el terminal:

    ia descargar                     la lista (y lo que ya está bajado o a medias)
    ia descargar lfm3-1.7b-q4km      baja ese modelo a /home/compartido/modelos
    ia descargar lfm3-vl-2b-q4km --activar   el VL con su proyector, y lo deja activo

La descarga va por HTTPS desde Hugging Face, comprueba antes que haya sitio en el disco y al
final la **suma SHA-256** (si no coincide, borra lo bajado). Si se corta (o la cancelas), lo bajado
se queda en `NOMBRE.gguf.parte` y la próxima vez **sigue desde ahí**. Los Q8_0 aún no caben en la
memoria de `llm` (hará falta otra fase). La lista está en `/etc/ia/modelos.lista`.

**Licencias.** LFM3 usa la LFM Open License; Qwen3.5 y Gemma 4, la Apache-2.0. **Gemma 3** usa los *Gemma Terms
of Use* de Google, que no son una licencia libre: antes de bajarlo, Configuración enseña el aviso con
el enlace (https://ai.google.dev/gemma/terms) y hay que pulsar **Descargar** otra vez para aceptarlos;
en el terminal, `ia descargar gemma-3-270m-it-q8_0 --acepto-licencia`. Ningún modelo viene con SaguiOS.

## Imágenes (modelos VL)

Con un modelo **LFM3-VL** y su proyector (`mmproj-...gguf`, en la misma carpeta) `llm` ve imágenes:

    llm -m /home/compartido/modelos/LFM3-VL-2B-Q4_K_M.gguf --imagen foto.png -p "¿Qué hay en la foto?"

Lee PNG, JPEG, BMP, GIF y PPM. La imagen se reduce a unos 384x384 (144 vectores; `--imagen-max N`
cambia cuántos, hasta 1024, que es más lento): en un equipo antiguo tarda de unos segundos a un
par de minutos. El servidor (`llm --servidor`) también acepta imágenes en los mensajes.

## Contexto

El contexto es cuánto texto recuerda el modelo (pregunta, respuestas y lo anterior):

    llm --contexto 24k

- Con un procesador con **SSSE3** (casi todos desde 2006-2011): de **12k** (de serie) a **48k**.
- **Sin SSSE3** (Core Duo, Pentium 4, Athlon 64): de **4k** (de serie) a **48k**; se recomienda
  4k-8k y modelos Q4_0, porque leer mucho texto será lento.

Más contexto necesita más memoria (`llm --info` lo calcula: con LFM3 1.7B, 1,1 GB a 12k y
1,3 GB a 48k) y tarda más en leer textos largos.

**Gemma 4 E2B** mide 3 GB, más de lo que cabe en la memoria de un programa (~1,4 GB): `llm` deja en el
disco la tabla de embeddings por capa (1,6 GB; lee una fila por token) y, si hace falta, algunas matrices, y
se pide así:

    llm -m /home/compartido/modelos/gemma-4-E2B-it-Q4_K_S.gguf --contexto 40k

El fichero pasa de 2 GB: está probado en FAT32 (pendrives y discos de Windows). Se recomiendan **3 GB de RAM o más**: lo que se
lee del disco se queda en la caché del sistema.

## Otras opciones

    --pensar              deja que el modelo razone antes de contestar (más lento)
    --sistema TEXTO       instrucciones para toda la conversación
    -n N                  como mucho N tokens de respuesta (512 de serie)
    --temp T --top-k K --top-p P --repeticion R --semilla S
    --hilos N             varios hilos (sirve con la imagen SMP y varios núcleos)
    --crudo               sin plantilla de chat: continúa el texto de -p

Al terminar, `llm` dice cuántos tokens por segundo ha leído y generado.

## Para los demás programas

    llm --servidor

deja el modelo cargado y lo ofrece como un servidor compatible con OpenAI en
`http://127.0.0.1:8080/v1` (solo para este equipo). En Configuración > IA, elige el proveedor
**llama.cpp**: `ia`, el chat con ventana y los asistentes de Pluma, Macaco y Correo lo usarán,
**también con sus herramientas** (leer ficheros, buscar, proponer cambios...: el modelo pide la
herramienta y el asistente la ejecuta, con tu permiso como siempre).

## Velocidad

`llm --info` mide la CPU y estima cuántos tokens por segundo dará y cuánto tardará en leer el
contexto elegido. Con varios núcleos (la imagen SMP) usa uno por núcleo (`--hilos N` lo cambia).

## Para no anunciarlo

    servicio desactivar llm
