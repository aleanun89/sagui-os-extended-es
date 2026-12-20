<!-- categoria: Juegos y aplicaciones; orden: 33; titulo: Benteveo -->
# Benteveo: lector de noticias

**Benteveo** (`/apps/bin/benteveo`, en **Inicio > Internet**) es un lector de noticias sencillo: descarga **feeds RSS 2.0, RSS 1.0 (RDF) y Atom** y te los enseña como texto, sin
anuncios ni HTML. Se llama como el pájaro *Pitangus sulphuratus* («bien te veo»), el que lo anuncia todo a gritos.

    benteveo                          abre la ventana
    benteveo --fuentes                lista las fuentes (id, sin leer/total, nombre y dirección)
    benteveo --anadir URL [NOMBRE]    añade una fuente (si la dirección es una página web, busca su feed)
    benteveo --actualizar [ID]        descarga una fuente o todas
    benteveo --articulos ID           lista los artículos; benteveo --leer ID N escribe uno
    benteveo --marcar ID N|todos [no] marca como leído (o sin leer, con «no»)
    benteveo --importar F.opml        importa una lista OPML; --exportar F.opml la guarda
    benteveo --ayuda                  todas las órdenes

## Empezar

Benteveo **no trae ninguna fuente**: tú eliges qué lees. Pulsa **Añadir fuente** (Ctrl+N) y escribe la dirección de un feed (`https://.../feed.xml`) o la de una página web: si es una página,
Benteveo busca el enlace al feed que declara (`<link rel="alternate" type="application/rss+xml">`). También puedes **importar una lista OPML** (Archivo > Importar OPML) que hayas exportado de otro lector.
Muchos proyectos de software libre publican un feed de noticias o de versiones; búscalo en su web (suele haber un icono naranja de RSS) y prueba con él.

## La ventana

- **Izquierda: las fuentes**, con el número de artículos **sin leer** (un «!» rojo marca una fuente cuya última descarga falló).
- **Arriba a la derecha: los artículos** de la fuente elegida, los más recientes primero, con la fecha en tu hora local; un cuadrito verde marca los **sin leer**.
- **Abajo a la derecha: el texto** del artículo (sin HTML: los párrafos y las listas se conservan; se descartan scripts, estilos e imágenes), con su título, fecha, fuente y enlace.
- **Barra de estado:** lo que está haciendo (descargando 2 de 5...), los errores y la actualización automática.

Elegir un artículo lo marca como leído. Las descargas van en segundo plano: puedes seguir leyendo mientras tanto. Los últimos 100 artículos de cada fuente se guardan en
`/home/.config/benteveo`, así que **se pueden leer sin conexión**.

## Teclado

| Tecla | Acción |
|---|---|
| Tab | cambia de zona (fuentes, artículos, texto) |
| Flechas, RePág, AvPág | se mueve por la lista de la zona activa |
| Intro | abre el artículo en el navegador (Cipó, o NetSurf si no está) |
| Espacio | siguiente artículo sin leer (pasa a la siguiente fuente si hace falta) |
| M | marca el artículo como leído o sin leer |
| Ctrl+L | marca todo leído en la fuente |
| F5 / F6 | actualiza la fuente elegida / todas |
| F2 / Supr | renombra / quita la fuente |
| Ctrl+N, Ctrl+O, Ctrl+S | añadir fuente, importar OPML, exportar OPML |
| Ctrl+Q | salir |

## Actualización automática

En el menú **Actualización automática** se elige cada cuánto se actualizan todas las fuentes mientras la ventana está abierta: nunca (lo de serie), 15 o 30 minutos, cada hora o cada 3 horas.
Benteveo no se queda en segundo plano: al cerrar la ventana, no vuelve a conectar.

## Errores

Benteveo dice qué pasó: **sin conexión**, **certificado no válido** (en HTTPS se verifican los certificados), **404** (la dirección ya no existe), **acceso denegado**, **error del servidor**,
**demasiadas redirecciones**, **no es un feed RSS ni Atom** o **respuesta vacía**. Una fuente que falla conserva sus artículos guardados.

## Detalles

- Formatos de fecha: RFC 822 (`Tue, 10 Jun 2025 04:00:00 +0200`) e ISO 8601 (`2025-06-10T04:00:00Z`).
- Admite respuestas comprimidas con gzip, por trozos y con redirecciones (hasta 8); tope de 4 MB por feed.
- Los textos se muestran en Latin-1: lo que no existe en él (comillas curvas, rayas, el signo del euro) se cambia por un parecido y los emoticonos se omiten.
- Lo guardado: `fuentes`, `ajustes` y `fNN.cache` en `/home/.config/benteveo`. Con un `/home` que no persiste, se pierden al apagar.
