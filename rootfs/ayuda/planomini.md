<!-- categoria: Juegos y aplicaciones; orden: 31; titulo: PlanoMini -->
# PlanoMini: dibujo 2D tipo CAD

**PlanoMini** (Inicio > Gráficos, o `planomini [archivo.pmini|archivo.dxf]`) es un mini CAD 2D de órdenes: capas, cotas, sombreado,
bloques, referencia a objetos, DXF, PDF a escala y PNG. Guarda en `.pmini` (texto legible, v3; abre los v1 y v2).

## La ventana
Tres barras de iconos (archivo y propiedades; dibujo y modificar; órdenes nuevas con el grosor), el área de dibujo, la **línea de
órdenes** (Tab completa, flechas recuperan lo escrito, Intro repite, Esc cancela; `AYUDA orden` explica una orden) y la barra de
estado con **REJILLA F7, ORTO F8, FORZC F9, POLAR F10, REFENT F3, RASTREO y GROSOR**.

## Órdenes (español, inglés y alias)
- **Dibujo:** LINEA, PLINEA, RECTANG, POLIGONO, CIRCULO, ARCO, PUNTO, TEXTO, SOMBREADO, **ELIPSE** (centro; `Eje`; `Arco`), **SPLINE**
  (`Ajuste` o `Control`, `Cerrar`), **TEXTOM** (varias líneas, justificación, ancho de ajuste), **DIRECTRIZ**, **NUBEREV**, **ARANDELA**,
  **XLINEA** y **RAYO** (rectas infinitas y semirrectas, recortadas a la vista).
- **Bloques:** **BLOQUE** nombre, punto base y objetos (con un nombre que existe, lo redefine); **INSERTA** (`Escala`, `Giro`, `Reflejo`);
  **BLOQUEEDIT** copia el contenido al dibujo para editarlo; **BLOQUES** lista y borra; EXPLOTA descompone una inserción.
- **Cotas:** COTALIN, COTAHOR, COTAVER, COTAALI, COTARAD, COTADIAM, COTAANG, **COTACONT** (continua), **COTABASE** (línea base),
  **COTACOORD** (coordenadas), COTAESTILO. Las cotas son **asociadas**: siguen al objeto cuando se mueve, gira, escala o se estira
  (también con los pinzamientos). `COTALIBRE` las desasocia, `COTALIGA` las asocia, `COTAASOC` lo activa o apaga en general.
- **Modificar:** BORRAR, MOVER, COPIAR, GIRAR, ESCALA, SIMETRIA, EQUIDIST, RECORTA, ALARGA, EMPALME (ahora también línea con arco o
  círculo), CHAFLAN, EXPLOTA, MATRIZ, IGUALAPROP y las nuevas **ESTIRA** (captura), **PARTE** y **PARTEP**, **UNIR**, **LONGITUD**
  (`Incremento`, `Porcentaje`, `Total`, `Dinamico`), **ALINEAR**, **DIVIDE** y **GRADUA** (con puntos o con un bloque), **INVERTIR**,
  **ORDENAR** (delante o detrás).
- **Selección:** al designar objetos, `Todo` (`T`), `Ultimo`, `Previo`, `Invertir` y los filtros `Capa nombre`, `Tipo nombre`
  y `Color n`. **SELECRAPIDA** combina tipo, capa y color; **SELECCIONAR** deja una selección hecha. **AISLAR** oculta las capas de lo
  designado y **FINAISLAR** las restaura.
- **Consulta:** DIST, **AREA** (por puntos o por objeto, con `Sumar` y `Restar`), **ID**, LISTA, **MEDIRGEOM** (distancia, radio, ángulo, área).
- **Vista y ayudas:** ZOOM (`Extension`, `Ventana`, `Previo`, `Centro`, `Escala`, `Objeto`), PAN, **VISTA** (`Guardar`, `Restaurar`,
  `Borrar`, `Lista`), REFENT (fin, medio, centro, intersección, perpendicular, tangente, cuadrante, cercano, **inserción, nodo, extensión,
  paralelo**), **RASTREO** (alineaciones con puntos de referencia ya tocados), **UNIDADES** (decimal, ingeniería, arquitectura, científico;
  ángulos en grados, g/m/s, radianes o gradianes), **GROSOR** (grosor de línea por objeto y por capa; el botón GROSOR lo muestra),
  **LTESCALA** (escala global de tipo de línea; por objeto, en Propiedades), CAPA (`Congelar`, `Descongelar`, `Grosor`).

## Sombreado
Líneas, sólido, cruzado, ladrillo, ANSI31 a ANSI37 (descritos como familias de líneas) y degradado, con ángulo y escala (`Espaciado`).

## Opciones y plantillas
**Archivo > Opciones** (u `OPCIONES`): color del área, tamaño de la cruz y de la mira, de los pinzamientos, autoguardado, plantilla de
inicio y paso de rejilla. Se guardan en `/home/.config/planomini`, junto con la lista de archivos recientes. **PLANTILLA A4|A3** (o Archivo >
Nuevo con plantilla) crea una hoja apaisada con marco, cajetín y las capas Contorno, Ejes, Ocultas, Cotas, Texto y Marco.

## Archivos
`.pmini` v3 (todo, incluidos bloques, vistas y unidades), **DXF** (se escribe R12: la elipse y la spline salen como polilíneas, las
rectas infinitas recortadas y las cotas explotadas; se leen ELLIPSE, SPLINE, XLINE, RAY, LEADER, BLOCK e INSERT), **PDF** a escala con
cajetín (con grosores y tipos de línea) y **PNG**. No hay DWG.
