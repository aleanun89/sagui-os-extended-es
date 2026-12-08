<!-- categoria: Juegos y aplicaciones; orden: 31; titulo: Quati -->
# Quati: page layout

**Quati** (`/apps/bin/quati`, in **Start > Accessories**) lays out flyers, brochures, posters, cards, newsletters, certificates and calendars in the
style of Microsoft Publisher, only simpler, and **exports quality PDF**: fonts are embedded, text is real text (selectable and searchable), JPEG images
are not recompressed, vectors stay vectors and sheets have exactly the size you ask for (with bleed and crop marks for the printer). Its files are
`.quati` (readable JSON text, with the images embedded or by path).

    quati                                  opens an empty document
    quati /ejemplos/quati/boletin.quati
    quati --plantilla folleto --pdf flyer.pdf --png flyer
    quati --abrir f.quati --pdf f.pdf --marcas --sangrado 30      print-ready PDF (bleed in tenths of a millimetre)
    quati --abrir f.quati --pdf f.pdf --pdfx x4|x1a [--icc profile.icc --condicion FOGRA39] [--sobreimprimir] [--preflight]
    quati --plantilla tarjetas --combinar contactos.csv --hoja --pdf cards.pdf

## The window

- **Top**: the menu, the toolbar (*Select*, *Text*, *Image*, *Shape*, *Line*, *WordArt*, *Table*...) and the text format bar (font, size, bold, italic,
  underline, colour, alignment and line spacing).
- **Left, the page panel** with a thumbnail of every page; its buttons add, duplicate, delete and reorder pages.
- **Centre, the pasteboard** with **rulers in millimetres** (drag from a ruler to pull out a **guide**), blue margins and the grid.
- **Right, the inspector** with the properties of what is selected (position, size, rotation, fill, line, columns, image fit...). With nothing
  selected it shows the page: paper (A4, A5, A3, A6, Letter, business card, square), orientation, margins, bleed, **facing pages**, master page,
  and the document title and author.

## Frames

Everything in Quati is a **frame** that you place anywhere and stack in layers. Choose the tool and **drag on the page**:

| Frame | What it is |
| --- | --- |
| **Text** | rich text: font, size, bold, italic, underline, colour, alignment (also justified), line spacing, **columns** and inner margin |
| **Image** | PNG, JPEG, GIF or BMP; **fill**, **fit** or **stretch** to the frame, with cropping |
| **Shape** | rectangle, rounded, ellipse, triangle, diamond, star or arrow, with fill and line with transparency |
| **Line** | straight, dashed or dotted, with arrowheads |
| **WordArt** | the titles with effects from Pluma (20 styles) |
| **Table** | rows and columns with a header row; **double-click** a cell to type |

With the pointer: click selects (Shift adds); dragging moves; the handles resize and the top one **rotates**; the arrow keys nudge. *Arrange* has
bring to front, send to back, **group**, align, distribute and rotate 90 degrees. **Ctrl+C**, **Ctrl+X**, **Ctrl+V**, **Ctrl+D** (duplicate), **Del**,
**Ctrl+Z** and **Ctrl+Y** (undo and redo) work as usual. Dragging a frame onto another page moves it there.

Type in a text frame with a **double-click** (or *Enter* if it is selected); **Esc** ends. The usual keys apply (arrows, Home, End, Shift to select,
**Ctrl+A/C/X/V**, **Ctrl+B/I/U**). Formatting applies to the selection and, with no selection, to what you type next; with the frame selected (not typing)
it affects all its text.

## Linked text

When the text does not fit, the frame shows a small red square with a "+". Two ways out:

- **Arrange > Continue in a new frame** creates an identical frame on the next page (and the page if needed) and sends the overflow to it.
- **Arrange > Link to another text frame**: with a frame selected, click another **empty** text frame (on this or another page) and the text
  continues there. Linked frames carry a small green ">". **Break the link** separates them.

## Guides, grid and snapping

*View > Snap to grid and guides* makes whatever you move stick to guides, margins, the centre and the page edges. Guides are pulled from the rulers,
moved by dragging and removed by dragging them out. *View > Facing pages* shows the spreads of a book (the first page alone on the right). The
"Actual size" zoom shows the sheet at 96 dots per inch.

## Paragraphs, lists, tab stops and styles

Formatting is **per paragraph** (what lies between two Enter presses): the **Format** menu and the format bar apply it to the paragraphs of the selection (or the one at the cursor), and
to all of them when the frame is selected (not typing). **Enter** copies the paragraph's format to the new one.

- **Paragraph...** (the same dialog as Pluma) and the *Paragraph* section of the inspector: alignment, line spacing, space before and after and indents (left, right and first line).
- **Bullets and numbering**: the `*` and `1.` buttons or the *Format* menu (disc, circle, square, dash, arrow; `1.`, `1)`, `a)`, `A.`, `i.`, `I.`). **Tab** demotes a level and
  **Shift+Tab** promotes (four levels); in a paragraph without a list, Tab types a tab character. Numbering carries on from one linked frame to the next and restarts if the kind changes.
- **Tab stops...**: type the position in mm and the type (`i` left, `c` center, `d` right, `p` decimal) and, for a leader, a dot, hyphen or underscore: `50c 120d.`
  With no tab stops, the jump is every 12.5 mm.
- **Named styles**: paragraph (Title, Subtitle, Body, Caption, Quote, Bullets...) and character (Emphasis, Important, Code). Pick one in the **Style** combo of the bar (or in the
  inspector). *Format > Create paragraph style from the paragraph* saves the paragraph's look under a name; *Update the paragraph style* **changes the whole document** (every paragraph
  with that style). Character styles are created, applied and updated the same way from the text. Styles travel in the `.quati` and in templates.

## Tables

Double-click a cell to type its text (**¶** is a line break; the text wraps to the width by itself and **the row grows** with it). In *Format*: **merge cells** (row, column, rows and
columns), **split cells** and **cell fill and border**. If the table is taller than its frame, the status bar and the pre-flight check warn you.

## Master pages

A **master** is a background page with what repeats: header, footer, frame, colour. *Page > Edit the master page* opens it (the panel then lists the
masters); add a text frame, type, and use *Insert > Page number* for the **automatic number**. *Back to the pages* returns. On a page the inspector
has a **Master** list to apply one (or none) to each page.

## Shapes, icons and clip art

The **Insert** menu has three entries that open the picker of SaguiOS' **shared gallery** (D538), the same one Arara uses: **Shapes...** (flowchart, UML, BPMN, network, floor plans,
electrical, org chart and mind maps), **Icons...** (Tabler, Lucide and Material Symbols) and **Clip art...** (free Openclipart illustrations, CC0). The picker has a **search box** (name, category and keywords,
in Spanish or English), the library list and a thumbnail grid with wheel and scroll bar; **double click**, **Enter** or *Insert* place it in the middle of the page and **Esc** cancels. It is a frame like any
other: move, rotate, group, resize and recolour it (fill and line in the inspector).

They are **vector**: in the PDF (print PDF too) they come out as paths with their curves, with no image at all, so they stay sharp at any size. On screen and in the PNG they are drawn at 200 dpi. In the
`.quati` file the frame is `"tipo": "galeria"` with its `"galeria": "tabler:home"` (library and element). If the gallery (`/apps/galeria`) is missing, a crossed box is shown.

## Templates

*File > New from a template* brings a **flyer**, a **brochure**, a **poster**, a **business card**, **cards (10 per sheet)**, a **newsletter**
(with a master and text linked across three pages), a **certificate**, a **calendar** and **labels (24 per sheet)**. They are ordinary documents:
change the texts, fonts and colours. There are examples in `/ejemplos/quati/`.

## Export to PDF

- **File > Export to PDF** writes a PDF with one page per document page. **Export to PDF for print** asks for the **bleed** and whether you want
  **crop marks**: the PDF sheet grows as needed and carries `TrimBox` (the cut) and `BleedBox` (with the bleed).
- **Fonts** are embedded (TrueType subsets of the fonts in `/fontes`, `/apps/fuentes` and `/home/fuentes`); **text** is real text (selectable, searchable,
  copyable); **JPEG images** go in as they are and the others at their resolution; shapes, lines and borders are vectors; title and author go in the
  metadata. **WordArt** goes in as an image with a transparent background.
- **Export the page to PNG** saves an image at 150 dots per inch.

## PDF for print (PDF/X)

**File > Export to PDF for print...** asks for the bleed, the crop marks and the **profile**; before exporting it runs the **preflight check**, which is also in **File > Check before printing**:

- **PDF/X-4** (the default): PDF 1.6 with RGB colour (declared as sRGB with its profile embedded) and transparency; JPEG images are still not recompressed.
- **PDF/X-1a**: **CMYK only** and **no transparency** (the most demanding printers). RGB colours and images are converted to CMYK; **pure black is K 100 %**, text included (the
  *Overprint black text* box overprints it); whatever has transparency (WordArt, colours with alpha) is **flattened** into a 300 ppi image.
- In both: an **embedded output ICC profile** (`OutputIntent`), XMP metadata, `Trapped /False`, a document ID, `TrimBox` and `BleedBox`, and all fonts embedded.

Quati's own profile, "Quati CMYK sencillo", is generated by the project (an approximate coated paper): **it is not FOGRA39 or SWOP**. For your printer, ask for theirs and enter it in the
*Output ICC profile* box (or `--icc profile.icc --condicion FOGRA39`): it is embedded as it is. The **preflight check** warns about images under 150 ppi, fonts that cannot be embedded, missing images,
transparency that will be flattened, objects outside the bleed or the sheet, backgrounds reaching the edge without bleed, text under 5 pt or small text in four-colour, and lines that are too thin.
There is no free PDF/X validator: the final check is the printer's (Acrobat Preflight, callas...).

In PDF/X-1a, **only the transparent area that has something underneath is flattened** (a transparency over blank paper is just a blended color, in vectors). The dialog asks for the
**total ink limit** (sum of C+M+Y+K, 300 % by default) and, with an `r`, **rich black** (K 100 % gets C60 M40 Y40). **File > Check an already written PDF...** checks the written file
(structure, `xref`, stream lengths, fonts, profile and, in PDF/X, no RGB or transparency); it also runs after exporting for print.

## Mail merge

Write fields with **double braces** in any text, table or WordArt: `{{nombre}}`, `{{correo}}`. *File > Mail merge...* asks for the data: a **CSV**
(comma, semicolon or tab, with quotes, UTF-8 or Latin-1; the first row holds the field names) or a **Macaco workbook** (`.mxs`: formulas are
calculated). Two modes:

- **One copy per record**: the whole document repeats for each row (certificates, letters).
- **Several per sheet**: the sheet has several slots with the same field (cards, labels) filled in order with consecutive rows; the last sheet leaves
  the spare slots blank.

The result is **a single PDF**. A sample `contactos.csv` is in `/ejemplos/quati/`.

## Printing

*File > Print...* has no printers yet: it offers to export a PDF to print from another computer. Network printing will come later and will use Quati's PDF.

## Limits

Up to 64 pages, 120 frames per page and 96 texts; text is Latin-1 (other
alphabets cannot be typed). PNG images with transparency are blended with white.

## Portable version

Quati builds for Linux with SDL 2 (`make -f userland/portable/Makefile APPS=quati`, see `docs/apps-portables.md`).
