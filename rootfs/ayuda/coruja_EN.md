<!-- categoria: Juegos y aplicaciones; orden: 34; titulo: Coruja (advanced calculator) -->
# Coruja: advanced problem-solving calculator

**Coruja** (`/apps/bin/coruja`, in **Start > Accessories > Coruja (calculadora avanzada)**) solves equations, systems of equations, integrals, derivatives, differential equations and regressions, and plots
functions. Its syntax is close to **Scilab**'s, but much simpler and smaller. The classic Calculator stays where it was for quick sums; Coruja is for when the problem has unknowns, matrices or curves.

    coruja              interactive console (help, quit)
    coruja -g           the window (Console, Solve and Graph tabs)
    coruja test.sce     runs a script
    coruja -e "roots([1 -3 2])"   runs a command and continues (without a file, it ends)

**The full manual is in Spanish** (the function names and the examples are the same in every language); open it with the **Help (F1)** button in the window or with `ayuda coruja`:
[Primeros pasos](coruja-primeros-pasos.md), [Resolver](coruja-resolver.md), [Gráficos](coruja-graficos.md), [Funciones](coruja-funciones.md), [Ejemplos](coruja-ejemplos.md) and [Referencia](coruja-referencia.md).

## In two minutes

    2+3*4                       real and complex numbers: sqrt(-4), (1+2*%i)*(3-%i), %pi, %e
    A = [2 1; 1 3]              matrices; ranges 1:0.5:3; A'  .*  ./  .^  A\b  A(2,:)  A($)
    x = A\[3;5]                 linear system
    roots([1 -6 11 -6])         roots of a polynomial (coefficients from highest degree down)
    fsolve(1, "x^3-2*x-5")      equation f(x) = 0 from a starting value
    intg(0, %pi, "sin(x)")      definite integral
    ode(1, 0, 0:0.5:2, "-2*y")  differential equation y' = f(t, y)
    fplot("sin(x)/x", [-10 10]) plots a function

In the console, `help name` explains any function. In the window: **Console** (history, Tab completion, variable list), **Solve** (a guided assistant for ten kinds of problem, with the method used and the
equivalent commands) and **Graph** (mouse wheel zoom, drag to move, double click to fit, Save PNG).
