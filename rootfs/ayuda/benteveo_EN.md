<!-- categoria: Juegos y aplicaciones; orden: 33; titulo: Benteveo -->
# Benteveo: news reader

**Benteveo** (`/apps/bin/benteveo`, in **Start > Internet**) is a simple news reader: it downloads **RSS 2.0, RSS 1.0 (RDF) and Atom feeds** and shows them as plain text, with no ads and no HTML.
It is named after the bird *Pitangus sulphuratus* ("I see you well"), the one that announces everything at the top of its voice.

    benteveo                          opens the window
    benteveo --fuentes                lists the sources (id, unread/total, name and address)
    benteveo --anadir URL [NAME]      adds a source (if the address is a web page, it looks for its feed)
    benteveo --actualizar [ID]        downloads one source or all of them
    benteveo --articulos ID           lists the articles; benteveo --leer ID N prints one
    benteveo --marcar ID N|todos [no] marks as read (or unread, with "no")
    benteveo --importar F.opml        imports an OPML list; --exportar F.opml saves it
    benteveo --ayuda                  all the commands

## Getting started

Benteveo **ships with no sources**: you choose what you read. Press **Add source** (Ctrl+N) and type the address of a feed (`https://.../feed.xml`) or of a web page: for a page, Benteveo
looks for the feed it declares (`<link rel="alternate" type="application/rss+xml">`). You can also **import an OPML list** (File > Import OPML) exported from another reader.
Many free software projects publish a news or releases feed; look for it on their website (usually an orange RSS icon).

## The window

- **Left: the sources**, with the number of **unread** articles (a red "!" marks a source whose last download failed).
- **Top right: the articles** of the chosen source, newest first, with the date in your local time; a green square marks the **unread** ones.
- **Bottom right: the text** of the article (no HTML: paragraphs and lists are kept; scripts, styles and images are dropped), with its title, date, source and link.
- **Status bar:** what it is doing (downloading 2 of 5...), errors and the automatic update.

Choosing an article marks it as read. Downloads run in the background, so you can keep reading. The latest 100 articles of each source are kept in `/home/.config/benteveo`, so you can **read them offline**.

## Keyboard

| Key | Action |
|---|---|
| Tab | switches zone (sources, articles, text) |
| Arrows, PgUp, PgDn | move in the active list |
| Enter | opens the article in the browser (Cipó, or NetSurf if missing) |
| Space | next unread article (moves on to the next source if needed) |
| M | marks the article as read or unread |
| Ctrl+L | marks everything in the source as read |
| F5 / F6 | updates the chosen source / all of them |
| F2 / Del | renames / removes the source |
| Ctrl+N, Ctrl+O, Ctrl+S | add source, import OPML, export OPML |
| Ctrl+Q | quit |

## Automatic update

The **Automatic update** menu sets how often all the sources are updated while the window is open: never (the default), every 15 or 30 minutes, every hour or every 3 hours.
Benteveo does not stay in the background: once the window is closed, it does not connect again.

## Errors

Benteveo says what happened: **no connection**, **invalid certificate** (HTTPS certificates are verified), **404**, **access denied**, **server error**, **too many redirects**, **not an RSS or Atom feed**
or **empty response**. A source that fails keeps its saved articles.

## Details

- Date formats: RFC 822 and ISO 8601. gzip, chunked responses and redirects (up to 8) are supported; 4 MB limit per feed.
- Text is shown in Latin-1: what it lacks (curly quotes, dashes, the euro sign) is replaced by a look-alike, and emoji are skipped.
- Saved data: `fuentes`, `ajustes` and `fNN.cache` in `/home/.config/benteveo`. If `/home` is not persistent, they are lost at shutdown.
