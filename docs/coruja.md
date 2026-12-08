# Coruja: la calculadora avanzada de resolución de problemas (D626)

Coruja resuelve ecuaciones, sistemas, integrales, derivadas, ecuaciones diferenciales y regresiones, y dibuja funciones, con una sintaxis cercana a la
de Scilab y mucho más pequeña (un programa de 205 KB). **Es la Calculadora «de verdad»**: la sencilla de siempre (D023, punto fijo con cuatro
decimales y botones) se queda en Inicio > Accesorios; Coruja va a su lado. Decisión y diseño: D626 en [`decisoes.md`](decisoes.md); página de ayuda
del sistema: `rootfs/ayuda/coruja.md`. Prueba: `tests/h624_coruja.py`.

## Cómo se usa

| Orden | Qué hace |
|---|---|
| `coruja` | consola interactiva (`help`, `quit`) |
| `coruja -g` | la ventana: pestañas **Consola**, **Resolver** y **Gráfico** (Inicio > Accesorios > Coruja) |
| `coruja archivo.sce` | ejecuta un script |
| `coruja -e "orden"` | ejecuta esa orden (repetible); sin archivo, termina |

Un script se detiene en el primer error de ejecución con `archivo: error: mensaje` y código de salida 1; un error de sintaxis se detecta antes de
ejecutar nada. Dentro de la consola, un bloque abierto (`if`, `for`, `while`, `function`, `select`) sigue pidiendo líneas (`..`) hasta su `end`.

## El lenguaje

- **Números:** reales y complejos en `double` (x87). Constantes `%pi`, `%e`, `%i`, `%inf`, `%nan`, `%eps`, `%t`, `%f`; `ans` guarda el último resultado.
  Complejos automáticos: `sqrt(-4)` da `0 + 2i`, `log(-1)`, `asin(2)`, `(-8)^(1/3)`.
- **Operadores** (de menor a mayor precedencia): `|`, `&`, comparaciones (`== ~= <> < > <= >=`), rango `a:p:b`, `+ -`, `* / \ .* ./ .\`, `+ - ~` unarios,
  `^` y `.^` (asociativos por la izquierda: `2^3^2 = 64`; `-2^2 = -4`), traspuesta `'` y `.'`.
- **Matrices:** `[1 2; 3 4]` (los espacios separan elementos: `[1 -2]` son dos, `[1 - 2]` uno), por columnas como en Scilab. Índices `A(2,:)`, `A(:,1)`,
  `A([1 3],2)`, `A(A>5)`, `$` (o `end`) para el último; asignación que amplía (`x(5) = 1`) y borrado (`A(2,:) = []`). Concatenar `[A B]`, `[A; B]`.
- **Control:** `if cond then ... elseif ... else ... end`, `for i = 1:n` (también por las columnas de una matriz), `while`, `select x case 1 then ... else ... end`, `break`,
  `continue`, `return`.
- **Funciones:** `function [a, b] = f(x, y) ... endfunction` (varias salidas, recursión hasta 40 niveles, ven las variables globales del script en lectura) y
  `deff("y=f(x)", "x^2+1")`. Una función o un texto con una expresión en `x` se pasa a las que la piden: `fsolve(1, f)`, `intg(0, 1, "x^2")`.
  En `ode` el texto usa `t` e `y`; en un sistema no lineal, `x` es el vector (`x(1)`, `x(2)`).
- **Comentarios** `//`; continuación de línea `...`; `;` al final no muestra el resultado. Se pueden escribir órdenes de texto sin paréntesis: `help sin`, `format long`, `grid on`.
- **Mostrar:** diez cifras (`format(n)` de 2 a 17, `format("long")`); `format("frac")` muestra `3/4` y `rat(x)` da el texto de la fracción; las matrices se alinean en
  columnas con los mismos decimales.

## Funciones disponibles

### Matemáticas elementales

| Función | Qué hace |
|---|---|
| `sin` | sin(x): seno (x en radianes). Acepta matrices y complejos. Ej.: sin(%pi/6) da 0.5 |
| `cos` | cos(x): coseno (radianes). |
| `tan` | tan(x): tangente (radianes). |
| `asin` | asin(x): arcoseno; fuera de [-1,1] devuelve un número complejo. |
| `acos` | acos(x): arcocoseno. |
| `atan` | atan(x) arcotangente; atan(y, x) arcotangente de dos argumentos (ángulo en el cuadrante correcto). |
| `atan2` | atan2(y, x): ángulo del punto (x, y). |
| `sinh` | sinh(x): seno hiperbólico. |
| `cosh` | cosh(x): coseno hiperbólico. |
| `tanh` | tanh(x): tangente hiperbólica. |
| `asinh` | asinh(x): argumento seno hiperbólico. |
| `acosh` | acosh(x): argumento coseno hiperbólico (complejo si x < 1). |
| `atanh` | atanh(x): argumento tangente hiperbólica. |
| `sec` | sec(x) = 1/cos(x). |
| `csc` | csc(x) = 1/sin(x). |
| `cot` | cot(x) = 1/tan(x). |
| `grados` | grados(x): pasa radianes a grados. Ej.: grados(%pi) da 180 |
| `radianes` | radianes(x): pasa grados a radianes. |
| `exp` | exp(x): e elevado a x. Acepta complejos: exp(%i*%pi) da -1. |
| `log` | log(x): logaritmo natural; de un negativo da un complejo. |
| `ln` | ln(x): igual que log(x). |
| `log10` | log10(x): logaritmo decimal. |
| `log2` | log2(x): logaritmo en base 2. |
| `sqrt` | sqrt(x): raíz cuadrada; sqrt(-4) da 2i. |
| `cbrt` | cbrt(x): raíz cúbica (también de negativos). |
| `abs` | abs(x): valor absoluto o módulo de un complejo. |
| `real` | real(z): parte real. |
| `imag` | imag(z): parte imaginaria. |
| `conj` | conj(z): conjugado. |
| `angle` | angle(z): argumento (ángulo) de un complejo. |
| `arg` | arg(z): igual que angle(z). |
| `complex` | complex(a, b): el número a + b*i. |
| `floor` | floor(x): redondea hacia abajo. |
| `ceil` | ceil(x): redondea hacia arriba. |
| `round` | round(x): redondea al entero más cercano (los .5 se alejan del cero). |
| `fix` | fix(x): quita la parte decimal (hacia cero). |
| `int` | int(x): igual que fix(x). |
| `sign` | sign(x): -1, 0 o 1. |
| `modulo` | modulo(x, y): resto de x/y con el signo de x (como Scilab). |
| `mod` | mod(x, y): igual que modulo(x, y). |
| `pmodulo` | pmodulo(x, y): resto siempre positivo. Ej.: pmodulo(-1, 5) da 4 |
| `hypot` | hypot(x, y): raíz de x^2 + y^2 sin desbordar. |
| `power` | power(a, b): igual que a.^b |
| `gcd` | gcd(a, b): máximo común divisor. Ej.: gcd(12, 18) da 6 |
| `lcm` | lcm(a, b): mínimo común múltiplo. |
| `factorial` | factorial(n): n!; hasta 170. |
| `fact` | fact(n): igual que factorial. |
| `nchoosek` | nchoosek(n, k): números combinatorios. |
| `gamma` | gamma(x): función gamma (gamma(n+1) = n!). |
| `erf` | erf(x): función de error. |
| `isprime` | isprime(n): verdadero si n es primo. |
| `primes` | primes(n): los primos hasta n. Ej.: primes(20) |
| `factor` | factor(n): factores primos de n. Ej.: factor(360) da 2 2 2 3 3 5 |

### Matrices y vectores

| Función | Qué hace |
|---|---|
| `zeros` | zeros(n), zeros(f, c): matriz de ceros. |
| `ones` | ones(n), ones(f, c): matriz de unos. |
| `eye` | eye(n), eye(f, c): matriz identidad. |
| `rand` | rand(f, c): números aleatorios en [0,1). rand("seed", n) fija la semilla. |
| `randn` | randn(f, c): aleatorios con distribución normal (media 0, desviación 1). |
| `linspace` | linspace(a, b, n): n puntos igualmente espaciados (100 por omisión). |
| `logspace` | logspace(a, b, n): n puntos entre 10^a y 10^b. |
| `size` | size(A): [filas, columnas]; [f, c] = size(A); size(A, 1) o size(A, "r") filas; size(A, 2) o "c" columnas. |
| `length` | length(x): elementos de un vector, o letras de un texto. |
| `numel` | numel(x): cantidad de elementos. |
| `isempty` | isempty(x): verdadero si está vacío. |
| `isreal` | isreal(x): verdadero si no tiene parte imaginaria. |
| `isnan` | isnan(x): marca los valores que no son un número. |
| `isinf` | isinf(x): marca los infinitos. |
| `bool2s` | bool2s(b): pasa verdadero/falso a 1/0. |
| `matrix` | matrix(A, f, c): da otra forma a A leyendo por columnas. Ej.: matrix(1:6, 2, 3) |
| `diag` | diag(v): matriz diagonal; diag(A): diagonal de A. |
| `triu` | triu(A): parte triangular superior. |
| `tril` | tril(A): parte triangular inferior. |
| `repmat` | repmat(A, m, n): repite A en bloques. |
| `fliplr` | fliplr(A): invierte el orden de las columnas. |
| `flipud` | flipud(A): invierte el orden de las filas. |
| `transpose` | transpose(A): igual que A.'  |
| `find` | find(cond): posiciones donde la condición es cierta. Ej.: find(x > 3) |
| `sort` | sort(x): ordena de mayor a menor (como Scilab); sort(x, "g", "i") de menor a mayor; [s, k] = sort(x) da también las posiciones. |
| `gsort` | gsort(x): igual que sort(x). |
| `unique` | unique(x): valores distintos, ordenados. |

### Estadística y reducciones

| Función | Qué hace |
|---|---|
| `sum` | sum(A): suma de todos los elementos; sum(A, "r") por columnas; sum(A, "c") por filas. |
| `prod` | prod(A): producto de todos los elementos. |
| `mean` | mean(A): media. mean(A, "r") por columnas. |
| `median` | median(A): mediana. |
| `stdev` | stdev(A): desviación típica (con n-1). |
| `std` | std(A): igual que stdev. |
| `variance` | variance(A): varianza (con n-1). |
| `var` | var(A): igual que variance. |
| `max` | max(A): el mayor; [m, k] = max(A) con su posición; max(a, b) elemento a elemento. |
| `min` | min(A): el menor; [m, k] = min(A) con su posición; min(a, b) elemento a elemento. |
| `cumsum` | cumsum(v): suma acumulada. |
| `cumprod` | cumprod(v): producto acumulado. |
| `diff` | diff(v): diferencias entre elementos consecutivos. |
| `any` | any(x): verdadero si algún elemento no es cero. |
| `all` | all(x): verdadero si todos los elementos no son cero. |
| `dot` | dot(a, b): producto escalar. |
| `cross` | cross(a, b): producto vectorial de dos vectores de 3 componentes. |
| `trapz` | trapz(x, y): integral por trapecios de datos tabulados. |
| `correl` | correl(x, y): coeficiente de correlación de Pearson. |
| `cov` | cov(x, y): covarianza. |

### Álgebra lineal

| Función | Qué hace |
|---|---|
| `det` | det(A): determinante de una matriz cuadrada. |
| `trace` | trace(A): suma de la diagonal. |
| `inv` | inv(A): inversa; da error si la matriz es singular. |
| `rank` | rank(A): rango (por descomposición en valores singulares). |
| `pinv` | pinv(A): pseudoinversa de Moore-Penrose. |
| `cond` | cond(A): número de condición (cuanto más grande, peor condicionada la matriz). |
| `svd` | svd(A): valores singulares; [U, S, V] = svd(A) con A = U*S*V'. |
| `qr` | [Q, R] = qr(A): descomposición QR (Q ortogonal, R triangular). |
| `lu` | [L, U, P] = lu(A): descomposición LU con pivote, P*A = L*U. |
| `norm` | norm(x): norma 2 (euclídea); norm(x, 1), norm(x, "inf"), norm(A, "fro"). |
| `spec` | spec(A): autovalores (columna, quizá complejos); [V, D] = spec(A): autovectores y matriz diagonal (matrices simétricas o con autovalores reales distintos). |
| `eig` | eig(A): igual que spec(A). |

### Polinomios, ajuste e interpolación

| Función | Qué hace |
|---|---|
| `roots` | roots(p): raíces del polinomio de coeficientes p (de mayor a menor grado). Ej.: roots([1 -3 2]) da 1 y 2 |
| `poly` | poly(r): coeficientes del polinomio con raíces r (o el polinomio característico si r es una matriz cuadrada). |
| `polyval` | polyval(p, x): evalúa el polinomio p en x. |
| `polyder` | polyder(p): derivada del polinomio. |
| `polyint` | polyint(p): integral del polinomio (constante 0). |
| `conv` | conv(p, q): producto de dos polinomios. |
| `polyfit` | polyfit(x, y, n): ajuste por mínimos cuadrados de un polinomio de grado n; [p, r2] = polyfit(...) da también R^2. |
| `reglin` | [a, b, r2] = reglin(x, y): recta y = a*x + b por mínimos cuadrados. |
| `interp1` | interp1(x, y, xi, método): interpolación; método "linear", "spline" o "nearest". |

### Resolver ecuaciones, derivar, integrar y EDO

| Función | Qué hace |
|---|---|
| `fsolve` | fsolve(x0, f): resuelve f(x) = 0 desde el valor inicial x0 (número o vector: sistemas de ecuaciones). f es una función o un texto en x. Ej.: fsolve(1, "x^2-2") |
| `fzero` | fzero(f, [a b]): raíz de f en un intervalo donde cambia de signo (método de Brent); fzero(f, x0) la busca cerca de x0. |
| `fminbnd` | [x, fx] = fminbnd(f, a, b): mínimo de f en [a, b]. |
| `fmaxbnd` | [x, fx] = fmaxbnd(f, a, b): máximo de f en [a, b]. |
| `extremos` | extremos(f, a, b): todos los máximos y mínimos locales en [a, b]; cada fila es [x, f(x), tipo] con tipo -1 mínimo y +1 máximo. |
| `derivative` | derivative(f, x): derivada numérica en x (derivative(f, x, 2) para la segunda). |
| `intg` | intg(a, b, f): integral definida de f entre a y b (Gauss-Kronrod adaptativo). Admite %inf en los límites. |
| `integral` | integral(f, a, b): igual que intg pero con la función primero. |
| `integrate` | integrate("x^2", "x", 0, 1): integral de una expresión en la variable dada. |
| `ode` | ode(y0, t0, t, f): resuelve y' = f(t, y) (Runge-Kutta 4/5 adaptativo) y da las columnas de y en los instantes t. Ej.: ode(1, 0, 0:0.5:2, "y") |

### Texto, entrada y salida, sistema

| Función | Qué hace |
|---|---|
| `deff` | deff("y=f(x)", "x^2+1"): define una función a partir de un texto. |
| `disp` | disp(x): muestra un valor sin nombre. |
| `printf` | printf(formato, ...): escribe con formato (%d %f %g %e %s). Ej.: printf("%d\n", 5) |
| `mprintf` | mprintf: igual que printf. |
| `sprintf` | sprintf(formato, ...): devuelve el texto formateado. |
| `msprintf` | msprintf: igual que sprintf. |
| `string` | string(x): pasa un número a texto. |
| `rat` | rat(x): el número como fracción en texto. Ej.: rat(0.75) da 3/4 |
| `upper` | upper(texto): a mayúsculas. |
| `lower` | lower(texto): a minúsculas. |
| `part` | part(texto, posiciones): letras de un texto. |
| `strrep` | strrep(texto, buscar, poner): sustituye texto. |
| `strcat` | strcat(a, b, ...): une textos. |
| `evstr` | evstr("2+3"): evalúa un texto como expresión. |
| `execstr` | execstr(texto): ejecuta órdenes guardadas en un texto. |
| `exec` | exec("archivo.sce"): ejecuta un script. |
| `error` | error("mensaje"): detiene la ejecución con un error. |
| `warning` | warning("mensaje"): muestra un aviso. |
| `clear` | clear x y: borra variables (sin argumentos, todas). |
| `clc` | clc: limpia la pantalla (en la ventana). |
| `who` | who: lista las variables. |
| `exists` | exists("x"): verdadero si la variable existe. |
| `isdef` | isdef("x"): verdadero si x es una variable o función. |
| `quit` | quit: sale de Coruja. |
| `exit` | exit: sale de Coruja. |
| `nargin` | nargin: dentro de una función, cuántos argumentos recibió. |
| `nargout` | nargout: dentro de una función, cuántos resultados se piden. |
| `format` | format(n): cifras al mostrar (2 a 17); format("frac"): mostrar fracciones; format("decimal") las quita; format("long") 16 cifras. |
| `tic` | tic: pone en marcha el cronómetro. |
| `toc` | toc: segundos desde tic. |
| `help` | help nombre: ayuda de una función. help sin nombre da un resumen. |
| `ayuda` | ayuda nombre: igual que help. |
| `apropos` | apropos texto: busca funciones por nombre o descripción. |

### Gráficos

| Función | Qué hace |
|---|---|
| `plot` | plot(x, y, "r--"): dibuja una curva (estilo opcional: color r g b k m c y; marca o x s; línea -- o :). plot(y) usa 1, 2, 3... como x. |
| `plot2d` | plot2d(x, y): igual que plot. |
| `fplot` | fplot(f, [a b]): dibuja la función f (nombre o texto en x) en el intervalo, con zoom en la ventana. |
| `fplot2d` | fplot2d(x, f): dibuja f en los puntos x. |
| `clf` | clf: borra el gráfico. |
| `xdel` | xdel: borra el gráfico. |
| `xtitle` | xtitle(título, etiqueta_x, etiqueta_y): títulos del gráfico. |
| `title` | title(texto): título del gráfico. |
| `xlabel` | xlabel(texto): etiqueta del eje x. |
| `ylabel` | ylabel(texto): etiqueta del eje y. |
| `legend` | legend("a", "b"): nombres de las curvas. |
| `grid` | grid on / grid off: rejilla del gráfico. |
| `xgrid` | xgrid: rejilla del gráfico. |
| `axis` | axis([xmin xmax ymin ymax]): fija los límites; axis("auto") los suelta. |
| `marcar` | marcar(x, y, "texto"): marca puntos (raíces, extremos) en el gráfico. |
| `xs2png` | xs2png(0, "archivo.png"): guarda el gráfico como PNG. |
| `hold` | hold on: los gráficos se acumulan siempre hasta clf. |
| `figure` | figure: sin efecto (hay una sola figura). |

### Unidades y constantes

| Función | Qué hace |
|---|---|
| `convertir` | convertir(valor, "de", "a"): cambia de unidad. Unidades: m km cm mm in ft yd mi kg g lb oz s min h d l ml gal m2 ha acre km/h mph kn Pa bar atm psi J kJ cal kWh W kW hp rad deg N lbf C K F ... Ej.: convertir(100, "km/h", "mph") |
| `constante` | constante("c"): constante física (c g G h hbar kB NA e me mp R sigma eps0 mu0 ...). constante() las lista. |

## Métodos numéricos y su precisión

| Problema | Método | Precisión que se comprueba (h624) |
|---|---|---|
| `A\b` cuadrada | LU con pivote parcial; avisa si la matriz está casi singular | 1e-12 (matriz 3x3), 1e-8 en Hilbert 4x4 |
| `A\b` rectangular, `polyfit`, `pinv` | pseudoinversa por SVD de Jacobi por un lado (rango incompleto y subdeterminados dan la solución de norma mínima) | 1e-11 |
| `spec(A)` | Hessenberg de Householder y QR complejo con desplazamiento de Wilkinson (simétricas: Jacobi, con autovectores) | 1e-12 |
| `roots(p)` | autovalores de la matriz compañera | 1e-9 a 1e-12 (las raíces dobles pierden la mitad de las cifras, como siempre) |
| `fsolve`, `fzero` | Newton con derivada numérica y amortiguación; si falla, busca un cambio de signo y aplica Brent; con un intervalo, Brent | 1e-9 / 1e-12 |
| sistemas no lineales | Newton con Jacobiano por diferencias centrales y búsqueda de línea | 1e-8 |
| `intg`, `integral`, `integrate` | Gauss-Kronrod 7-15 adaptativo (hasta 1500 subintervalos); `%inf` por cambio de variable | 1e-9 (1e-6 con singularidades `1/sqrt(x)`, `log(x)` en el extremo) |
| `derivative` | diferencias centrales con extrapolación de Richardson (orden 1 y 2) | 1e-8 y 1e-5 |
| `fminbnd`, `extremos` | rejilla y Brent; la posición del extremo tiene unas 1e-8 de precisión, su valor la de la máquina | 1e-7 |
| `ode` | Dormand-Prince 5(4) con paso adaptativo (rtol 1e-10, atol 1e-12; `ode(y0, t0, t, rtol, atol, f)`) | 1e-8 frente a la solución analítica |

## Gráficos

`plot(x, y, "r--")` (color `b r g k m c y`, marcas `o x s`, línea `--` o `:`), `plot(y)`, `plot(x, matriz)` (una curva por columna), `fplot(f, [a b])`,
`clf`, `xtitle(título, x, y)`, `legend("a", "b")`, `grid on/off`, `axis([x0 x1 y0 y1])`, `marcar(x, y, "texto")` (puntos destacados, como las raíces) y
`xs2png(0, "g.png")`. Los gráficos se acumulan hasta `clf`. En la ventana, las curvas de `fplot` se vuelven a muestrear en el intervalo visible al hacer zoom.

## Diferencias con Scilab

1. `sort` y `gsort` ordenan de mayor a menor por omisión (como Scilab); `sort(x, "g", "i")` de menor a mayor. `mod` es `modulo` (con el signo del dividendo); `pmodulo` da siempre positivo.
2. Los polinomios son **vectores de coeficientes de mayor a menor grado** (`roots`, `polyval`, `polyfit`, `conv`...), no el tipo polinomio. `poly(r)` devuelve los coeficientes.
3. No hay matrices de textos, estructuras, listas ni `try/catch`; una fila de textos dentro de `[ ]` se une en un solo texto.
4. Los complejos admiten aritmética, producto de matrices y las funciones elementales; `inv`, `det`, `\` y `spec` son reales.
5. `size`, `find`, `max`... siguen a Scilab (por columnas); `max(A)` es el mayor de todos, `max(A, "r")` por columnas, `max(A, "c")` por filas.
6. Los números aleatorios son un xorshift de 64 bits (`rand("seed", n)` fija la semilla): no coinciden con los de Scilab.

## Estructura del código

`userland/coruja/numerico.c` (algoritmos puros) y `motor.c` (intérprete, funciones integradas y tabla de ayuda) solo usan la libc; `tests/coruja_unidad.c` los compila en el PC.
`userland/programas/coruja.c` es el programa, `coruja_gui.h` la ventana y `coruja_trazado.h` el dibujo de curvas (también lo usa `xs2png`). Se compila con la
libc común y la x87 (`CORUJA_CFLAGS` en el Makefile) y va a `/apps/bin`. Código propio, GPL-3.0-only; no hay código de terceros.
