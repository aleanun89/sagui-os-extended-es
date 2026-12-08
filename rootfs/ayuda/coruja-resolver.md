<!-- categoria: Juegos y aplicaciones; orden: 37; titulo: Coruja: Resolver paso a paso -->
# Coruja: la pestaña Resolver

Vuelve al [índice de Coruja](coruja.md). La pestaña **Resolver** guía los problemas más comunes: eliges el tipo, rellenas los campos, pulsas **Resolver** (o Intro en un campo) y ves el
resultado, el método usado y **las órdenes equivalentes de la consola**. El botón **Ejemplo** rellena los campos con un caso de muestra. Si el problema tiene una curva, debajo aparece el gráfico
(y también en la pestaña Gráfico, donde se puede acercar). En los campos se escribe sintaxis de Coruja: `x^2`, `sin(x)`, `%pi`, `[1 2; 3 4]`...

## Ecuación f(x) = 0

- **Campos:** `f(x)` (por ejemplo `x^3 - 2*x - 5`) y **valor inicial o intervalo** (un número como `2`, o un intervalo `[a b]` en el que f cambie de signo).
- **Método:** con un valor inicial, Newton con derivada numérica y, si no converge, se busca un cambio de signo cerca y se aplica Brent; con un intervalo, Brent directamente.
- **Ejemplo resuelto:** `x^3 - 2*x - 5` desde `2` da `x = 2.09455148154` con residuo del orden de 1e-15; marca la raíz en el gráfico. Órdenes: `fsolve(2, "x^3 - 2*x - 5")`.
- Si f no cambia de signo (`x^2 + 1`) no hay raíz real y Coruja lo dice.

## Sistema lineal A x = b

- **Campos:** la matriz `A` (`[2 1; 1 3]`) y el vector `b` (`[3; 5]`, en columna).
- **Método:** eliminación con pivote parcial (LU); si A no es cuadrada, mínimos cuadrados con la pseudoinversa.
- **Ejemplo resuelto:** `A = [10 -2 -3; -2 8 -1; -3 -1 6]`, `b = [12; 0; 6]` da `x = 1.98895, 0.76243, 2.12155`. Se muestran también `det(A)`, el rango, `cond(A)` y el residuo `|A x - b|`.
- Un determinante cero o un rango menor que el tamaño significa que no hay una solución única.

## Sistema no lineal F(x) = 0

- **Campos:** `F(x)` como vector en columna usando `x(1)`, `x(2)`... (`[x(1)^2 + x(2)^2 - 4; x(1) - x(2)]`) y el **valor inicial** (`[1; 1]`).
- **Método:** Newton amortiguado con Jacobiano por diferencias finitas.
- **Ejemplo resuelto:** la circunferencia de radio 2 cortada con la recta y = x da `x = 1.414213562, 1.414213562` con `|F(x)|` del orden de 1e-11. Otro punto inicial puede dar la otra solución (-1.414, -1.414).
- Elige un valor inicial cercano a la solución que buscas; el método puede no converger desde uno lejano.

## Integral definida

- **Campos:** `f(x)`, límite inferior `a` y superior `b` (admite `%pi`, `%inf`, `-%inf`).
- **Método:** Gauss-Kronrod de 15 puntos adaptativo; da también el error estimado.
- **Ejemplo resuelto:** `sin(x)` de `0` a `%pi` da `Integral = 2`. Con `exp(-x^2)` entre `-%inf` y `%inf` da 1.772453851 (la raíz de pi).

## Derivada en un punto

- **Campos:** `f(x)` y el punto `x0`.
- **Método:** diferencias centrales con extrapolación de Richardson.
- **Ejemplo resuelto:** `x^3 - 2*x` en `2` da `f(2) = 4`, `f'(2) = 10` y `f''(2) = 12`; dibuja la función con el punto marcado.

## Máximos y mínimos

- **Campos:** `f(x)` y el intervalo `a`, `b`.
- **Método:** se explora el intervalo y cada extremo local se refina con Brent.
- **Ejemplo resuelto:** `x^3 - 3*x` en `[-3, 3]` da un **máximo** en x = -1 (f = 2) y un **mínimo** en x = 1 (f = -2), marcados en el gráfico. Los extremos del intervalo no cuentan como extremos locales.
- La posición del extremo tiene unas 8 cifras de precisión; su valor, toda la de la máquina.

## EDO y sistemas (y' = f(t, y))

- **Campos:** `f(t, y)` (texto con `t` e `y`), la **condición inicial** `y0`, el **tiempo inicial** `t0` y el **final** `tf`.
- **Método:** Runge-Kutta de Dormand-Prince 5(4) con paso adaptativo (error relativo 1e-10).
- **Ejemplo resuelto:** `f = -2*y`, `y0 = 1`, de 0 a 3 da `y(3) = 0.002478752177` (es e^-6) y dibuja la curva.
- **Un sistema** (por ejemplo un péndulo sin rozamiento o un oscilador): `f = [y(2); -y(1)]` con `y0 = [1; 0]`; las curvas salen una por componente. Una ecuación de segundo orden `u'' = g(t, u, u')` se escribe como sistema con `y(1) = u` e `y(2) = u'`.

## Regresión polinómica

- **Campos:** datos `x`, datos `y` (vectores del mismo tamaño) y el **grado**.
- **Método:** mínimos cuadrados (pseudoinversa); da el coeficiente de determinación R^2 (cuanto más cerca de 1, mejor el ajuste).
- **Ejemplo resuelto:** `x = [1 2 3 4 5 6]`, `y = [2.1 3.9 6.2 7.8 10.1 12.2]`, grado 1 da `2.02 x - 0.02` con `R^2 = 0.9982`; dibuja los datos y la recta.
- El grado debe ser menor que el número de puntos.

## Raíces de un polinomio

- **Campo:** los coeficientes de mayor a menor grado (`[1 -6 11 -6]` es x^3 - 6x^2 + 11x - 6).
- **Método:** autovalores de la matriz compañera.
- **Ejemplo resuelto:** `[1 -6 11 -6]` da `1, 2, 3`; `[1 0 1]` da `0 - 1i` y `0 + 1i`. Las raíces reales se marcan sobre la gráfica del polinomio.

## Matriz: autovalores y más

- **Campo:** la matriz `A`.
- **Método:** autovalores por Hessenberg y QR; rango y número de condición por SVD; determinante por LU.
- **Ejemplo resuelto:** `[2 1 0; 1 3 1; 0 1 4]` da autovalores `1.267949, 3, 4.732051`, determinante 18, rango 3 y sus valores singulares.
