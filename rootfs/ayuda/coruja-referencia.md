<!-- categoria: Juegos y aplicaciones; orden: 40; titulo: Coruja: errores, diferencias con Scilab y referencia -->
# Coruja: errores frecuentes, diferencias con Scilab y referencia

Vuelve al [índice de Coruja](coruja.md).

## Mensajes de error frecuentes

Los errores salen en español, con la línea en los scripts. Esto significan los más habituales:

| Mensaje | Qué significa y qué hacer |
|---|---|
| `dimensiones incompatibles en «*»: 1x3 y 1x3` | las matrices no casan para multiplicarse: el número de columnas de la izquierda debe ser el de filas de la derecha (¿querías `.*` o un `'`?). Igual con `+`, `.*`... |
| `variable o función no definida: xx` | no existe esa variable ni función; mira la ortografía (`who` lista las variables, `apropos texto` busca funciones) |
| `índice fuera de rango: 5 (la matriz 1x3 tiene 3 elementos)` | pides un elemento que no existe; los índices van de 1 al tamaño (usa `$` para el último) |
| `el índice debe ser positivo (los índices empiezan en 1)` | `x(0)` no existe en Scilab; el primero es `x(1)` |
| `la matriz es singular: ...` | `A\b` o `inv(A)` con determinante 0; el sistema no tiene solución única (mira `rank(A)` y `det(A)`) |
| `la matriz debe ser cuadrada` | `det`, `inv`, `spec`... solo para cuadradas |
| `fsolve: no se encontró una solución cerca de ...` | Newton no converge desde ese valor inicial: prueba otro, o `fzero(f, [a b])` con un intervalo donde f cambie de signo |
| `fzero: f(a) y f(b) tienen el mismo signo` | no hay seguridad de raíz en el intervalo; dibuja la función con `fplot` y elige otro |
| `integral: no converge ... singularidad` | la función no es integrable con esa tolerancia en el intervalo (un salto o una singularidad); divide el intervalo en tramos |
| `ode: el paso se vuelve demasiado pequeño` | la solución explota (por ejemplo `y' = y^2` cerca de su infinito) o el problema es rígido |
| `no se puede dar forma 4x2 a 6 elementos` | `matrix(A, f, c)` necesita f por c igual al número de elementos |
| `línea 3: falta «]»` / `símbolo inesperado` | error de sintaxis: un paréntesis o corchete sin cerrar, un operador sin operando |
| `se superó el límite de ... pasos de ejecución` | un bucle que no termina; revisa la condición del `while` |
| `la función f devolvió un número complejo` | la función da un complejo donde se esperaba un real (`log` o `sqrt` de un negativo) |
| `recursión demasiado profunda` | una función se llama a sí misma sin condición de parada |
| `la variable de salida «y» de f no tiene valor` | la función no asigna su resultado: falta `y = ...` dentro |

## Diferencias con Scilab

1. `sort` y `gsort` ordenan de **mayor a menor** por omisión (como Scilab); `sort(x, "g", "i")` de menor a mayor. `mod` es `modulo` (signo del dividendo); `pmodulo` da siempre positivo.
2. Los **polinomios** son vectores con los coeficientes de mayor a menor grado (`roots`, `polyval`, `polyfit`, `conv`...), no el tipo polinomio de Scilab. `poly(r)` devuelve los coeficientes.
3. No hay **matrices de textos**, estructuras, listas ni `try/catch`: una fila de textos dentro de `[ ]` se une en un solo texto.
4. Los **complejos** admiten aritmética, producto de matrices y las funciones elementales; `inv`, `det`, `\` y `spec` son solo reales.
5. Los **autovectores** (`[V, D] = spec(A)`) se calculan para matrices simétricas o con autovalores reales distintos.
6. Un error de **sintaxis** en un script se detecta antes de ejecutar nada; en Scilab las líneas anteriores sí se ejecutan.
7. Los **números aleatorios** no coinciden con los de Scilab (`rand("seed", n)` fija la semilla).
8. Los **gráficos** son una sola figura que se acumula hasta `clf`; no hay subgráficos ni 3D. `plot` y `plot2d` hacen lo mismo.
9. Se muestran 10 cifras (`format(n)` las cambia) y los enteros sin punto decimal.
10. Lo que **sobra**: `fminbnd`, `fmaxbnd`, `extremos`, `marcar`, `convertir`, `constante` y `rat` son de Coruja.

## Referencia rápida de operadores

| Operador | Significado |
|---|---|
| `+ - * /` | suma, resta, producto (de matrices), división |
| `\` | `A\b` resuelve `A x = b` |
| `.* ./ .^` | elemento a elemento |
| `^` | potencia (matriz cuadrada elevada a un entero) |
| `'` y `.'` | traspuesta (conjugada y simple) |
| `a:p:b` | rango de a a b con paso p |
| `== ~= <> < > <= >=` | comparaciones |
| `& \| ~` | y, o, no |

El manual de cada función está en [Todas las funciones](coruja-funciones.md), los asistentes en [Resolver paso a paso](coruja-resolver.md) y los dibujos en [Gráficos](coruja-graficos.md).
