<!-- categoria: Juegos y aplicaciones; orden: 39; titulo: Coruja: problemas completos -->
# Coruja: problemas completos

Vuelve al [índice de Coruja](coruja.md). Todos los resultados de esta página son los que da Coruja; pruébalos copiando las líneas en la consola.

## Física: tiro parabólico

Un proyectil sale a 20 m/s con un ángulo de 35 grados. ¿Cuánto tarda en caer, hasta dónde llega y qué altura alcanza?

    v0 = 20; ang = 35*%pi/180; g = 9.81;
    t_vuelo = 2*v0*sin(ang)/g          // 2.33874184 s
    alcance = v0^2*sin(2*ang)/g        // 38.31570319 m
    hmax = (v0*sin(ang))^2/(2*g)       // 6.707236052 m

## Física: caída con rozamiento (ecuación diferencial)

Un cuerpo cae con v' = 9.81 - 0.5 v. Su velocidad cada segundo, desde el reposo:

    t = linspace(0, 5, 6);
    v = ode(0, 0, t, "9.81 - 0.5*y")   // 0, 7.72, 12.40, 15.24, 16.96, 18.01 m/s  (tiende a 19.62)
    plot(t, v, "bo-"); xtitle("Velocidad", "t (s)", "v (m/s)")

## Ingeniería: un circuito de tres mallas

Las corrientes cumplen un sistema lineal `A I = b` (leyes de Kirchhoff):

    A = [10 -2 -3; -2 8 -1; -3 -1 6]; b = [12; 0; 6];
    I = A\b                            // 1.98895, 0.76243, 2.12155 A
    norm(A*I - b)                      // el residuo, cercano a cero

## Ingeniería: una viga apoyada

El momento flector de una viga de 4 m con carga uniforme de 5 kN/m es `M(x) = w x (L - x) / 2`:

    L = 4; w = 5;
    x = linspace(0, L, 5);
    M = w*x.*(L-x)/2                   // 0, 7.5, 10, 7.5, 0
    extremos("5*x*(4-x)/2", 0, 4)      // el máximo: x = 2, M = 10 kN m

## Finanzas: la cuota de un préstamo

Préstamo de 10 000 al 5 % anual a 60 meses:

    P = 10000; r = 0.05/12; n = 60;
    cuota = P*r/(1-(1+r)^(-n))         // 188.7123364 al mes

¿A qué tipo mensual la cuota sería de 200? Se resuelve la ecuación en el tipo `x`:

    tasa = fsolve(0.01, "10000*x/(1-(1+x)^(-60)) - 200")   // 0.006183413161  (7.42 % anual)

## Finanzas: cuánto tarda en duplicarse

    anios = log(2)/log(1.04)           // 17.67 años al 4 % anual

## Datos: una recta de ajuste

    x = [1 2 3 4 5 6]; y = [2.1 3.9 6.2 7.8 10.1 12.2];
    [p, r2] = polyfit(x, y, 1)         // p = 2.02 -0.02,  R^2 = 0.9982
    plot(x, y, "bo"); fplot("2.02*x - 0.02", [1 6]);

## Cálculo: derivadas, integrales y extremos

    derivative("x^3-2*x", 2)           // 10
    derivative("x^3-2*x", 2, 2)        // 12
    intg(0, 1, "exp(-x^2)")            // 0.7468241328
    extremos("x^3-3*x", -3, 3)         // máximo en x = -1 (f = 2), mínimo en x = 1 (f = -2)
    spec([2 1 0; 1 3 1; 0 1 4])        // autovalores 1.267949, 3 y 4.732051

## Un script comentado (`orbita.sce`)

Guárdalo con el Editor de texto y ejecútalo con `coruja orbita.sce`:

    // Oscilador sin rozamiento: y'' = -y como sistema de primer orden
    // y(1) = posición, y(2) = velocidad
    t = linspace(0, 4*%pi, 200);          // dos periodos
    y = ode([1; 0], 0, t, "[y(2); -y(1)]");

    // La posición debe ser cos(t): comparamos
    error_max = max(abs(y(1, :) - cos(t)))
    printf("error máximo = %.2e\n", error_max);

    // Energía: 1/2 (x^2 + v^2) debe valer 0.5 siempre
    energia = 0.5*(y(1, :).^2 + y(2, :).^2);
    printf("energía mín %.6f, máx %.6f\n", min(energia), max(energia));

    // Cuándo pasa la posición por cero por primera vez
    t0 = fzero("cos(x)", [0 3])           // pi/2 = 1.570796327

    // Dibujo
    clf();
    plot(t, y(1, :), "b-", t, y(2, :), "r--");
    legend("posición", "velocidad");
    xtitle("Oscilador armónico", "t", "y");
    marcar(t0, 0, "primer cero");
    xs2png(0, "orbita.png");
