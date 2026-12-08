<!-- categoria: Juegos y aplicaciones; orden: 30; titulo: Arara -->
# Arara: diagrams

**Arara** (`/apps/bin/arara`, in **Start > Accessories**) makes diagrams in the style of Microsoft Visio, but simpler: flowcharts,
networks, organization charts and sketches made of shapes joined by connectors. Its files are `.arara` (readable JSON text); you
can export a diagram to **PNG**, **SVG** and **PDF**.

    arara                       opens an empty diagram
    arara /ejemplos/arara/flujo.arara
    arara --abrir f.arara --png f.png --svg f.svg --pdf f.pdf     converts without opening the window

## The screen

- **Left, the palette**: four palettes chosen from the list at the top. *Basic* (rectangle, rounded rectangle, ellipse, diamond,
  triangle and text), *Flowchart* (start or end, process, decision, input or output, document and database), *Network* (PC, server,
  router, cloud and printer) and *Org chart* (person box).
- **Centre, the canvas**, with the **page** tabs above it and the grid behind.
- **Right, the inspector**: the properties of the selection (text, position, size, fill, line and width; for connectors, the type and
  the arrows). With nothing selected it shows the page properties.
- **Bottom, the status bar**: zoom, page, how many things are selected and a hint.

## Drawing

1. **Drag a shape** from the palette to the canvas, or click it and then click where you want it. With snap to grid on it lands aligned.
2. **Double-click** a shape to type inside it. *Enter* starts a new line; *Esc* or a click outside finishes.
3. Pick the **Straight** or **Elbow** tool and drag from one shape to another: the connector glues to the nearest connection point
   (top, right, bottom or left). The connection points are shown with those tools. *Esc* goes back to the pointer.
   **When you move a shape, its connectors follow it.** The *Connector* menu sets the arrows of new connectors.

## Selecting and editing

| Action | How |
| --- | --- |
| Select a shape or a connector | click; **Shift**+click adds or removes |
| Select several | drag a rectangle over empty space, or **Ctrl+A** |
| Move | drag (with snap to grid) or use the arrow keys |
| Resize | drag the handles of the selection box |
| Fill colour, line colour, width | in the inspector (the colour picker has transparency) |
| Delete | **Del** (connectors of a deleted shape stay loose where they were) |
| Copy, cut, paste, duplicate | **Ctrl+C**, **Ctrl+X**, **Ctrl+V**, **Ctrl+D** |
| Undo and redo | **Ctrl+Z**, **Ctrl+Y** (up to 60 steps) |

The **Arrange** menu has **bring to front** and **send to back**, **align** (left, centre, right, top, middle, bottom) and
**distribute** horizontally or vertically (three shapes or more).

## The shape and icon gallery

After the four classic palettes, the library selector offers the **gallery** (D538): *Basic shapes*, *Flowchart (more)*, *UML*, *BPMN*, *Network and infrastructure*, *Floor plans*,
*Electrical and electronic*, *Org chart (more)* and *Mind maps* (SaguiOS' own shapes) and, when installed, the *Tabler*, *Lucide* and *Material Symbols* icons and the Openclipart
*Illustrations*. The last entry, *Search in all galleries*, searches them all at once.

- The palette **search box** filters by name, category and keywords, in Spanish or English, ignoring case and accents.
- The mouse **wheel** scrolls the thumbnail grid; the element's name and library show below it.
- **Click** a thumbnail and then click on the canvas to place it, or **drag** it where you want it.
- A gallery shape behaves like the others: text inside (double click), connectors glued to its four connection points, fill, line, width and size in the inspector, copy, paste, align and undo.
  Icons and illustrations are vector, so they scale to any size without losing sharpness.
- *Export to SVG* writes each element as a group with its identifier and curve paths (vector); PNG and PDF as usual.
- In the `.arara` file a gallery shape is saved as `"tipo": "gal"` with `"galeria": "flujo:decision"` (library and element) plus position and size. The gallery lives in `/apps/galeria`;
  if it is missing the element shows as a crossed box and the rest of the diagram opens as usual.

## Smart connectors

The **Right-angle** connector finds a path with few corners by itself that **steers around the shapes** (it never crosses one or hugs its edge) and is recalculated when you move a shape. Where a horizontal
connector crosses a vertical one it **hops** over it with a small arc. A connector can carry a **label** (inspector, *Label*, or *Connector > Connector label*) that sits on the line and follows it; *Label position*
moves it along the path.

## Automatic arrangement and guides

With shapes selected (or all of them, if none is), the **Arrange** menu lays them out according to their connectors: a **tree** top to bottom or left to right (each shape hangs from the one that reaches it by a
connector and parents are centred over their children), a layered **flow**, top to bottom or left to right (cycles are fine) and a **circle**. Locked and hidden shapes do not move, and *Undo* puts everything back.
When you **drag** shapes, the **smart guides** (magenta lines) appear: they align with the edges and centres of the others and equalise the gaps. *Arrange > Smart guides when moving* turns them on or off.

## Layers, groups and locking

- The **Layers** menu creates layers (up to 8), renames them, deletes them, changes their order and sends the selection to the active layer; new shapes go to the active layer. In the page inspector each layer has its
  state: *Visible*, *Hidden* or *Locked*. What is in a hidden layer is not drawn, exported or selectable.
- **Ctrl+G** groups the selected shapes (selecting one shape of a group selects the whole group); *Ungroup* undoes it. In the inspector a group has its own **name, frame, fill and line** (changing the fill or the line
  recolours its shapes).
- **Ctrl+L** locks the selected shapes: they cannot be selected or moved (*Layers > Unlock everything* frees them). A *Locked* layer does the same for everything in it.

## Templates and themes

The **Templates** menu fills a new page with an example diagram to change: *Flowchart*, *Organisation chart*, *Office network*, *Office floor plan* (on two layers), *Mind map*, *Timeline* and *Simple Gantt*
(one row per task with its bar following the dates; *Gantt from a list* asks for the tasks as `name;YYYY-MM-DD;YYYY-MM-DD` separated by `|`).
The **Theme** menu recolours the whole diagram at once: *Classic*, *Ocean*, *Forest*, *Sunset*, *Monochrome*, *Dark* and *System colour* (taken from the accent colour). *Undo* brings the colours back.

## Zoom, grid and pages

- The mouse **wheel** zooms around the pointer; to pan, drag with the middle button or with the space bar. *View > Fit to window*
  frames the whole diagram.
- *Grid* shows or hides the grid and *Snap* makes what you move jump to it.
- A diagram has up to **8 pages**: the **+** tab creates one, the **x** on a tab deletes it and tabs can be reordered by dragging.
  *Page > Rename* or the inspector rename it.

## Exporting

*File > Export to PNG* saves the current page as an image (at double resolution unless it is huge), *Export to SVG* as a vector
drawing and *Export to PDF* all pages, one per landscape A4 sheet.

- **PDF on sheets** (*File > Export to PDF on A4, A3 or Letter sheets*): a large diagram is split over several sheets at real size, with **crop marks** in the corners, a 10 mm **overlap** with the neighbours (with a line where it starts)
  and the label *Sheet row,column* with the sheets that join on each side.
- **draw.io**: *File > Import from draw.io* opens a `.drawio` (plain or compressed: shapes, text, colours, connectors with their points and labels, layers and pages; what has no equivalent shows up as a yellow
  rectangle with a warning) and *Export to draw.io* saves one (also compressed). Arara and diagrams.net exchange diagrams without losing anything. *Import from Visio (.vsdx)* opens a simple `.vsdx` (basic shapes, text and connectors).
  Also `arara --abrir f.drawio`. Windowless commands: `--drawio f`, `--drawio-z f`, `--mosaico f.pdf --hoja a4|a3|carta` and `--cmd "command"`.

## The `.arara` format

JSON with a list of pages; each has its `figuras` (`tipo`, `x`, `y`, `l`, `a`, `relleno`, `linea`, `grosor`, `texto`) and its
`conectores` (the shapes they join and the point of each one: 0 top, 1 right, 2 bottom, 3 left). Colours are `#RRGGBB` or
`#AARRGGBB`. It can be read and edited by hand. Examples in `/ejemplos/arara/`: `flujo.arara`, `red.arara` and `organigrama.arara`.

When the diagram uses layers, groups, locked shapes or connectors with a label or points, the file is saved with `"arara": 2` (it adds `capas`, `grupos` and, on each shape or connector, `capa`, `grupo`, `bloqueada`, `etiqueta`, `etq_des` and `puntos`); otherwise
it stays the usual format 1, and Arara reads both.
