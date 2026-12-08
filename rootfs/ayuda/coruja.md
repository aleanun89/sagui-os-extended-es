<!-- categoria: Juegos y aplicaciones; orden: 34; titulo: Coruja (calculadora avanzada) -->
# Coruja: calculadora avanzada de resolución de problemas

**Coruja** (`/apps/bin/coruja`, en **Inicio > Accesorios > Coruja (calculadora avanzada)**) resuelve ecuaciones, sistemas de ecuaciones, integrales, derivadas, ecuaciones diferenciales
y regresiones, y dibuja funciones. Su sintaxis se parece a la de **Scilab**, pero es mucho más sencilla y pequeña. La Calculadora de siempre sigue en su sitio para las cuentas rápidas;
Coruja es para cuando el problema tiene incógnitas, matrices o curvas.

    coruja              consola interactiva (help, quit)
    coruja -g           la ventana (Consola, Resolver y Gráfico)
    coruja prueba.sce   ejecuta un script
    coruja -e "roots([1 -3 2])"   ejecuta una orden y sigue (sin archivo, termina)

## El manual

1. [Primeros pasos](coruja-primeros-pasos.md): abrirla, la ventana pestaña a pestaña, la sintaxis con ejemplos y los atajos de teclado.
2. [Resolver paso a paso](coruja-resolver.md): el asistente de la pestaña Resolver, tipo de problema a tipo de problema, con un ejemplo resuelto de cada uno.
3. [Gráficos](coruja-graficos.md): `plot`, `fplot`, zoom, desplazamiento, puntos marcados y exportar a PNG.
4. [Todas las funciones](coruja-funciones.md): una a una, con su forma, qué hace y un ejemplo con su resultado.
5. [Problemas completos](coruja-ejemplos.md): física, ingeniería, finanzas y un script `.sce` comentado.
6. [Errores frecuentes, diferencias con Scilab y atajos](coruja-referencia.md).

## En dos minutos

    2+3*4                       números reales y complejos: sqrt(-4), (1+2*%i)*(3-%i), %pi, %e
    A = [2 1; 1 3]              matrices; rangos 1:0.5:3; A'  .*  ./  .^  A\b  A(2,:)  A($)
    x = A\[3;5]                 sistema lineal
    roots([1 -6 11 -6])         raíces de un polinomio (coeficientes de mayor a menor grado)
    fsolve(1, "x^3-2*x-5")      ecuación f(x) = 0 desde un valor inicial
    intg(0, %pi, "sin(x)")      integral definida
    ode(1, 0, 0:0.5:2, "-2*y")  ecuación diferencial y' = f(t, y)
    fplot("sin(x)/x", [-10 10]) dibuja una función

`help nombre` explica cualquier función en la consola; en la ventana, el botón **Ayuda** o **F1** abre este manual.
