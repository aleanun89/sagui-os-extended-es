<!-- categoria: Juegos y aplicaciones; orden: 31; titulo: PlanoMini -->
# PlanoMini: 2D CAD drawing

**PlanoMini** (Start > Graphics, or `planomini [file.pmini|file.dxf]`) is a command-driven mini 2D CAD: layers, dimensions, hatching,
blocks, object snap, DXF, scaled PDF and PNG. It saves `.pmini` (readable text, v3; opens v1 and v2).

## The window
Three icon bars (file and properties; draw and modify; new commands plus lineweight), the drawing area, the **command line** (Tab
completes, arrows recall, Enter repeats, Esc cancels; `HELP command` explains one) and a status bar with **GRID F7, ORTHO F8, SNAP F9,
POLAR F10, OSNAP F3, TRACK and WEIGHT**.

## Commands (Spanish names, English names and aliases)
- **Draw:** LINE, PLINE, RECTANGLE, POLYGON, CIRCLE, ARC, POINT, TEXT, HATCH, **ELLIPSE** (centre; `Axis`; `Arc`), **SPLINE** (`Fit` or
  `Control`, `Close`), **MTEXT**, **LEADER**, **REVCLOUD**, **DONUT**, **XLINE** and **RAY** (infinite lines, clipped to the view).
- **Blocks:** **BLOCK** name, base point and objects (an existing name is redefined); **INSERT** (`Scale`, `Rotation`, `Mirror`);
  **BEDIT** copies the contents into the drawing to edit them; **BLOCKS** lists and deletes; EXPLODE breaks an insert apart.
- **Dimensions:** DIMLINEAR, DIMALIGNED, DIMRADIUS, DIMDIAMETER, DIMANGULAR, **DIMCONTINUE**, **DIMBASELINE**, **DIMORDINATE**,
  DIMSTYLE. Dimensions are **associative**: they follow the object when it is moved, rotated, scaled or stretched (grips too).
  `DIMDISASSOCIATE` / `DIMREASSOCIATE` per dimension, `DIMASSOC` on or off for all.
- **Modify:** ERASE, MOVE, COPY, ROTATE, SCALE, MIRROR, OFFSET, TRIM, EXTEND, FILLET (now line with arc or circle too), CHAMFER, EXPLODE,
  ARRAY, MATCHPROP and the new **STRETCH** (crossing), **BREAK** and **BREAKATPOINT**, **JOIN**, **LENGTHEN** (`Delta`, `Percent`, `Total`,
  `Dynamic`), **ALIGN**, **DIVIDE** and **MEASURE** (points or a block), **REVERSE**, **DRAWORDER**.
- **Selection:** `All` (`T`), `Last`, `Previous`, `Invert` and filters `Layer name`, `Type name`, `Color n`. **QSELECT** combines type,
  layer and colour; **SELECT** keeps a selection. **LAYISO** hides the layers of the chosen objects, **LAYUNISO** restores them.
- **Inquiry:** DIST, **AREA** (by points or object, `Add`/`Subtract`), **ID**, LIST, **MEASUREGEOM**.
- **View and aids:** ZOOM (`Extents`, `Window`, `Previous`, `Center`, `Scale`, `Object`), PAN, **VIEW** (`Save`, `Restore`, `Delete`, `List`),
  OSNAP (end, mid, centre, intersection, perpendicular, tangent, quadrant, nearest, **insertion, node, extension, parallel**),
  **OTRACK**, **UNITS** (decimal, engineering, architectural, scientific; degrees, d/m/s, radians, gradians), **LWEIGHT**, **LTSCALE**
  (per object in Properties), LAYER (`Freeze`, `Thaw`, `Lweight`).

## Hatching
Lines, solid, cross, brick, ANSI31 to ANSI37 (described as line families) and gradient, with angle and scale (`Spacing`).

## Options and templates
**File > Options** (or `OPTIONS`): area colours, cursor, pickbox and grip sizes, autosave, start template and grid step. They are saved in
`/home/.config/planomini` with the recent-files list. **TEMPLATE A4|A3** creates a landscape sheet with frame, title block and the
layers Contorno, Ejes, Ocultas, Cotas, Texto and Marco.

## Files
`.pmini` v3 (everything), **DXF** (written as R12: ellipses and splines become polylines, infinite lines are clipped, dimensions
exploded; ELLIPSE, SPLINE, XLINE, RAY, LEADER, BLOCK and INSERT are read), scaled **PDF** with title block and **PNG**. No DWG.
