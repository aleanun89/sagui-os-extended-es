<!-- categoria: Juegos y aplicaciones; orden: 38; titulo: Coruja: gráficos -->
# Coruja: gráficos

Vuelve al [índice de Coruja](coruja.md). Los gráficos se acumulan en una sola figura hasta que escribes `clf`. Al ejecutar `plot` o `fplot` en la consola de la ventana, pasa sola a la pestaña **Gráfico**.

## Dibujar

    plot(x, y)                 una curva con los puntos (x, y)
    plot(y)                    usa 1, 2, 3... como x
    plot(x, Y)                 si Y es una matriz, una curva por columna
    plot(x, y, "r--o")         con estilo: color, línea y marca
    fplot("sin(x)/x", [-10 10])   dibuja una función en un intervalo (nombre de función o texto en x)
    fplot2d(0:0.1:1, "x^2")    la función en esos puntos

**Estilo** (todo opcional y en cualquier orden): colores `b` azul, `r` rojo, `g` verde, `k` negro, `m` morado, `c` cian, `y` ocre; marcas `o` círculo, `x` o `+` cruz, `s` cuadrado;
líneas `-` continua, `--` o `:` discontinua. Con una marca y sin línea, solo se ven los puntos (`plot(x, y, "bo")`). Sin estilo, cada curva toma un color distinto.

## Decorar

    xtitle("Título", "eje x", "eje y")     o  title("..."), xlabel("..."), ylabel("...")
    legend("datos", "ajuste")              nombres de las curvas, en el orden en que se dibujaron
    grid off                               quita la rejilla (grid on la pone)
    axis([0 10 -1 1])                      fija los límites;  axis("auto") los suelta
    marcar(2, 0, "raíz")                   un punto destacado con una etiqueta (varias x e y a la vez, también)
    clf                                    borra todo

## En la ventana (pestaña Gráfico)

- **Rueda del ratón:** acerca o aleja sobre el punto donde está el cursor; con **Mayús**, solo el eje x; con **Ctrl**, solo el y.
- **Arrastrar** con el botón izquierdo: mueve la vista. **Doble clic** (o la tecla `0`): ajusta a todos los datos. `+`, `-` y las flechas hacen lo mismo con el teclado.
- Arriba a la derecha se ve la posición del cursor en coordenadas del gráfico.
- Las curvas de `fplot` se **vuelven a calcular** en lo que se ve, así que acercarse mucho no las pixela. Los valores donde la función da un número complejo (`log` de un negativo) quedan como un hueco.
- Las asíntotas (`tan`, `1/x`) no se unen con una línea vertical y la escala ignora los valores desmesurados.
- **Ajustar**, **Rejilla** y **Limpiar** son los botones de abajo.

## Guardar

En la ventana, escribe el nombre en la caja de abajo (por ejemplo `grafico.png`) y pulsa **Guardar PNG**: guarda lo que se ve (900 x 560). En la consola o en un script: `xs2png(0, "grafico.png")`
(en la consola de texto dibuja con todos los datos).

## Ejemplo

    x = 0:0.2:6;
    plot(x, sin(x), "b-", x, cos(x), "r--");
    legend("seno", "coseno"); xtitle("Seno y coseno", "x", "y");
    marcar(%pi/4, sin(%pi/4), "se cruzan");
    xs2png(0, "trigo.png")
