<!-- categoria: Juegos y aplicaciones; orden: 55; titulo: Imágenes: Paint y visor -->
# Imágenes: Paint y el visor de imágenes

## Paint

**Inicio > Gráficos > Paint**, o `paint archivo.png` en el Terminal. Es un lienzo de dibujo con las herramientas de siempre.

- Lápiz, pincel con grosor, goma, aerógrafo, línea, rectángulo, elipse (contorno o relleno), balde de pintura, cuentagotas y
  texto con la fuente del sistema.
- Por defecto, el lienzo es de 640x480 y blanco.
- El clic **izquierdo** pinta con el color principal y el clic **derecho** con el secundario. En la paleta, el izquierdo elige
  el principal y el derecho el secundario.
- Con **Mayús**, la línea se queda en 0, 45 o 90 grados, y el rectángulo y la elipse tienen los lados iguales.
- Para pegar una captura, copia con **Recortes** (botón **Copiar**) y pega aquí con **Ctrl+V**.

## Visor de imágenes

**Inicio > Gráficos > Visor de imágenes**, o `visor archivo` en el Terminal. Abre un archivo o una carpeta entera.

- Formatos: BMP, PPM, PGM, PBM y PNG.
- La imagen se ajusta a la ventana. Con **+** y **-** (o la rueda) cambias el zoom; **1:1** la muestra a tamaño real.
- Cuando la imagen es más grande que la ventana, la arrastras con el ratón o con las flechas.
- Las flechas laterales, **AvPág** y **RePág**, **Inicio** y **Fin**, y los botones **<** y **>** pasan a la imagen anterior o
  siguiente de la misma carpeta, en orden alfabético.

Para ver datos de una imagen desde el Terminal:

```sh
visor -i foto.png          # formato, tamaño, una suma de los píxeles
visor -i foto.png 10 20    # además, el color del píxel en x=10, y=20
```

## Límites

- El visor lee BMP, PPM, PGM, PBM y PNG. Otros formatos, como JPEG, no se abren aquí.

## Otras guías

- [Accesorios](accesorios.md) (Recortes)
- [Multimedia](multimedia.md)
- [PDF](pdf.md)
