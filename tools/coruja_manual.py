#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""coruja_manual.py - genera rootfs/ayuda/coruja-funciones.md (D626).

La lista de funciones y su ayuda corta salen de la tabla del motor (userland/coruja/motor.c), la misma que usa
`help nombre`; los resultados de los ejemplos se calculan ejecutando el propio motor compilado en el PC. Así el
manual y la ayuda de la consola no se desfasan. Uso: tools/coruja_manual.py [--comprobar]  (con --comprobar no
escribe: sale con 1 si el archivo no está al día)."""
import os
import re
import subprocess
import sys
import tempfile

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SALIDA = os.path.join(RAIZ, "rootfs", "ayuda", "coruja-funciones.md")

GRUPOS = [
    ("Aritmética y funciones matemáticas", "Trabajan elemento a elemento sobre números y matrices; las que lo admiten aceptan complejos.",
     "sin cos tan asin acos atan atan2 sinh cosh tanh asinh acosh atanh sec csc cot grados radianes exp log ln log10 log2 sqrt cbrt abs real imag conj angle arg complex "
     "floor ceil round fix int sign modulo mod pmodulo hypot power gcd lcm factorial fact nchoosek gamma erf isprime primes factor"),
    ("Matrices y vectores", "Construir, cambiar de forma, buscar y ordenar. Las matrices se guardan por columnas, como en Scilab.",
     "zeros ones eye rand randn linspace logspace size length numel isempty isreal isnan isinf bool2s matrix diag triu tril repmat fliplr flipud transpose find sort gsort unique"),
    ("Estadística y reducciones", "Sin segundo argumento actúan sobre todos los elementos; con `\"r\"` (o 1) por columnas y con `\"c\"` (o 2) por filas.",
     "sum prod mean median stdev std variance var max min cumsum cumprod diff any all dot cross trapz correl cov"),
    ("Álgebra lineal", "Para sistemas, `A\\b` es lo habitual; estas funciones dan más información sobre la matriz.",
     "det trace inv rank pinv cond svd qr lu norm spec eig"),
    ("Polinomios, regresión e interpolación", "Un polinomio es un vector con los coeficientes de mayor a menor grado: `[1 -3 2]` es x^2 - 3x + 2.",
     "roots poly polyval polyder polyint conv polyfit reglin interp1"),
    ("Ecuaciones, cálculo y ecuaciones diferenciales", "Las funciones se pasan por su nombre (`f`) o como texto en `x` (`\"x^2-2\"`); en `ode`, en `t` e `y`.",
     "fsolve fzero fminbnd fmaxbnd extremos derivative intg integral integrate ode"),
    ("Gráficos", "Los gráficos se acumulan hasta `clf`. En la ventana se ven en la pestaña Gráfico.",
     "plot plot2d fplot fplot2d clf xdel xtitle title xlabel ylabel legend grid xgrid axis marcar xs2png hold figure"),
    ("Unidades y constantes", "", "convertir constante"),
    ("Formato, texto y programación", "Mostrar resultados, formatear texto, definir funciones y controlar la sesión.",
     "format rat disp printf mprintf sprintf msprintf string upper lower part strrep strcat evstr execstr exec deff error warning clear clc who exists isdef nargin nargout tic toc quit exit help ayuda apropos"),
]

EJ = {
    "sin": "sin(%pi/6)", "cos": "cos(0)", "tan": "tan(%pi/4)", "asin": "asin(0.5)", "acos": "acos(0.5)", "atan": "atan(1)", "atan2": "atan2(1, -1)",
    "sinh": "sinh(1)", "cosh": "cosh(1)", "tanh": "tanh(1)", "asinh": "asinh(1)", "acosh": "acosh(2)", "atanh": "atanh(0.5)", "sec": "sec(0)", "csc": "csc(%pi/2)",
    "cot": "cot(%pi/4)", "grados": "grados(%pi)", "radianes": "radianes(90)", "exp": "exp(1)", "log": "log(%e^2)", "ln": "ln(10)", "log10": "log10(1000)", "log2": "log2(8)",
    "sqrt": "sqrt(-4)", "cbrt": "cbrt(-27)", "abs": "abs(3+4*%i)", "real": "real(2+3*%i)", "imag": "imag(2+3*%i)", "conj": "conj(2+3*%i)", "angle": "angle(1+%i)",
    "arg": "arg(-1)", "complex": "complex(3, 4)", "floor": "floor(-2.5)", "ceil": "ceil(2.1)", "round": "round(2.5)", "fix": "fix(-2.7)", "int": "int(2.7)", "sign": "sign(-5)",
    "modulo": "modulo(-7, 3)", "mod": "mod(10, 4)", "pmodulo": "pmodulo(-7, 3)", "hypot": "hypot(3, 4)", "power": "power(2, 10)", "gcd": "gcd(12, 18)", "lcm": "lcm(4, 6)",
    "factorial": "factorial(5)", "fact": "fact(10)", "nchoosek": "nchoosek(5, 2)", "gamma": "gamma(5)", "erf": "erf(1)", "isprime": "isprime(97)", "primes": "primes(30)",
    "factor": "factor(360)",
    "zeros": "zeros(2, 3)", "ones": "ones(2)", "eye": "eye(3)", "rand": "rand(\"seed\", 1); size(rand(2, 3))", "randn": "size(randn(3, 2))", "linspace": "linspace(0, 1, 5)",
    "logspace": "logspace(0, 3, 4)", "size": "size([1 2 3; 4 5 6])", "length": "length(1:7)", "numel": "numel(ones(3, 4))", "isempty": "isempty([])", "isreal": "isreal(1+%i)",
    "isnan": "isnan([1 %nan 3])", "isinf": "isinf([1 %inf])", "bool2s": "bool2s([1 2 3] > 1)", "matrix": "matrix(1:6, 2, 3)", "diag": "diag([1 2 3])", "triu": "triu([1 2; 3 4])",
    "tril": "tril([1 2; 3 4])", "repmat": "repmat([1 2], 2, 2)", "fliplr": "fliplr(1:4)", "flipud": "flipud([1; 2; 3])", "transpose": "transpose([1 2 3])",
    "find": "find([0 1 0 1 1])", "sort": "sort([3 1 2])", "gsort": "gsort([3 1 2], \"g\", \"i\")", "unique": "unique([3 1 3 2 1])",
    "sum": "sum([1 2; 3 4], \"r\")", "prod": "prod(1:5)", "mean": "mean([1 2 3 4])", "median": "median([5 3 1 4])", "stdev": "stdev([2 4 4 4 5 5 7 9])", "std": "std([1 2 3 4])",
    "variance": "variance([1 2 3 4])", "var": "var([2 4 6])", "max": "[m, k] = max([3 9 2])", "min": "min([4 2 8])", "cumsum": "cumsum(1:5)", "cumprod": "cumprod(1:5)",
    "diff": "diff([1 4 9 16])", "any": "any([0 0 1])", "all": "all([1 1 0])", "dot": "dot([1 2 3], [4 5 6])", "cross": "cross([1 0 0], [0 1 0])",
    "trapz": "trapz(0:0.5:2, (0:0.5:2).^2)", "correl": "correl([1 2 3 4], [2 4 6 9])", "cov": "cov([1 2 3], [1 2 3])",
    "det": "det([1 2; 3 4])", "trace": "trace([1 2; 3 4])", "inv": "inv([1 2; 3 4])", "rank": "rank([1 2; 2 4])", "pinv": "pinv([1 2; 2 4])", "cond": "cond([1 2; 3 4])",
    "svd": "svd([3 0; 0 4])", "qr": "[Q, R] = qr([1 2; 3 4]); disp(round(abs(R)*1000)/1000)", "lu": "[L, U, P] = lu([4 3; 6 3]); disp(U)", "norm": "norm([3 4])",
    "spec": "spec([2 1; 1 2])", "eig": "eig([0 1; -1 0])",
    "roots": "roots([1 -6 11 -6])", "poly": "poly([1 2 3])", "polyval": "polyval([1 2 3], 2)", "polyder": "polyder([1 2 3])", "polyint": "polyint([3 2 1])",
    "conv": "conv([1 1], [1 -1])", "polyfit": "polyfit([0 1 2 3], [1 3 7 13], 2)", "reglin": "[a, b] = reglin([1 2 3 4], [3 5 7 9])", "interp1": "interp1([1 2 3], [10 20 30], 2.5)",
    "fsolve": "fsolve(1, \"x^2-2\")", "fzero": "fzero(\"cos(x)-x\", [0 1])", "fminbnd": "[x, fx] = fminbnd(\"(x-2)^2+1\", 0, 5)", "fmaxbnd": "[x, fx] = fmaxbnd(\"sin(x)\", 0, 3)",
    "extremos": "extremos(\"x^3-3*x\", -3, 3)", "derivative": "derivative(\"x^3\", 2)", "intg": "intg(0, %pi, \"sin(x)\")", "integral": "integral(\"exp(x)\", 0, 1)",
    "integrate": "integrate(\"x^2\", \"x\", 0, 3)", "ode": "ode(1, 0, [0 1 2], \"y\")",
    "plot": "plot(1:5, [1 4 9 16 25], \"r--o\")", "plot2d": "plot2d(1:3, [2 4 8])", "fplot": "fplot(\"sin(x)/x\", [-10 10])", "fplot2d": "fplot2d(0:0.1:1, \"x^2\")", "clf": "clf()",
    "xdel": "xdel()", "xtitle": "xtitle(\"Mi gráfico\", \"x\", \"y\")", "title": "title(\"Seno\")", "xlabel": "xlabel(\"tiempo (s)\")", "ylabel": "ylabel(\"altura (m)\")",
    "legend": "legend(\"datos\", \"ajuste\")", "grid": "grid off", "xgrid": "xgrid()", "axis": "axis([0 10 -1 1])", "marcar": "marcar(2, 0, \"raíz\")", "xs2png": "xs2png(0, \"/tmp/grafico.png\")",
    "hold": "hold on", "figure": "figure()",
    "convertir": "convertir(100, \"km/h\", \"mph\")", "constante": "constante(\"c\")",
    "format": "format(\"frac\"); 0.75", "rat": "rat(0.125)", "disp": "disp([1 2; 3 4])", "printf": "printf(\"%5.2f y %d\\n\", %pi, 42)", "mprintf": "mprintf(\"%g\\n\", 0.5)",
    "sprintf": "sprintf(\"%d-%d\", 3, 4)", "msprintf": "msprintf(\"%.1f\", 2.25)", "string": "string(3.5)", "upper": "upper(\"hola\")", "lower": "lower(\"HOLA\")", "part": "part(\"coruja\", 1:3)",
    "strrep": "strrep(\"a-b-c\", \"-\", \"+\")", "strcat": "strcat(\"uno\", \"dos\")", "evstr": "evstr(\"2+3\")", "execstr": "execstr(\"z = 7; disp(z)\")", "exec": "exec(\"/tmp/prueba.sce\")",
    "deff": "deff(\"y=f(x)\", \"x^2+1\"); f(3)", "error": "error(\"algo falló\")", "warning": "warning(\"cuidado\")", "clear": "a = 1; clear a; exists(\"a\")", "clc": "clc",
    "who": "a = 1; who", "exists": "a = 1; exists(\"a\")", "isdef": "isdef(\"sin\")", "nargin": "function y = f(a, b), y = nargin; endfunction; f(1, 2)",
    "nargout": "function y = f(), y = nargout; endfunction; f()", "tic": "tic", "toc": "tic; t = toc; t >= 0", "quit": "quit", "exit": "exit", "help": "help sqrt", "ayuda": "ayuda sqrt",
    "apropos": "apropos(\"integral\")",
}
SIN_SALIDA = {"plot", "plot2d", "fplot", "fplot2d", "clf", "xdel", "xtitle", "title", "xlabel", "ylabel", "legend", "grid", "xgrid", "axis", "marcar", "xs2png", "hold", "figure",
              "exec", "quit", "exit", "clc", "tic", "error", "warning"}


def tabla():
    s = open(os.path.join(RAIZ, "userland", "coruja", "motor.c"), encoding="utf-8").read()
    i = s.index("const builtin_t motor_builtins[]")
    filas = re.findall(r'\{ "([^"]+)", (\d+), (-?\d+), bi_\w+, "((?:[^"\\]|\\.)*)" \},', s[i:])
    return {n: (int(a), int(b), h.replace('\\"', '"').replace("\\\\", "\\")) for n, a, b, h in filas}


def compilar():
    exe = os.path.join(tempfile.gettempdir(), "coruja_manual_motor")
    r = subprocess.run(["gcc", "-O1", "-I", os.path.join(RAIZ, "userland", "coruja"), "-o", exe, os.path.join(RAIZ, "tests", "coruja_unidad.c"),
                        os.path.join(RAIZ, "userland", "coruja", "motor.c"), os.path.join(RAIZ, "userland", "coruja", "numerico.c"), "-lm"], capture_output=True, text=True)
    if r.returncode:
        sys.exit(r.stderr)
    return exe


def ejecutar(exe, orden):
    r = subprocess.run([exe, "-s"], input=orden + "\n", capture_output=True, text=True, timeout=60)
    sal = r.stdout.strip("\n")
    sal = re.sub(r"\n\n+", "\n", sal)
    return sal


def generar():
    tb = tabla()
    exe = compilar()
    out = ["<!-- categoria: Juegos y aplicaciones; orden: 35; titulo: Coruja: todas las funciones -->",
           "# Coruja: todas las funciones", "",
           "Este manual lo genera `tools/coruja_manual.py` a partir de la propia tabla de funciones de Coruja: lo que lees aquí es lo que `help nombre` da en la consola,",
           "con un ejemplo y su resultado real. Vuelve al [índice de Coruja](coruja.md). Cada función admite matrices donde tiene sentido; `ans` guarda el último resultado.", ""]
    usados = set()
    for titulo, intro, nombres in GRUPOS:
        out += [f"## {titulo}", ""]
        if intro:
            out += [intro, ""]
        for n in nombres.split():
            usados.add(n)
            a, b, h = tb[n]
            out += [f"### `{n}`", "", h, ""]
            ej = EJ[n]
            res = "" if n in SIN_SALIDA else ejecutar(exe, ej)
            out += ["```", f"--> {ej}"] + ([res] if res else []) + ["```", ""]
    falta = set(tb) - usados
    if falta:
        sys.exit("funciones sin grupo en el manual: " + ", ".join(sorted(falta)))
    return "\n".join(out) + "\n"


if __name__ == "__main__":
    txt = generar()
    if "--comprobar" in sys.argv:
        actual = open(SALIDA, encoding="utf-8").read() if os.path.exists(SALIDA) else ""
        sys.exit(0 if actual == txt else 1)
    open(SALIDA, "w", encoding="utf-8").write(txt)
    print("escrito", SALIDA)
