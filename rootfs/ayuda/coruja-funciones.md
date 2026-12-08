<!-- categoria: Juegos y aplicaciones; orden: 35; titulo: Coruja: todas las funciones -->
# Coruja: todas las funciones

Este manual lo genera `tools/coruja_manual.py` a partir de la propia tabla de funciones de Coruja: lo que lees aquí es lo que `help nombre` da en la consola,
con un ejemplo y su resultado real. Vuelve al [índice de Coruja](coruja.md). Cada función admite matrices donde tiene sentido; `ans` guarda el último resultado.

## Aritmética y funciones matemáticas

Trabajan elemento a elemento sobre números y matrices; las que lo admiten aceptan complejos.

### `sin`

sin(x): seno (x en radianes). Acepta matrices y complejos. Ej.: sin(%pi/6) da 0.5

```
--> sin(%pi/6)
ans = 0.5
```

### `cos`

cos(x): coseno (radianes).

```
--> cos(0)
ans = 1
```

### `tan`

tan(x): tangente (radianes).

```
--> tan(%pi/4)
ans = 1
```

### `asin`

asin(x): arcoseno; fuera de [-1,1] devuelve un número complejo.

```
--> asin(0.5)
ans = 0.5235987756
```

### `acos`

acos(x): arcocoseno.

```
--> acos(0.5)
ans = 1.047197551
```

### `atan`

atan(x) arcotangente; atan(y, x) arcotangente de dos argumentos (ángulo en el cuadrante correcto).

```
--> atan(1)
ans = 0.7853981634
```

### `atan2`

atan2(y, x): ángulo del punto (x, y).

```
--> atan2(1, -1)
ans = 2.35619449
```

### `sinh`

sinh(x): seno hiperbólico.

```
--> sinh(1)
ans = 1.175201194
```

### `cosh`

cosh(x): coseno hiperbólico.

```
--> cosh(1)
ans = 1.543080635
```

### `tanh`

tanh(x): tangente hiperbólica.

```
--> tanh(1)
ans = 0.761594156
```

### `asinh`

asinh(x): argumento seno hiperbólico.

```
--> asinh(1)
ans = 0.881373587
```

### `acosh`

acosh(x): argumento coseno hiperbólico (complejo si x < 1).

```
--> acosh(2)
ans = 1.316957897
```

### `atanh`

atanh(x): argumento tangente hiperbólica.

```
--> atanh(0.5)
ans = 0.5493061443
```

### `sec`

sec(x) = 1/cos(x).

```
--> sec(0)
ans = 1
```

### `csc`

csc(x) = 1/sin(x).

```
--> csc(%pi/2)
ans = 1
```

### `cot`

cot(x) = 1/tan(x).

```
--> cot(%pi/4)
ans = 1
```

### `grados`

grados(x): pasa radianes a grados. Ej.: grados(%pi) da 180

```
--> grados(%pi)
ans = 180
```

### `radianes`

radianes(x): pasa grados a radianes.

```
--> radianes(90)
ans = 1.570796327
```

### `exp`

exp(x): e elevado a x. Acepta complejos: exp(%i*%pi) da -1.

```
--> exp(1)
ans = 2.718281828
```

### `log`

log(x): logaritmo natural; de un negativo da un complejo.

```
--> log(%e^2)
ans = 2
```

### `ln`

ln(x): igual que log(x).

```
--> ln(10)
ans = 2.302585093
```

### `log10`

log10(x): logaritmo decimal.

```
--> log10(1000)
ans = 3
```

### `log2`

log2(x): logaritmo en base 2.

```
--> log2(8)
ans = 3
```

### `sqrt`

sqrt(x): raíz cuadrada; sqrt(-4) da 2i.

```
--> sqrt(-4)
ans = 0 + 2i
```

### `cbrt`

cbrt(x): raíz cúbica (también de negativos).

```
--> cbrt(-27)
ans = -3
```

### `abs`

abs(x): valor absoluto o módulo de un complejo.

```
--> abs(3+4*%i)
ans = 5
```

### `real`

real(z): parte real.

```
--> real(2+3*%i)
ans = 2
```

### `imag`

imag(z): parte imaginaria.

```
--> imag(2+3*%i)
ans = 3
```

### `conj`

conj(z): conjugado.

```
--> conj(2+3*%i)
ans = 2 - 3i
```

### `angle`

angle(z): argumento (ángulo) de un complejo.

```
--> angle(1+%i)
ans = 0.7853981634
```

### `arg`

arg(z): igual que angle(z).

```
--> arg(-1)
ans = 3.141592654
```

### `complex`

complex(a, b): el número a + b*i.

```
--> complex(3, 4)
ans = 3 + 4i
```

### `floor`

floor(x): redondea hacia abajo.

```
--> floor(-2.5)
ans = -3
```

### `ceil`

ceil(x): redondea hacia arriba.

```
--> ceil(2.1)
ans = 3
```

### `round`

round(x): redondea al entero más cercano (los .5 se alejan del cero).

```
--> round(2.5)
ans = 3
```

### `fix`

fix(x): quita la parte decimal (hacia cero).

```
--> fix(-2.7)
ans = -2
```

### `int`

int(x): igual que fix(x).

```
--> int(2.7)
ans = 2
```

### `sign`

sign(x): -1, 0 o 1.

```
--> sign(-5)
ans = -1
```

### `modulo`

modulo(x, y): resto de x/y con el signo de x (como Scilab).

```
--> modulo(-7, 3)
ans = -1
```

### `mod`

mod(x, y): igual que modulo(x, y).

```
--> mod(10, 4)
ans = 2
```

### `pmodulo`

pmodulo(x, y): resto siempre positivo. Ej.: pmodulo(-1, 5) da 4

```
--> pmodulo(-7, 3)
ans = 2
```

### `hypot`

hypot(x, y): raíz de x^2 + y^2 sin desbordar.

```
--> hypot(3, 4)
ans = 5
```

### `power`

power(a, b): igual que a.^b

```
--> power(2, 10)
ans = 1024
```

### `gcd`

gcd(a, b): máximo común divisor. Ej.: gcd(12, 18) da 6

```
--> gcd(12, 18)
ans = 6
```

### `lcm`

lcm(a, b): mínimo común múltiplo.

```
--> lcm(4, 6)
ans = 12
```

### `factorial`

factorial(n): n!; hasta 170.

```
--> factorial(5)
ans = 120
```

### `fact`

fact(n): igual que factorial.

```
--> fact(10)
ans = 3628800
```

### `nchoosek`

nchoosek(n, k): números combinatorios.

```
--> nchoosek(5, 2)
ans = 10
```

### `gamma`

gamma(x): función gamma (gamma(n+1) = n!).

```
--> gamma(5)
ans = 24
```

### `erf`

erf(x): función de error.

```
--> erf(1)
ans = 0.8427007929
```

### `isprime`

isprime(n): verdadero si n es primo.

```
--> isprime(97)
ans = T
```

### `primes`

primes(n): los primos hasta n. Ej.: primes(20)

```
--> primes(30)
ans =
    2    3    5    7   11   13   17   19   23   29
```

### `factor`

factor(n): factores primos de n. Ej.: factor(360) da 2 2 2 3 3 5

```
--> factor(360)
ans =
   2   2   2   3   3   5
```

## Matrices y vectores

Construir, cambiar de forma, buscar y ordenar. Las matrices se guardan por columnas, como en Scilab.

### `zeros`

zeros(n), zeros(f, c): matriz de ceros.

```
--> zeros(2, 3)
ans =
   0   0   0
   0   0   0
```

### `ones`

ones(n), ones(f, c): matriz de unos.

```
--> ones(2)
ans =
   1   1
   1   1
```

### `eye`

eye(n), eye(f, c): matriz identidad.

```
--> eye(3)
ans =
   1   0   0
   0   1   0
   0   0   1
```

### `rand`

rand(f, c): números aleatorios en [0,1). rand("seed", n) fija la semilla.

```
--> rand("seed", 1); size(rand(2, 3))
ans =
   2   3
```

### `randn`

randn(f, c): aleatorios con distribución normal (media 0, desviación 1).

```
--> size(randn(3, 2))
ans =
   3   2
```

### `linspace`

linspace(a, b, n): n puntos igualmente espaciados (100 por omisión).

```
--> linspace(0, 1, 5)
ans =
   0.00   0.25   0.50   0.75   1.00
```

### `logspace`

logspace(a, b, n): n puntos entre 10^a y 10^b.

```
--> logspace(0, 3, 4)
ans =
      1     10    100   1000
```

### `size`

size(A): [filas, columnas]; [f, c] = size(A); size(A, 1) o size(A, "r") filas; size(A, 2) o "c" columnas.

```
--> size([1 2 3; 4 5 6])
ans =
   2   3
```

### `length`

length(x): elementos de un vector, o letras de un texto.

```
--> length(1:7)
ans = 7
```

### `numel`

numel(x): cantidad de elementos.

```
--> numel(ones(3, 4))
ans = 12
```

### `isempty`

isempty(x): verdadero si está vacío.

```
--> isempty([])
ans = T
```

### `isreal`

isreal(x): verdadero si no tiene parte imaginaria.

```
--> isreal(1+%i)
ans = F
```

### `isnan`

isnan(x): marca los valores que no son un número.

```
--> isnan([1 %nan 3])
ans =
   F   T   F
```

### `isinf`

isinf(x): marca los infinitos.

```
--> isinf([1 %inf])
ans =
   F   T
```

### `bool2s`

bool2s(b): pasa verdadero/falso a 1/0.

```
--> bool2s([1 2 3] > 1)
ans =
   0   1   1
```

### `matrix`

matrix(A, f, c): da otra forma a A leyendo por columnas. Ej.: matrix(1:6, 2, 3)

```
--> matrix(1:6, 2, 3)
ans =
   1   3   5
   2   4   6
```

### `diag`

diag(v): matriz diagonal; diag(A): diagonal de A.

```
--> diag([1 2 3])
ans =
   1   0   0
   0   2   0
   0   0   3
```

### `triu`

triu(A): parte triangular superior.

```
--> triu([1 2; 3 4])
ans =
   1   2
   0   4
```

### `tril`

tril(A): parte triangular inferior.

```
--> tril([1 2; 3 4])
ans =
   1   0
   3   4
```

### `repmat`

repmat(A, m, n): repite A en bloques.

```
--> repmat([1 2], 2, 2)
ans =
   1   2   1   2
   1   2   1   2
```

### `fliplr`

fliplr(A): invierte el orden de las columnas.

```
--> fliplr(1:4)
ans =
   4   3   2   1
```

### `flipud`

flipud(A): invierte el orden de las filas.

```
--> flipud([1; 2; 3])
ans =
   3
   2
   1
```

### `transpose`

transpose(A): igual que A.' 

```
--> transpose([1 2 3])
ans =
   1
   2
   3
```

### `find`

find(cond): posiciones donde la condición es cierta. Ej.: find(x > 3)

```
--> find([0 1 0 1 1])
ans =
   2   4   5
```

### `sort`

sort(x): ordena de mayor a menor (como Scilab); sort(x, "g", "i") de menor a mayor; [s, k] = sort(x) da también las posiciones.

```
--> sort([3 1 2])
ans =
   3   2   1
```

### `gsort`

gsort(x): igual que sort(x).

```
--> gsort([3 1 2], "g", "i")
ans =
   1   2   3
```

### `unique`

unique(x): valores distintos, ordenados.

```
--> unique([3 1 3 2 1])
ans =
   1   2   3
```

## Estadística y reducciones

Sin segundo argumento actúan sobre todos los elementos; con `"r"` (o 1) por columnas y con `"c"` (o 2) por filas.

### `sum`

sum(A): suma de todos los elementos; sum(A, "r") por columnas; sum(A, "c") por filas.

```
--> sum([1 2; 3 4], "r")
ans =
   4   6
```

### `prod`

prod(A): producto de todos los elementos.

```
--> prod(1:5)
ans = 120
```

### `mean`

mean(A): media. mean(A, "r") por columnas.

```
--> mean([1 2 3 4])
ans = 2.5
```

### `median`

median(A): mediana.

```
--> median([5 3 1 4])
ans = 3.5
```

### `stdev`

stdev(A): desviación típica (con n-1).

```
--> stdev([2 4 4 4 5 5 7 9])
ans = 2.138089935
```

### `std`

std(A): igual que stdev.

```
--> std([1 2 3 4])
ans = 1.290994449
```

### `variance`

variance(A): varianza (con n-1).

```
--> variance([1 2 3 4])
ans = 1.666666667
```

### `var`

var(A): igual que variance.

```
--> var([2 4 6])
ans = 4
```

### `max`

max(A): el mayor; [m, k] = max(A) con su posición; max(a, b) elemento a elemento.

```
--> [m, k] = max([3 9 2])
m = 9
k = 2
```

### `min`

min(A): el menor; [m, k] = min(A) con su posición; min(a, b) elemento a elemento.

```
--> min([4 2 8])
ans = 2
```

### `cumsum`

cumsum(v): suma acumulada.

```
--> cumsum(1:5)
ans =
    1    3    6   10   15
```

### `cumprod`

cumprod(v): producto acumulado.

```
--> cumprod(1:5)
ans =
     1     2     6    24   120
```

### `diff`

diff(v): diferencias entre elementos consecutivos.

```
--> diff([1 4 9 16])
ans =
   3   5   7
```

### `any`

any(x): verdadero si algún elemento no es cero.

```
--> any([0 0 1])
ans = T
```

### `all`

all(x): verdadero si todos los elementos no son cero.

```
--> all([1 1 0])
ans = F
```

### `dot`

dot(a, b): producto escalar.

```
--> dot([1 2 3], [4 5 6])
ans = 32
```

### `cross`

cross(a, b): producto vectorial de dos vectores de 3 componentes.

```
--> cross([1 0 0], [0 1 0])
ans =
   0   0   1
```

### `trapz`

trapz(x, y): integral por trapecios de datos tabulados.

```
--> trapz(0:0.5:2, (0:0.5:2).^2)
ans = 2.75
```

### `correl`

correl(x, y): coeficiente de correlación de Pearson.

```
--> correl([1 2 3 4], [2 4 6 9])
ans = 0.9943767127
```

### `cov`

cov(x, y): covarianza.

```
--> cov([1 2 3], [1 2 3])
ans = 1
```

## Álgebra lineal

Para sistemas, `A\b` es lo habitual; estas funciones dan más información sobre la matriz.

### `det`

det(A): determinante de una matriz cuadrada.

```
--> det([1 2; 3 4])
ans = -2
```

### `trace`

trace(A): suma de la diagonal.

```
--> trace([1 2; 3 4])
ans = 5
```

### `inv`

inv(A): inversa; da error si la matriz es singular.

```
--> inv([1 2; 3 4])
ans =
   -2.0    1.0
    1.5   -0.5
```

### `rank`

rank(A): rango (por descomposición en valores singulares).

```
--> rank([1 2; 2 4])
ans = 1
```

### `pinv`

pinv(A): pseudoinversa de Moore-Penrose.

```
--> pinv([1 2; 2 4])
ans =
   0.04   0.08
   0.08   0.16
```

### `cond`

cond(A): número de condición (cuanto más grande, peor condicionada la matriz).

```
--> cond([1 2; 3 4])
ans = 14.93303437
```

### `svd`

svd(A): valores singulares; [U, S, V] = svd(A) con A = U*S*V'.

```
--> svd([3 0; 0 4])
ans =
   4
   3
```

### `qr`

[Q, R] = qr(A): descomposición QR (Q ortogonal, R triangular).

```
--> [Q, R] = qr([1 2; 3 4]); disp(round(abs(R)*1000)/1000)
   3.162   4.427
   0.000   0.632
```

### `lu`

[L, U, P] = lu(A): descomposición LU con pivote, P*A = L*U.

```
--> [L, U, P] = lu([4 3; 6 3]); disp(U)
   6   3
   0   1
```

### `norm`

norm(x): norma 2 (euclídea); norm(x, 1), norm(x, "inf"), norm(A, "fro").

```
--> norm([3 4])
ans = 5
```

### `spec`

spec(A): autovalores (columna, quizá complejos); [V, D] = spec(A): autovectores y matriz diagonal (matrices simétricas o con autovalores reales distintos).

```
--> spec([2 1; 1 2])
ans =
   1
   3
```

### `eig`

eig(A): igual que spec(A).

```
--> eig([0 1; -1 0])
ans =
   0 - 1i
   0 + 1i
```

## Polinomios, regresión e interpolación

Un polinomio es un vector con los coeficientes de mayor a menor grado: `[1 -3 2]` es x^2 - 3x + 2.

### `roots`

roots(p): raíces del polinomio de coeficientes p (de mayor a menor grado). Ej.: roots([1 -3 2]) da 1 y 2

```
--> roots([1 -6 11 -6])
ans =
   1
   2
   3
```

### `poly`

poly(r): coeficientes del polinomio con raíces r (o el polinomio característico si r es una matriz cuadrada).

```
--> poly([1 2 3])
ans =
    1   -6   11   -6
```

### `polyval`

polyval(p, x): evalúa el polinomio p en x.

```
--> polyval([1 2 3], 2)
ans = 11
```

### `polyder`

polyder(p): derivada del polinomio.

```
--> polyder([1 2 3])
ans =
   2   2
```

### `polyint`

polyint(p): integral del polinomio (constante 0).

```
--> polyint([3 2 1])
ans =
   1   1   1   0
```

### `conv`

conv(p, q): producto de dos polinomios.

```
--> conv([1 1], [1 -1])
ans =
    1    0   -1
```

### `polyfit`

polyfit(x, y, n): ajuste por mínimos cuadrados de un polinomio de grado n; [p, r2] = polyfit(...) da también R^2.

```
--> polyfit([0 1 2 3], [1 3 7 13], 2)
ans =
   1   1   1
```

### `reglin`

[a, b, r2] = reglin(x, y): recta y = a*x + b por mínimos cuadrados.

```
--> [a, b] = reglin([1 2 3 4], [3 5 7 9])
a = 2
b = 1
```

### `interp1`

interp1(x, y, xi, método): interpolación; método "linear", "spline" o "nearest".

```
--> interp1([1 2 3], [10 20 30], 2.5)
ans = 25
```

## Ecuaciones, cálculo y ecuaciones diferenciales

Las funciones se pasan por su nombre (`f`) o como texto en `x` (`"x^2-2"`); en `ode`, en `t` e `y`.

### `fsolve`

fsolve(x0, f): resuelve f(x) = 0 desde el valor inicial x0 (número o vector: sistemas de ecuaciones). f es una función o un texto en x. Ej.: fsolve(1, "x^2-2")

```
--> fsolve(1, "x^2-2")
ans = 1.414213562
```

### `fzero`

fzero(f, [a b]): raíz de f en un intervalo donde cambia de signo (método de Brent); fzero(f, x0) la busca cerca de x0.

```
--> fzero("cos(x)-x", [0 1])
ans = 0.7390851332
```

### `fminbnd`

[x, fx] = fminbnd(f, a, b): mínimo de f en [a, b].

```
--> [x, fx] = fminbnd("(x-2)^2+1", 0, 5)
x = 2
fx = 1
```

### `fmaxbnd`

[x, fx] = fmaxbnd(f, a, b): máximo de f en [a, b].

```
--> [x, fx] = fmaxbnd("sin(x)", 0, 3)
x = 1.570796331
fx = 1
```

### `extremos`

extremos(f, a, b): todos los máximos y mínimos locales en [a, b]; cada fila es [x, f(x), tipo] con tipo -1 mínimo y +1 máximo.

```
--> extremos("x^3-3*x", -3, 3)
ans =
   -0.9999999966    2.0000000000    1.0000000000
    0.9999999966   -2.0000000000   -1.0000000000
```

### `derivative`

derivative(f, x): derivada numérica en x (derivative(f, x, 2) para la segunda).

```
--> derivative("x^3", 2)
ans = 12
```

### `intg`

intg(a, b, f): integral definida de f entre a y b (Gauss-Kronrod adaptativo). Admite %inf en los límites.

```
--> intg(0, %pi, "sin(x)")
ans = 2
```

### `integral`

integral(f, a, b): igual que intg pero con la función primero.

```
--> integral("exp(x)", 0, 1)
ans = 1.718281828
```

### `integrate`

integrate("x^2", "x", 0, 1): integral de una expresión en la variable dada.

```
--> integrate("x^2", "x", 0, 3)
ans = 9
```

### `ode`

ode(y0, t0, t, f): resuelve y' = f(t, y) (Runge-Kutta 4/5 adaptativo) y da las columnas de y en los instantes t. Ej.: ode(1, 0, 0:0.5:2, "y")

```
--> ode(1, 0, [0 1 2], "y")
ans =
   1.000000000   2.718281829   7.389056099
```

## Gráficos

Los gráficos se acumulan hasta `clf`. En la ventana se ven en la pestaña Gráfico.

### `plot`

plot(x, y, "r--"): dibuja una curva (estilo opcional: color r g b k m c y; marca o x s; línea -- o :). plot(y) usa 1, 2, 3... como x.

```
--> plot(1:5, [1 4 9 16 25], "r--o")
```

### `plot2d`

plot2d(x, y): igual que plot.

```
--> plot2d(1:3, [2 4 8])
```

### `fplot`

fplot(f, [a b]): dibuja la función f (nombre o texto en x) en el intervalo, con zoom en la ventana.

```
--> fplot("sin(x)/x", [-10 10])
```

### `fplot2d`

fplot2d(x, f): dibuja f en los puntos x.

```
--> fplot2d(0:0.1:1, "x^2")
```

### `clf`

clf: borra el gráfico.

```
--> clf()
```

### `xdel`

xdel: borra el gráfico.

```
--> xdel()
```

### `xtitle`

xtitle(título, etiqueta_x, etiqueta_y): títulos del gráfico.

```
--> xtitle("Mi gráfico", "x", "y")
```

### `title`

title(texto): título del gráfico.

```
--> title("Seno")
```

### `xlabel`

xlabel(texto): etiqueta del eje x.

```
--> xlabel("tiempo (s)")
```

### `ylabel`

ylabel(texto): etiqueta del eje y.

```
--> ylabel("altura (m)")
```

### `legend`

legend("a", "b"): nombres de las curvas.

```
--> legend("datos", "ajuste")
```

### `grid`

grid on / grid off: rejilla del gráfico.

```
--> grid off
```

### `xgrid`

xgrid: rejilla del gráfico.

```
--> xgrid()
```

### `axis`

axis([xmin xmax ymin ymax]): fija los límites; axis("auto") los suelta.

```
--> axis([0 10 -1 1])
```

### `marcar`

marcar(x, y, "texto"): marca puntos (raíces, extremos) en el gráfico.

```
--> marcar(2, 0, "raíz")
```

### `xs2png`

xs2png(0, "archivo.png"): guarda el gráfico como PNG.

```
--> xs2png(0, "/tmp/grafico.png")
```

### `hold`

hold on: los gráficos se acumulan siempre hasta clf.

```
--> hold on
```

### `figure`

figure: sin efecto (hay una sola figura).

```
--> figure()
```

## Unidades y constantes

### `convertir`

convertir(valor, "de", "a"): cambia de unidad. Unidades: m km cm mm in ft yd mi kg g lb oz s min h d l ml gal m2 ha acre km/h mph kn Pa bar atm psi J kJ cal kWh W kW hp rad deg N lbf C K F ... Ej.: convertir(100, "km/h", "mph")

```
--> convertir(100, "km/h", "mph")
ans = 62.13711922
```

### `constante`

constante("c"): constante física (c g G h hbar kB NA e me mp R sigma eps0 mu0 ...). constante() las lista.

```
--> constante("c")
ans = 299792458
```

## Formato, texto y programación

Mostrar resultados, formatear texto, definir funciones y controlar la sesión.

### `format`

format(n): cifras al mostrar (2 a 17); format("frac"): mostrar fracciones; format("decimal") las quita; format("long") 16 cifras.

```
--> format("frac"); 0.75
ans = 3/4
```

### `rat`

rat(x): el número como fracción en texto. Ej.: rat(0.75) da 3/4

```
--> rat(0.125)
ans = 1/8
```

### `disp`

disp(x): muestra un valor sin nombre.

```
--> disp([1 2; 3 4])
   1   2
   3   4
```

### `printf`

printf(formato, ...): escribe con formato (%d %f %g %e %s). Ej.: printf("%d\n", 5)

```
--> printf("%5.2f y %d\n", %pi, 42)
 3.14 y 42
```

### `mprintf`

mprintf: igual que printf.

```
--> mprintf("%g\n", 0.5)
0.5
```

### `sprintf`

sprintf(formato, ...): devuelve el texto formateado.

```
--> sprintf("%d-%d", 3, 4)
ans = 3-4
```

### `msprintf`

msprintf: igual que sprintf.

```
--> msprintf("%.1f", 2.25)
ans = 2.2
```

### `string`

string(x): pasa un número a texto.

```
--> string(3.5)
ans = 3.5
```

### `upper`

upper(texto): a mayúsculas.

```
--> upper("hola")
ans = HOLA
```

### `lower`

lower(texto): a minúsculas.

```
--> lower("HOLA")
ans = hola
```

### `part`

part(texto, posiciones): letras de un texto.

```
--> part("coruja", 1:3)
ans = cor
```

### `strrep`

strrep(texto, buscar, poner): sustituye texto.

```
--> strrep("a-b-c", "-", "+")
ans = a+b+c
```

### `strcat`

strcat(a, b, ...): une textos.

```
--> strcat("uno", "dos")
ans = unodos
```

### `evstr`

evstr("2+3"): evalúa un texto como expresión.

```
--> evstr("2+3")
ans = 5
```

### `execstr`

execstr(texto): ejecuta órdenes guardadas en un texto.

```
--> execstr("z = 7; disp(z)")
7
```

### `exec`

exec("archivo.sce"): ejecuta un script.

```
--> exec("/tmp/prueba.sce")
```

### `deff`

deff("y=f(x)", "x^2+1"): define una función a partir de un texto.

```
--> deff("y=f(x)", "x^2+1"); f(3)
ans = 10
```

### `error`

error("mensaje"): detiene la ejecución con un error.

```
--> error("algo falló")
```

### `warning`

warning("mensaje"): muestra un aviso.

```
--> warning("cuidado")
```

### `clear`

clear x y: borra variables (sin argumentos, todas).

```
--> a = 1; clear a; exists("a")
ans = F
```

### `clc`

clc: limpia la pantalla (en la ventana).

```
--> clc
```

### `who`

who: lista las variables.

```
--> a = 1; who
a = 1
```

### `exists`

exists("x"): verdadero si la variable existe.

```
--> a = 1; exists("a")
ans = T
```

### `isdef`

isdef("x"): verdadero si x es una variable o función.

```
--> isdef("sin")
ans = T
```

### `nargin`

nargin: dentro de una función, cuántos argumentos recibió.

```
--> function y = f(a, b), y = nargin; endfunction; f(1, 2)
ans = 2
```

### `nargout`

nargout: dentro de una función, cuántos resultados se piden.

```
--> function y = f(), y = nargout; endfunction; f()
ans = 0
```

### `tic`

tic: pone en marcha el cronómetro.

```
--> tic
```

### `toc`

toc: segundos desde tic.

```
--> tic; t = toc; t >= 0
ans = T
```

### `quit`

quit: sale de Coruja.

```
--> quit
```

### `exit`

exit: sale de Coruja.

```
--> exit
```

### `help`

help nombre: ayuda de una función. help sin nombre da un resumen.

```
--> help sqrt
sqrt(x): raíz cuadrada; sqrt(-4) da 2i.
(manual: ayuda coruja-funciones)
```

### `ayuda`

ayuda nombre: igual que help.

```
--> ayuda sqrt
sqrt(x): raíz cuadrada; sqrt(-4) da 2i.
(manual: ayuda coruja-funciones)
```

### `apropos`

apropos texto: busca funciones por nombre o descripción.

```
--> apropos("integral")
trapz
polyint
intg
integral
integrate
```

