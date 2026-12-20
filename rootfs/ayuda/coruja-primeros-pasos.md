<!-- categoria: Juegos y aplicaciones; orden: 36; titulo: Coruja: primeros pasos -->
# Coruja: primeros pasos

Vuelve al [índice de Coruja](coruja.md).

## Abrirla

- Con el ratón: **Inicio > Accesorios > Coruja (calculadora avanzada)**. Se abre la ventana.
- Desde el terminal: `coruja -g` (ventana), `coruja` (consola de texto), `coruja archivo.sce` (ejecuta un script) o `coruja -e "orden"`.
- Está en `/apps/bin`: si el sistema no tiene la partición de aplicaciones, no aparece.

## La ventana, pestaña a pestaña

Arriba, tres pestañas y a la derecha el botón **Ayuda (F1)**.

### Consola

Escribe una orden en la línea de abajo y pulsa **Intro** (o el botón **Ejecutar**). El historial de lo escrito y de los resultados queda arriba; la lista de la derecha enseña las **variables**
(doble clic sobre una escribe su nombre en la línea). Si la orden no termina en `;`, se muestra el resultado; `ans` guarda el último.

- **Tab** completa el nombre de una función (si hay varias, escribe lo común y lista las posibles) y, cuando hay una sola, muestra su ayuda corta encima de la línea.
- **Flecha arriba** y **Flecha abajo** recorren las órdenes anteriores.
- Un bloque (`if`, `for`, `while`, `function`, `select`) sigue pidiendo líneas (`..`) hasta su `end`.
- `clc` borra el historial; `who` lista las variables; `help nombre` explica una función.

### Resolver

Un asistente para los problemas más comunes. Eliges el **tipo de problema** en el desplegable, rellenas los campos (el botón **Ejemplo** pone unos de muestra) y pulsas **Resolver**.
Debajo salen el resultado, el método usado, **las órdenes equivalentes de la consola** (así aprendes a hacerlo a mano) y, si procede, un gráfico con las raíces o los extremos marcados.
Los tipos están explicados en [Resolver paso a paso](coruja-resolver.md).

### Gráfico

Dibuja lo que hayan pedido `plot`, `fplot` o el asistente. **Rueda del ratón**: acerca y aleja (con **Mayús** solo el eje x, con **Ctrl** solo el y); **arrastrar**: mueve; **doble clic** o la tecla `0`: ajusta a todos los datos.
Abajo: **Ajustar**, **Rejilla**, **Limpiar** y **Guardar PNG** (escribe antes el nombre del archivo en la caja). Más en [Gráficos](coruja-graficos.md).

## La sintaxis, con ejemplos

### Números y operaciones

    2+3*4              da 14        (la multiplicación va antes que la suma)
    2^10               da 1024      -2^2 da -4 y 2^3^2 da 64
    10/4, 7-3-2        2.5 y 2
    1e3, .5, 1.5e-3    se admiten notaciones científicas
    %pi  %e  %i  %inf  %nan  %eps   constantes: pi, e, la unidad imaginaria, infinito, no-es-número y el épsilon de la máquina
    3 == 3, 2 < 3, ~(1 == 2), 1 & 0, 1 | 0     comparaciones y lógica (dan T o F)

Los números complejos funcionan solos: `sqrt(-4)` da `0 + 2i`, `(1+2*%i)*(3-%i)` da `5 + 5i`, `abs(3+4*%i)` da 5, `exp(%i*%pi)` da -1.

### Variables

    x = 5               guarda 5 en x y lo muestra
    y = x^2 + 1;        con ; guarda y no muestra
    ans                 el último resultado sin nombre
    clear x             borra x

Los nombres distinguen mayúsculas y minúsculas. `%pi`, `%e`... son constantes y no se pueden cambiar.

### Matrices y vectores

    A = [1 2 3; 4 5 6]       dos filas; los espacios o comas separan columnas y ; las filas
    v = 1:5                  rango 1 2 3 4 5;  0:0.25:1 y 10:-3:0 también
    A'                       traspuesta
    A(2,3)  A(2,:)  A(:,1)   un elemento, una fila, una columna
    A($,1)  v($)             $ (o end) es el último índice
    A(A > 3)'                los elementos que cumplen la condición
    A(2,2) = 50              cambiar un elemento;  A(:,1) = []  borra una columna
    x = 3; x(4) = 1          amplía: x vale 3 0 0 1
    [A B]  [A; B]            unir lado a lado o una encima de otra
    A*B  A.*B  A./B  A.^2    producto de matrices; el punto actúa elemento a elemento
    A\b                      resuelve A x = b (por mínimos cuadrados si A no es cuadrada)

Dentro de `[ ]`, `[1 -2]` son dos números y `[1 - 2]` uno (resta). Una matriz se guarda por columnas: `A(:)` las lee una tras otra.

### Decisiones y bucles

    if x > 0 then, disp("positivo"), elseif x < 0 then, disp("negativo"), else, disp("cero"), end
    for i = 1:5, s = s + i; end          (también recorre las columnas de una matriz)
    while k < 10, k = k * 2; end
    select n, case 1 then disp("uno"), case 2 then disp("dos"), else disp("otro"), end
    break  continue  return

### Funciones propias

    function y = cuadrado(x)
        y = x^2;
    endfunction
    cuadrado(7)                  da 49

    function [suma, prod] = dos(a, b)      varias salidas:  [s, p] = dos(3, 4)
        suma = a + b; prod = a * b;
    endfunction

    deff("y=f(x)", "x^2+1")      la forma corta, en una línea

Una función se pasa a otra por su nombre: si `ecuacion(x)` devuelve `x^2 - 2`, `fsolve(1, ecuacion)` da 1.414213562. También sirve un texto con una expresión en `x`: `fsolve(1, "x^2-2")`, `intg(0, 1, "x^2")`.
En una ecuación diferencial el texto usa `t` e `y`: `ode(1, 0, 3, "-2*y")`.

### Texto y salida

    s = "hola" + " mundo"           texto; también 'hola'
    printf("%5.2f y %d\n", %pi, 42)   salida con formato (%d entero, %f %g %e reales, %s texto)
    disp(x)                           muestra sin nombre
    format(4)                         4 cifras al mostrar (de 2 a 17); format("long") 16
    format("frac"); 0.75              muestra fracciones: 3/4;  format("decimal") las quita

### Scripts

Un script es un archivo de texto con órdenes, normalmente `.sce`: se ejecuta con `coruja archivo.sce` o, dentro de Coruja, con `exec("archivo.sce")`. `//` empieza un comentario y `...` al final de línea continúa en la siguiente.
Si hay un error de sintaxis no se ejecuta nada; un error de ejecución para el script en esa línea y dice cuál es. Hay un script comentado en [Problemas completos](coruja-ejemplos.md).

## Atajos de teclado

| Dónde | Tecla | Qué hace |
|---|---|---|
| Ventana | **F1** | abre este manual |
| Consola | Intro | ejecuta la línea |
| Consola | Tab | completa el nombre de una función y enseña su ayuda |
| Consola | Arriba, Abajo | recorre el historial |
| Gráfico | `+` `-` | acerca y aleja |
| Gráfico | flechas | mueve la vista |
| Gráfico | `0` | ajusta a todos los datos |
| Gráfico | rueda (Mayús, Ctrl) | zoom en ambos ejes (solo x, solo y) |
| Gráfico | arrastrar, doble clic | mover, ajustar |
| Resolver | Intro en un campo | resuelve |
