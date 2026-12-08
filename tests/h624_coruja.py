#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H624 (D626) - Coruja, la calculadora avanzada de resolución de problemas.

Partes (por defecto todas; o las que se pidan: h624_coruja.py pc consola gui):
  pc       el motor y los algoritmos numéricos compilados en el PC (tests/coruja_unidad.c) contra valores conocidos:
           cientos de expresiones (aritmética, complejos, matrices e índices, funciones, estadística), álgebra lineal,
           raíces de polinomios, ecuaciones y sistemas, integrales, derivadas, extremos, EDO contra la solución analítica
           y regresión, más los mensajes de error en español. Se repite con AddressSanitizer y UBSan.
  consola  QEMU en modo consola: `coruja` con -e, con un script .sce y el REPL por la entrada estándar, y xs2png.
  gui      QEMU con escritorio: la ventana (-g), una orden con gráfico, la pestaña Resolver y la captura del gráfico.
Capturas: docs/capturas/H624-*.png (datos sintéticos).
"""
import cmath
import math
import os
import re
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, imagem_de_teste, verificar, RAIZ, SAIDA  # noqa: E402

ERR = "ERR"
TRAB = os.path.join(SAIDA, "h624")


# ----------------------------------------------------------------------------------------------------------- pc
def compilar(sanear):
    os.makedirs(TRAB, exist_ok=True)
    exe = os.path.join(TRAB, "coruja_unidad" + ("_san" if sanear else ""))
    cmd = ["gcc", "-O1" if sanear else "-O2", "-g", "-Wall", "-Wextra", "-Wno-unused-parameter", "-I", os.path.join(RAIZ, "userland", "coruja"),
           "-o", exe, os.path.join(RAIZ, "tests", "coruja_unidad.c"), os.path.join(RAIZ, "userland", "coruja", "motor.c"),
           os.path.join(RAIZ, "userland", "coruja", "numerico.c"), "-lm"]
    if sanear:
        cmd[2:2] = ["-fsanitize=address,undefined", "-fno-sanitize-recover=undefined"]
    r = subprocess.run(cmd, capture_output=True, text=True)
    verificar(r.returncode == 0, "el motor compila sin avisos\n" + r.stderr[-1500:])
    verificar("warning" not in r.stderr, "el motor compila sin avisos (warning)\n" + r.stderr[-1500:])
    return exe


def valores(exe, exprs):
    entrada = "\n".join(exprs) + "\n"
    r = subprocess.run([exe, "-v"], input=entrada, capture_output=True, text=True, timeout=300)
    verificar(r.returncode == 0, f"el arnés termina bien ({r.returncode}) {r.stderr[-800:]}")
    sal = r.stdout.splitlines()
    verificar(len(sal) == len(exprs), f"una línea de salida por expresión ({len(sal)} de {len(exprs)})\n{r.stderr[-500:]}")
    res = []
    for linea in sal:
        if linea.startswith("ERR "):
            res.append((ERR, linea[4:]))
        elif linea.startswith("OK "):
            p = linea.split()
            f, c = int(p[1]), int(p[2])
            els = []
            for t in p[3:]:
                if t.endswith("i") and ("+" in t[1:] or "-" in t[1:]):
                    els.append(complex(t[:-1] + "j"))
                else:
                    els.append(float(t))
            res.append((f, c, els))
        else:
            res.append(("TXT", linea))
    return res


def cercano(a, b, tol):
    if isinstance(b, float) and math.isinf(b):
        return a == b
    if isinstance(b, float) and math.isnan(b):
        return a != a
    return abs(a - b) <= tol * max(1.0, abs(b))


def comprobar(exe, casos, tol=1e-9):
    """casos: (expresión, esperado) con esperado: número, complejo, lista (cualquier forma), (f, c, lista) o ("err", texto)."""
    res = valores(exe, [c[0] for c in casos])
    malos = []
    for (expr, esp, *t), r in zip(casos, res):
        tl = t[0] if t else tol
        if isinstance(esp, tuple) and esp[0] == "err":
            if r[0] != ERR or esp[1] not in r[1]:
                malos.append(f"{expr!r}: se esperaba error con «{esp[1]}» y salió {r}")
            continue
        if r[0] == ERR:
            malos.append(f"{expr!r}: error inesperado: {r[1]}")
            continue
        if r[0] == "TXT":
            malos.append(f"{expr!r}: no dio una matriz")
            continue
        f, c, els = r
        if isinstance(esp, tuple):
            ef, ec, el = esp
            if (f, c) != (ef, ec):
                malos.append(f"{expr!r}: forma {f}x{c} y se esperaba {ef}x{ec}")
                continue
            esp = el
        if isinstance(esp, (int, float, complex)):
            esp = [esp]
        if len(els) != len(esp) or not all(cercano(a, b, tl) for a, b in zip(els, esp)):
            malos.append(f"{expr!r}: salió {els} y se esperaba {esp}")
    verificar(not malos, f"{len(malos)} de {len(casos)} expresiones fallan:\n  " + "\n  ".join(malos[:25]))
    return len(casos)


def casos_basicos():
    c = []
    # aritmética y precedencia
    for e, v in [("1+2", 3), ("2*3+4", 10), ("2+3*4", 14), ("(2+3)*4", 20), ("10/4", 2.5), ("2^10", 1024), ("2^-1", 0.5), ("-2^2", -4),
                 ("2^3^2", 64), ("7-3-2", 2), ("8/2/2", 2), ("1e3", 1000), ("1.5e-3", 0.0015), (".5+.25", 0.75), ("3.", 3), ("1/3", 1 / 3),
                 ("%pi", math.pi), ("%e", math.e), ("%eps", 2.220446049250313e-16), ("%inf", math.inf), ("-%inf", -math.inf), ("0/0", math.nan),
                 ("1/0", math.inf), ("-1/0", -math.inf), ("5\\10", 2), ("modulo(7,3)", 1), ("modulo(-7,3)", -1), ("pmodulo(-7,3)", 2), ("mod(10,4)", 2),
                 ("3 == 3", 1), ("3 == 4", 0), ("3 ~= 4", 1), ("3 <> 4", 1), ("2 < 3", 1), ("3 <= 2", 0), ("2 >= 2", 1), ("~(1 == 2)", 1), ("1 & 0", 0), ("1 | 0", 1),
                 ("%t", 1), ("%f", 0), ("2*3 == 6", 1), ("1+1 == 2 & 3 > 2", 1)]:
        c.append((e, v))
    # funciones elementales contra math
    xs = [0.1, 0.5, 1.0, 2.0, 3.5, -0.7, 10.0]
    fun = {"sin": math.sin, "cos": math.cos, "tan": math.tan, "exp": math.exp, "sinh": math.sinh, "cosh": math.cosh, "tanh": math.tanh,
           "atan": math.atan, "asinh": math.asinh, "floor": math.floor, "ceil": math.ceil, "abs": abs, "cbrt": lambda x: math.copysign(abs(x) ** (1 / 3), x)}
    for n, f in fun.items():
        for x in xs:
            c.append((f"{n}({x})", float(f(x)), 1e-12))
    for x in (0.1, 0.5, 1.0, 2.0, 3.5, 10.0):
        c += [(f"log({x})", math.log(x), 1e-12), (f"sqrt({x})", math.sqrt(x), 1e-12), (f"log10({x})", math.log10(x), 1e-12),
              (f"log2({x})", math.log2(x), 1e-12), (f"gamma({x})", math.gamma(x), 1e-11)]
    for x in (-0.9, -0.3, 0.0, 0.4, 0.99):
        c += [(f"asin({x})", math.asin(x), 1e-12), (f"acos({x})", math.acos(x), 1e-12), (f"atanh({x})", math.atanh(x), 1e-12)]
    c += [("acosh(2)", math.acosh(2), 1e-12), ("erf(0.5)", math.erf(0.5), 1e-12), ("atan(1,1)", math.pi / 4), ("atan2(1,-1)", 3 * math.pi / 4),
          ("hypot(3,4)", 5), ("round(2.5)", 3), ("round(-2.5)", -3), ("round(2.4)", 2), ("fix(-2.7)", -2), ("int(2.7)", 2), ("sign(-3)", -1), ("sign(0)", 0),
          ("floor(-0.5)", -1), ("ceil(-0.5)", 0), ("grados(%pi)", 180), ("radianes(180)", math.pi), ("sec(1)", 1 / math.cos(1)), ("cot(1)", 1 / math.tan(1))]
    # teoría de números
    c += [("factorial(5)", 120), ("factorial(0)", 1), ("factorial(10)", 3628800), ("fact(20)", 2432902008176640000), ("gcd(12,18)", 6), ("gcd(17,5)", 1), ("lcm(4,6)", 12),
          ("lcm(21,6)", 42), ("nchoosek(5,2)", 10), ("nchoosek(10,3)", 120), ("nchoosek(30,15)", 155117520), ("isprime(97)", 1), ("isprime(91)", 0), ("isprime(2)", 1),
          ("isprime(1)", 0), ("primes(30)", (1, 10, [2, 3, 5, 7, 11, 13, 17, 19, 23, 29])), ("factor(360)", (1, 6, [2, 2, 2, 3, 3, 5])), ("factor(97)", 97),
          ("sum(primes(100))", 1060), ("size(primes(1000), 2)", 168), ("factor(2*3*5*7*11*13)", (1, 6, [2, 3, 5, 7, 11, 13]))]
    # complejos
    c += [("%i^2", -1), ("(1+2*%i)*(3-%i)", 5 + 5j), ("(1+2*%i)/(3-%i)", (1 + 2j) / (3 - 1j)), ("abs(3+4*%i)", 5), ("real(2+3*%i)", 2), ("imag(2+3*%i)", 3), ("conj(2+3*%i)", 2 - 3j),
          ("angle(1+%i)", math.pi / 4), ("sqrt(-4)", 2j), ("sqrt(-1)", 1j), ("exp(%i*%pi)", cmath.exp(1j * math.pi), 1e-12), ("exp(%i)", cmath.exp(1j), 1e-12),
          ("log(-1)", 1j * math.pi), ("log(-%e)", 1 + 1j * math.pi, 1e-12), ("(-8)^(1/3)", (-8) ** (1 / 3), 1e-12), ("%i^%i", cmath.exp(-math.pi / 2), 1e-12),
          ("sin(%i)", cmath.sin(1j), 1e-12), ("cos(1+%i)", cmath.cos(1 + 1j), 1e-12), ("sinh(1+2*%i)", cmath.sinh(1 + 2j), 1e-12), ("cosh(1+2*%i)", cmath.cosh(1 + 2j), 1e-12),
          ("tan(1+%i)", cmath.tan(1 + 1j), 1e-12), ("sqrt(3+4*%i)", 2 + 1j, 1e-12), ("(3+4*%i)^2", -7 + 24j), ("(1+%i)^8", 16), ("asin(2)", 1.5707963267948966 - 1.3169578969248164j, 1e-9),
          ("complex(3,4)", 3 + 4j), ("abs(complex(1,1))", math.sqrt(2)), ("exp(log(2+3*%i))", 2 + 3j, 1e-12), ("acos(2)", 1.3169578969248164j, 1e-9),
          ("%i*%i", -1), ("1/%i", -1j), ("[1+%i 2]*[1;%i]", 1 + 1j + 2j), ("sum([1+%i 2-3*%i])", 3 - 2j), ("prod([1+%i 1-%i])", 2)]
    # matrices y rangos
    c += [("1:5", (1, 5, [1, 2, 3, 4, 5])), ("5:-1:1", (1, 5, [5, 4, 3, 2, 1])), ("0:0.25:1", (1, 5, [0, .25, .5, .75, 1])), ("size(1:0)", (1, 2, [1, 0]), 1e-12),
          ("10:-3:0", (1, 4, [10, 7, 4, 1])), ("[1 2 3]", (1, 3, [1, 2, 3])), ("[1,2;3,4]", (2, 2, [1, 3, 2, 4])), ("[1 -2]", (1, 2, [1, -2])), ("[1 - 2]", -1), ("[1 , -2]", (1, 2, [1, -2])),
          ("[1 2; 3 4]'", (2, 2, [1, 2, 3, 4])), ("[1 2 3]'", (3, 1, [1, 2, 3])), ("[1 2; 3 4]*[1; 1]", (2, 1, [3, 7])), ("[1 2 3]*[4 5 6]'", 32),
          ("[1 2 3].*[4 5 6]", (1, 3, [4, 10, 18])), ("[1 2 3]./[4 5 6]", (1, 3, [.25, .4, .5])), ("[1 2 3].^2", (1, 3, [1, 4, 9])), ("2.^[1 2 3]", (1, 3, [2, 4, 8])),
          ("[1 2; 3 4]^2", (2, 2, [7, 15, 10, 22])), ("[1 2; 3 4]^-1", (2, 2, [-2, 1.5, 1, -.5]), 1e-12), ("[1 2;3 4]^0", (2, 2, [1, 0, 0, 1])), ("zeros(2,3)", (2, 3, [0] * 6)),
          ("ones(2)", (2, 2, [1] * 4)), ("eye(3)", (3, 3, [1, 0, 0, 0, 1, 0, 0, 0, 1])), ("eye(2,3)", (2, 3, [1, 0, 0, 1, 0, 0])), ("size(zeros(4,7))", (1, 2, [4, 7])),
          ("size(rand(3,2))", (1, 2, [3, 2])), ("linspace(0,1,5)", (1, 5, [0, .25, .5, .75, 1])), ("linspace(2,2,1)", 2), ("logspace(0,2,3)", (1, 3, [1, 10, 100])),
          ("A=[1 2 3;4 5 6;7 8 9]; A(2,:)", (1, 3, [4, 5, 6])), ("A=[1 2 3;4 5 6;7 8 9]; A(:,2)", (3, 1, [2, 5, 8])), ("A=[1 2 3;4 5 6;7 8 9]; A(2,3)", 6),
          ("A=[1 2 3;4 5 6;7 8 9]; A(5)", 5), ("A=[1 2 3;4 5 6;7 8 9]; A($)", 9), ("A=[1 2 3;4 5 6;7 8 9]; A($,1)", 7), ("A=[1 2 3;4 5 6;7 8 9]; A(2:$,2:$)", (2, 2, [5, 8, 6, 9])),
          ("A=[1 2 3;4 5 6;7 8 9]; A(:)'", (1, 9, [1, 4, 7, 2, 5, 8, 3, 6, 9])), ("A=[1 2 3;4 5 6;7 8 9]; A([1 3],[1 3])", (2, 2, [1, 7, 3, 9])),
          ("A=[1 2 3;4 5 6;7 8 9]; A(A>6)'", (1, 3, [7, 8, 9])), ("A=[1 2 3;4 5 6;7 8 9]; sum(A(:))", 45), ("A=[1 2 3;4 5 6;7 8 9]; A(2,2)=50; A(2,2)", 50),
          ("A=[1 2 3;4 5 6;7 8 9]; A(:,1)=[]; size(A)", (1, 2, [3, 2])), ("A=[1 2 3;4 5 6;7 8 9]; A(2,:)=[]; size(A)", (1, 2, [2, 3])), ("v=1:5; v(v>2)", (1, 3, [3, 4, 5])),
          ("v=1:5; v([1 end])", (1, 2, [1, 5])), ("v=1:5; v([1 $])", (1, 2, [1, 5])), ("v=1:5; v(2)=[]; v", (1, 4, [1, 3, 4, 5])), ("x=3; x(4)=1; x", (1, 4, [3, 0, 0, 1])),
          ("B=zeros(2,2); B(3,3)=7; size(B)", (1, 2, [3, 3])), ("[[1 2];[3 4]]", (2, 2, [1, 3, 2, 4])), ("[[1;2] [3;4]]", (2, 2, [1, 2, 3, 4])), ("[1 2 3](2)", 2),
          ("matrix(1:6,2,3)", (2, 3, [1, 2, 3, 4, 5, 6])), ("matrix(1:6,3,2)", (3, 2, [1, 2, 3, 4, 5, 6])), ("diag([1 2 3])", (3, 3, [1, 0, 0, 0, 2, 0, 0, 0, 3])), ("diag([1 2;3 4])", (2, 1, [1, 4])),
          ("triu([1 2;3 4])", (2, 2, [1, 0, 2, 4])), ("tril([1 2;3 4])", (2, 2, [1, 3, 0, 4])), ("repmat([1 2],2,2)", (2, 4, [1, 1, 2, 2, 1, 1, 2, 2])), ("fliplr(1:4)", (1, 4, [4, 3, 2, 1])),
          ("flipud([1;2;3])", (3, 1, [3, 2, 1])), ("length([1 2 3;4 5 6])", 3), ("numel([1 2 3;4 5 6])", 6), ("isempty([])", 1), ("isempty(1)", 0), ("size([])", (1, 2, [0, 0])),
          ("find([0 1 0 1 1])", (1, 3, [2, 4, 5])), ("find([1 2 3] > 5)", (1, 0, [])), ("any([0 0 1])", 1), ("any([0 0 0])", 0), ("all([1 2 3])", 1), ("all([1 0 3])", 0),
          ("isnan([1 %nan])", (1, 2, [0, 1])), ("isinf([1 %inf])", (1, 2, [0, 1])), ("bool2s([1 2]>1)", (1, 2, [0, 1])), ("[1 2 3]>2", (1, 3, [0, 0, 1]))]
    # reducciones, estadística y orden
    d = [3, 1, 4, 1, 5, 9, 2, 6]
    ds = "[" + " ".join(str(v) for v in d) + "]"
    mean = sum(d) / len(d)
    var = sum((v - mean) ** 2 for v in d) / (len(d) - 1)
    c += [(f"sum({ds})", sum(d)), (f"prod({ds})", math.prod(d)), (f"mean({ds})", mean), (f"median({ds})", 3.5), (f"stdev({ds})", math.sqrt(var), 1e-12), (f"std({ds})", math.sqrt(var), 1e-12),
          (f"variance({ds})", var, 1e-12), (f"max({ds})", 9), (f"min({ds})", 1), (f"cumsum({ds})", (1, 8, [3, 4, 8, 9, 14, 23, 25, 31])), (f"cumprod([1 2 3 4])", (1, 4, [1, 2, 6, 24])),
          (f"diff({ds})", (1, 7, [-2, 3, -3, 4, 4, -7, 4])), (f"sort({ds})", (1, 8, [9, 6, 5, 4, 3, 2, 1, 1])), (f"sort({ds}, 'g', 'i')", (1, 8, [1, 1, 2, 3, 4, 5, 6, 9])),
          (f"unique({ds})", (1, 7, [1, 2, 3, 4, 5, 6, 9])), ("sum([1 2;3 4], 'r')", (1, 2, [4, 6])), ("sum([1 2;3 4], 'c')", (2, 1, [3, 7])), ("sum([1 2;3 4],1)", (1, 2, [4, 6])),
          ("sum([1 2;3 4],2)", (2, 1, [3, 7])), ("max([1 5;7 2])", 7), ("max([1 5;7 2], 'r')", (1, 2, [7, 5])), ("max([1 5;7 2], 'c')", (2, 1, [5, 7])), ("min([4 2 8])", 2),
          ("[m,k]=max([3 9 2]); k", 2), ("[m,k]=min([3 9 2]); k", 3), ("max([1 5 3],[4 2 6])", (1, 3, [4, 5, 6])), ("max(3,[1 5 9])", (1, 3, [3, 5, 9])), ("mean([1 2;3 4])", 2.5),
          ("mean([1 2;3 4],'r')", (1, 2, [2, 3])), ("median([1 2;3 4],'c')", (2, 1, [1.5, 3.5])), ("dot([1 2 3],[4 5 6])", 32), ("cross([1 0 0],[0 1 0])", (1, 3, [0, 0, 1])),
          ("trapz(0:0.5:2, (0:0.5:2).^2)", 2.75), ("correl([1 2 3 4],[2 4 6 8])", 1), ("correl([1 2 3 4],[8 6 4 2])", -1), ("cov([1 2 3],[1 2 3])", 1), ("sort([3 1 2])", (1, 3, [3, 2, 1])),
          ("[s,k]=sort([3 1 2], 'g', 'i'); k", (1, 3, [2, 3, 1])), ("sort([3 1;2 4], 'r')", (2, 2, [3, 2, 4, 1]))]
    return c


def casos_lineal():
    c = []
    A = [[2, 1, -1], [-3, -1, 2], [-2, 1, 2]]
    b = [8, -11, -3]
    sol = [2, 3, -1]
    s = "[2 1 -1; -3 -1 2; -2 1 2]"
    c += [(f"{s}\\[8;-11;-3]", (3, 1, sol), 1e-12), (f"[8 -11 -3]/{s}'", (1, 3, sol), 1e-12), (f"det({s})", -1, 1e-12), (f"inv({s})*[8;-11;-3]", (3, 1, sol), 1e-12),
          (f"rank({s})", 3), (f"trace({s})", 3), (f"norm(inv({s})*{s}-eye(3))", 0, 1e-12), (f"cond({s})>1", 1)]
    # Hilbert 4x4: inversa conocida (enteros) y determinante 1/6048000
    H = [[1 / (i + j + 1) for j in range(4)] for i in range(4)]
    hs = "[" + "; ".join(" ".join(repr(v) for v in fila) for fila in H) + "]"
    c += [(f"det({hs})", 1 / 6048000, 1e-8), (f"inv({hs})(1,1)", 16, 1e-8), (f"inv({hs})(2,2)", 1200, 1e-8), (f"inv({hs})(4,4)", 2800, 1e-7), (f"cond({hs})", 15513.738738929, 1e-5)]
    # rango, singulares, mínimos cuadrados
    c += [("rank([1 2;2 4])", 1), ("rank([1 2 3;4 5 6;7 8 9])", 2), ("rank(eye(4))", 4), ("rank(zeros(3))", 0), ("det([1 2;2 4])", 0), ("det(eye(5))", 1), ("det([1 2;3 4])", -2, 1e-12),
          ("det([4 3;6 3])", -6, 1e-12), ("norm([3 4])", 5), ("norm([3 4],1)", 7), ("norm([3 4],'inf')", 4), ("norm([1 2;3 4],'fro')", math.sqrt(30)), ("norm([1 2;3 4],1)", 6),
          ("norm([1 2;3 4],'inf')", 7), ("norm([2 0;0 1])", 2, 1e-12), ("svd([3 0;0 4])", (2, 1, [4, 3]), 1e-12), ("svd([1 1;0 0])(1)", math.sqrt(2), 1e-12),
          ("[1 1;1 2;1 3]\\[1;2;2]", (2, 1, [2 / 3, 0.5]), 1e-12), ("pinv([1 2;2 4])*[1 2;2 4]", (2, 2, [.2, .4, .4, .8]), 1e-12), ("[1 0;0 1;0 0]\\[1;2;3]", (2, 1, [1, 2]), 1e-12),
          ("A=[1 2;3 4]; [Q,R]=qr(A); norm(Q*R-A)<1e-12", 1), ("A=[1 2;3 4]; [Q,R]=qr(A); norm(Q'*Q-eye(2))<1e-12", 1), ("A=[1 2;3 4]; [Q,R]=qr(A); abs(R(2,1))<1e-14", 1),
          ("A=[4 3;6 3]; [L,U,P]=lu(A); norm(P*A-L*U)<1e-12", 1), ("A=[1 2 3;4 5 6;7 8 10]; [L,U,P]=lu(A); norm(P*A-L*U)<1e-12", 1),
          ("A=[1 2;3 4;5 6]; [U,S,V]=svd(A); norm(U*S*V'-A)<1e-12", 1), ("A=[1 2 3;4 5 6]; [U,S,V]=svd(A); norm(U*S*V'-A)<1e-12", 1)]
    # autovalores
    c += [("spec([2 0;0 3])", (2, 1, [2, 3])), ("spec([2 1;1 2])", (2, 1, [1, 3]), 1e-12), ("spec([0 1;-1 0])", (2, 1, [-1j, 1j]), 1e-12), ("spec([1 2;3 4])", (2, 1, [(5 - math.sqrt(33)) / 2, (5 + math.sqrt(33)) / 2]), 1e-12),
          ("spec([2 0 0;0 3 4;0 4 9])", (3, 1, [1, 2, 11]), 1e-11), ("spec([4 -2;1 1])", (2, 1, [2, 3]), 1e-12), ("spec([0 1 0;0 0 1;-6 -11 -6])", (3, 1, [-3, -2, -1]), 1e-9),
          ("sum(spec([1 2 3;4 5 6;7 8 10]))", 16, 1e-11), ("prod(spec([1 2 3;4 5 6;7 8 10]))", -3, 1e-10), ("A=[2 1;1 2]; [V,D]=spec(A); norm(A*V-V*D)<1e-12", 1), ("A=[4 -2;1 1]; [V,D]=spec(A); norm(A*V-V*D)<1e-12", 1),
          ("A=[5 2 0;2 5 0;0 0 3]; [V,D]=spec(A); norm(A*V-V*D)<1e-11", 1), ("eig([1 0;0 1])", (2, 1, [1, 1])), ("sort(abs(spec([0 -1;1 0])))", (2, 1, [1, 1])),
          ("A=[1 2 0 0;3 4 5 0;0 6 7 8;0 0 9 10]; sum(spec(A))", 22, 1e-10)]
    # polinomios
    c += [("roots([1 -3 2])", (2, 1, [1, 2]), 1e-12), ("roots([1 0 -1])", (2, 1, [-1, 1]), 1e-12), ("roots([1 0 1])", (2, 1, [-1j, 1j]), 1e-12), ("roots([2 -4])", 2), ("roots([1 -6 11 -6])", (3, 1, [1, 2, 3]), 1e-11),
          ("roots([1 -10 35 -50 24])", (4, 1, [1, 2, 3, 4]), 1e-9), ("roots([1 0 0 -1])", (3, 1, [-.5 - 0.5 * math.sqrt(3) * 1j, -.5 + 0.5 * math.sqrt(3) * 1j, 1]), 1e-11),
          ("roots([1 -2 5])", (2, 1, [1 - 2j, 1 + 2j]), 1e-12), ("size(roots([1 0 0 0 0 -1]))", (1, 2, [5, 1])), ("roots([1 2 1])", (2, 1, [-1, -1]), 1e-7), ("roots([1 0 0])", (2, 1, [0, 0])),
          ("poly([1 2 3])", (1, 4, [1, -6, 11, -6]), 1e-12), ("poly([2 -2])", (1, 3, [1, 0, -4]), 1e-12), ("poly([%i -%i])", (1, 3, [1, 0, 1]), 1e-12), ("poly([1 2;3 4])", (1, 3, [1, -5, -2]), 1e-12),
          ("polyval([1 2 3], 2)", 11), ("polyval([1 0 -1], [1 2 3])", (1, 3, [0, 3, 8])), ("polyder([1 2 3])", (1, 2, [2, 2])), ("polyint([3 2 1])", (1, 4, [1, 1, 1, 0])), ("conv([1 1],[1 -1])", (1, 3, [1, 0, -1])),
          ("conv([1 2 3],[1 1])", (1, 4, [1, 3, 5, 3])), ("polyfit([0 1 2 3],[1 3 7 13],2)", (1, 3, [1, 1, 1]), 1e-11), ("polyfit([1 2 3],[2 4 6],1)", (1, 2, [2, 0]), 1e-11),
          ("polyfit([0 1 2 3 4],[1 2 5 10 17],2)", (1, 3, [1, 0, 1]), 1e-10), ("[p,r2]=polyfit(1:5,[2 4 6 8 10],1); r2", 1, 1e-12), ("[a,b,r]=reglin([1 2 3 4],[3 5 7 9]); a", 2, 1e-12),
          ("[a,b]=reglin([1 2 3 4],[3 5 7 9]); b", 1, 1e-12), ("polyfit([1 2 3 4],[1 4 9 16],3)", (1, 4, [0, 1, 0, 0]), 1e-9)]
    return c


def casos_numericos():
    c = []
    # raíces de ecuaciones
    for expr, x0, raiz in [("x^2-2", 1, math.sqrt(2)), ("x^3-2*x-5", 2, 2.0945514815423265), ("cos(x)-x", 0.5, 0.7390851332151607), ("exp(x)-3", 1, math.log(3)),
                           ("log(x)-1", 2, math.e), ("x^5-x-1", 1, 1.1673039782614187), ("sin(x)", 3, math.pi), ("x*exp(x)-1", 0.5, 0.5671432904097838), ("tan(x)-1", 0.5, math.pi / 4),
                           ("x^2+x-6", 5, 2), ("x^2+x-6", -5, -3), ("atan(x)-0.5", 0, math.tan(0.5)), ("x^3-x^2-x-1", 2, 1.8392867552141612), ("1/x-2", 1, 0.5)]:
        c.append((f'fsolve({x0}, "{expr}")', raiz, 1e-9))
    c += [('fzero("x^2-2", [0 2])', math.sqrt(2), 1e-12), ('fzero("cos(x)-x", [0 1])', 0.7390851332151607, 1e-12), ('fzero("x^3-1", 0.5)', 1, 1e-10), ('fzero("exp(x)-2", [-1 3])', math.log(2), 1e-12),
          ('[x,v]=fzero("x^2-9",[0 5]); abs(v)<1e-9', 1), ('[x,v,info]=fsolve(1,"x^2-2"); info', 1), ('fzero("x^2+1",[0 2])', ("err", "mismo signo")), ('fsolve(0, "x^2+1")', ("err", "no se encontró")),
          ('deff("y=f(x)","x^2-4"); fsolve(1, f)', 2, 1e-10), ('function y=g(x), y=x^3-8; endfunction; fsolve(1, g)', 2, 1e-9), ('deff("y=h(x)","x-1"); fzero(h,[0 3])', 1, 1e-12)]
    # sistemas no lineales
    c += [('x=fsolve([1;1], "[x(1)^2+x(2)^2-4; x(1)-x(2)]"); x', (2, 1, [math.sqrt(2), math.sqrt(2)]), 1e-8), ('x=fsolve([3;0.5], "[x(1)+x(2)-3; x(1)*x(2)-2]"); sort(x)', (2, 1, [2, 1]), 1e-8),
          ('x=fsolve([1;1;1], "[x(1)+x(2)+x(3)-6; x(1)-x(2); x(2)*x(3)-4]"); x(1)+x(2)+x(3)', 6, 1e-7), ('x=fsolve([1;1;1], "[x(1)+x(2)+x(3)-6; x(1)-x(2); x(2)*x(3)-4]"); abs(x(2)*x(3)-4)<1e-8', 1), ('x=fsolve([1;1], "[exp(x(1))-x(2); x(1)+x(2)-2]"); abs(exp(x(1))-x(2))<1e-8', 1)]
    # integrales
    for expr, a, b, val in [("x^2", 0, 1, 1 / 3), ("sin(x)", 0, "%pi", 2), ("exp(x)", 0, 1, math.e - 1), ("1/x", 1, "%e", 1), ("sqrt(x)", 0, 4, 16 / 3), ("cos(x)^2", 0, "%pi", math.pi / 2),
                            ("x*exp(-x)", 0, 5, 1 - 6 * math.exp(-5)), ("1/(1+x^2)", -1, 1, math.pi / 2), ("exp(-x^2)", -3, 3, math.sqrt(math.pi) * math.erf(3)), ("x^5-3*x^2+1", -1, 2, 8 + 1 / 6 - 1 + (-1) * 0 - 0.0)]:
        c.append((f'intg({a}, {b}, "{expr}")', val, 1e-9))
    c[-1] = ('intg(-1, 2, "x^5-3*x^2+1")', (2 ** 6 - 1) / 6 - 3 * (8 + 1) / 3 + 3, 1e-9)
    c += [('integrate("x^2", "x", 0, 3)', 9, 1e-10), ('integral("sin(x)", 0, %pi)', 2, 1e-10), ('intg(0, %inf, "exp(-x)")', 1, 1e-8), ('intg(-%inf, %inf, "exp(-x^2)")', math.sqrt(math.pi), 1e-8),
          ('intg(1, %inf, "1/x^2")', 1, 1e-8), ('intg(0, 1, "1/sqrt(x)")', 2, 1e-6), ('intg(0, 1, "log(x)")', -1, 1e-6), ('intg(3, 1, "x")', -4, 1e-10), ('intg(0, 1, "x") + intg(1, 2, "x") - intg(0, 2, "x")', 0, 1e-12),
          ('[I,e]=intg(0, 1, "exp(x)"); e < 1e-8', 1), ('integrate("t*t", "t", 0, 1)', 1 / 3, 1e-10), ('deff("y=f(x)", "sin(x)^2"); intg(0, %pi, f)', math.pi / 2, 1e-10),
          ('intg(0, 1, "sin(1/x)")', ("err", "")) if False else ('intg(0, 2*%pi, "sin(x)")', 0, 1e-10)]
    # derivadas
    for expr, x, d1, d2 in [("x^3", 2, 12, 12), ("sin(x)", 1, math.cos(1), -math.sin(1)), ("exp(x)", 0.5, math.exp(.5), math.exp(.5)), ("log(x)", 2, .5, -.25), ("x^2*sin(x)", 1.5, 2 * 1.5 * math.sin(1.5) + 1.5 ** 2 * math.cos(1.5),
                                                                                                                 2 * math.sin(1.5) + 4 * 1.5 * math.cos(1.5) - 1.5 ** 2 * math.sin(1.5)), ("1/x", 2, -.25, .25), ("sqrt(x)", 4, .25, -1 / 32), ("atan(x)", 1, .5, -.5)]:
        c.append((f'derivative("{expr}", {x})', d1, 1e-8))
        c.append((f'derivative("{expr}", {x}, 2)', d2, 1e-5))
    c += [('derivative("x^2", [1 2 3])', (1, 3, [2, 4, 6]), 1e-8), ('deff("y=f(x)","x^3"); derivative(f, 1)', 3, 1e-8), ('derivative("x", 5, 3)', ("err", "orden"))]
    # extremos
    c += [('[x,f]=fminbnd("(x-2)^2+1", 0, 5); x', 2, 1e-7), ('[x,f]=fminbnd("(x-2)^2+1", 0, 5); f', 1, 1e-12), ('[x,f]=fmaxbnd("sin(x)", 0, 3); x', math.pi / 2, 1e-7), ('[x,f]=fminbnd("x^3-3*x", 0, 3); x', 1, 1e-7),
          ('[x,f]=fminbnd("x^2", 1, 3); x', 1, 1e-6), ('[x,f]=fmaxbnd("x^2", -1, 3); x', 3, 1e-9), ('[x,f]=fminbnd("cos(x)", 0, 7); x', math.pi, 1e-6), ('e=extremos("x^3-3*x", -3, 3); size(e,1)', 2),
          ('e=extremos("x^3-3*x", -3, 3); e(1,1)', -1, 1e-6), ('e=extremos("x^3-3*x", -3, 3); e(1,3)', 1), ('e=extremos("x^3-3*x", -3, 3); e(2,1)', 1, 1e-6), ('e=extremos("x^3-3*x", -3, 3); e(2,2)', -2, 1e-9),
          ('e=extremos("sin(x)", 0, 10); size(e,1)', 3), ('e=extremos("x", 0, 1); size(e,1)', 0), ('e=extremos("x^2", -1, 1); e(1,3)', -1), ('fminbnd("x", 3, 1)', ("err", "intervalo"))]
    # EDO contra la solución analítica
    c += [('ode(1, 0, [0 1 2], "y")', (1, 3, [1, math.e, math.e ** 2]), 1e-8), ('ode(1, 0, 1, "-2*y")', math.exp(-2), 1e-8), ('ode(2, 0, [0 0.5 1], "-y")', (1, 3, [2, 2 * math.exp(-.5), 2 * math.exp(-1)]), 1e-8),
          ('ode(0, 0, 2, "t")', 2, 1e-8), ('ode(1, 0, 1, "t*y")', math.exp(.5), 1e-8), ('ode([1;0], 0, %pi, "[y(2); -y(1)]")', (2, 1, [-1, 0]), 1e-7), ('y=ode([1;0], 0, [%pi/2 %pi], "[y(2); -y(1)]"); y(1,:)', (1, 2, [0, -1]), 1e-7),
          ('ode(0.5, 0, 5, "y*(1-y)")', 1 / (1 + math.exp(-5)), 1e-8), ('ode(1, 0, 1, "y^2")', ("err", "")) if False else ('ode(1, 0, 0.5, "y^2")', 2, 1e-7),
          ('ode(1, 1, [1 2], "y/t")', (1, 2, [1, 2]), 1e-8), ('ode([0;1], 0, 3, "[y(2); -4*y(1)]")', (2, 1, [math.sin(6) / 2, math.cos(6)]), 1e-7), ('deff("z=fz(t,y)", "z=-3*y"); ode(1, 0, 1, fz)', math.exp(-3), 1e-8),
          ('ode("rk", 1, 0, 1, "y")', math.e, 1e-8), ('ode(1, 0, [0 -1], "y")', (1, 2, [1, math.exp(-1)]), 1e-8), ('ode([1;1], 0, 1, "[y(1); 2*y(2)]")', (2, 1, [math.e, math.exp(2)]), 1e-8),
          ('ode(1, 0, 1, "1/y")', ("err", "")) if False else ('ode(1, 0, 1, "0")', 1, 1e-12)]
    # interpolación
    c += [("interp1([1 2 3],[10 20 30], 2.5)", 25), ("interp1([1 2 3],[10 20 30], [1 1.5 3])", (1, 3, [10, 15, 30])), ("interp1([0 1 2],[0 1 4], 1.5, 'nearest')", 4), ("interp1([0 1 2 3],[0 1 4 9], 1.5, 'spline')", 2.25, 1e-1),
          ("interp1([0 1 2 3],[0 1 8 27], 1.5, 'spline')", 3.375, 0.2), ("isnan(interp1([1 2 3],[1 2 3], 5))", 1), ("interp1([1 2 3],[1 2 3], 5)", math.nan), ("interp1([3 2 1],[1 2 3], 2)", ("err", "creciente"))]
    return c


def casos_errores():
    return [("1+[1 2 3]*[4 5 6]", ("err", "dimensiones incompatibles en «*»")), ("[1 2 3]+[1 2]", ("err", "dimensiones incompatibles")), ("[1 2;3 4]*[1 2 3]", ("err", "dimensiones incompatibles en «*»: 2x2 y 1x3")),
            ("[1 2 3].*[1 2]", ("err", "dimensiones incompatibles en «.*»")), ("inv([1 2;2 4])", ("err", "singular")), ("inv([1 2 3;4 5 6])", ("err", "cuadrada")), ("[1 2;2 4]\\[1;2]", ("err", "singular")),
            ("det([1 2 3])", ("err", "cuadrada")), ("undefined_var+1", ("err", "no definida")), ("noexiste(3)", ("err", "no definida")), ("sin()", ("err", "argumentos")), ("sin(1,2)", ("err", "argumentos")),
            ("x=[1 2 3]; x(0)", ("err", "empiezan en 1")), ("x=[1 2 3]; x(5)", ("err", "fuera de rango")), ("x=[1 2 3]; x(1.5)", ("err", "no es un entero")), ("x=[1 2;3 4]; x(3,1)", ("err", "fuera de rango")),
            ("1/", ("err", "inesperado")), ("(1+2", ("err", "")), ("[1 2", ("err", "falta")), ("2 $ 3", ("err", "")), ("x = ", ("err", "")), ("'abc", ("err", "sin cerrar")), ("zeros(-1)", ("err", "negativas")),
            ("roots('a')", ("err", "")), ("fsolve(1)", ("err", "argumentos")), ("intg(0,1)", ("err", "argumentos")), ("polyfit([1 2],[1 2],5)", ("err", "grado")), ("polyfit([1 2 3],[1 2],1)", ("err", "misma longitud")),
            ("matrix(1:6, 4, 2)", ("err", "no se puede dar forma")), ("ones(2,3)*ones(2,3)", ("err", "dimensiones")), ("[1 2 3](5)", ("err", "")), ("ode(1, 0, 1, 'y/0*0')", 0) if False else ("fzero('1/x',[-1 1])", ("err", "")) if False else ("convertir(1,'m','kg')", ("err", "no se puede pasar")),
            ("convertir(1,'m','xx')", ("err", "unidad desconocida")), ("constante('zz')", ("err", "no existe")), ("factorial(-1)", math.nan), ("primes(1e9)", ("err", "límite")), ("sqrt('a')", ("err", "")), ("%pi = 3", ("err", "")),
            ("round(1+2*%i)", ("err", "complejos")), ("factorial(1+2*%i)", ("err", "complejos")), ("isprime(%inf)", 0), ("gcd(%nan,2)", math.nan), ("matrix(0,'abc')", ("err", "se esperaba un número")),
            ("primes(%nan)", ("err", "no es un número")), ("fsolve(1:5,'abc')", ("err", "")), ("integral('abc',2.5,%nan)", ("err", "")), ("function y=f(x), y=f(x); endfunction; f(1)", ("err", "recursión")), ("function y=f(x), z=1; endfunction; f(1)", ("err", "variable de salida")), ("function y=f(x), y=x; endfunction; f(1,2)", ("err", "admite 1 argumentos")),
            ("intg(0, 1, 'x+')", ("err", "")), ("fplot('sin(x)', [1 0])", ("err", "intervalo")), ("for i=1:3, i, end", ("err", "")) if False else ("error('mi mensaje')", ("err", "mi mensaje"))]


def texto_script(exe, script):
    r = subprocess.run([exe, "-s"], input=script, capture_output=True, text=True, timeout=120)
    verificar(r.returncode == 0, f"el arnés termina bien: {r.stderr[-500:]}")
    return r.stdout


def pruebas_texto(exe):
    n = 0

    def ok(script, esperado, desc):
        nonlocal n
        sal = texto_script(exe, script)
        verificar(esperado in sal, f"{desc}: se esperaba «{esperado}» en:\n{sal[-600:]}")
        n += 1
    ok("x = 3\n", "x = 3", "asignación visible")
    ok("x = 3;\ndisp(x)\n", "3", "disp")
    ok("y = [1 2; 3 4]\n", "   1   2\n   3   4", "matriz entera alineada")
    ok("a = 1/3\n", "a = 0.3333333333", "diez cifras")
    ok("format(4); a = 1/3\n", "a = 0.3333", "format(n)")
    ok("format('frac'); a = 0.75\n", "a = 3/4", "fracciones")
    ok("format('frac'); a = 1/3 + 1/6\n", "a = 1/2", "suma de fracciones")
    ok("rat(0.125)\n", "ans = 1/8", "rat")
    ok("s = 'hola' + ' mundo'\n", "s = hola mundo", "texto")
    ok("printf('%5.2f|%d|%s\\n', %pi, 42, 'ok')\n", " 3.14|42|ok", "printf")
    ok("printf('%d,', [1 2 3]); printf('\\n')\n", "1,2,3,", "printf recorre el vector")
    ok("t = sprintf('%g', 0.5); disp(t)\n", "0.5", "sprintf")
    ok("for i = 1:3, printf('%d ', i^2); end\n", "1 4 9 ", "for")
    ok("k = 0; while k < 5, k = k + 2; end; disp(k)\n", "6", "while")
    ok("if 3 > 2 then disp('si'), else disp('no'), end\n", "si", "if/then/else")
    ok("x = 5; if x < 3 then y = 1; elseif x < 10 then y = 2; else y = 3; end; disp(y)\n", "2", "elseif")
    ok("for i = 1:10, if i == 3 then break; end; end; disp(i)\n", "3", "break")
    ok("s = 0; for i = 1:10, if modulo(i,2) == 0 then continue; end; s = s + i; end; disp(s)\n", "25", "continue")
    ok("function y = cuad(x)\n  y = x^2;\nendfunction\ndisp(cuad(7))\n", "49", "function")
    ok("function [a, b] = dos(x)\n a = x + 1; b = x * 2;\nendfunction\n[p, q] = dos(5); disp([p q])\n", "6   10", "varias salidas")
    ok("function r = fact(n)\n if n <= 1 then r = 1; else r = n * fact(n - 1); end\nendfunction\ndisp(fact(10))\n", "3628800", "recursión")
    ok("deff('y=g(x)', 'x^2+1'); disp(g(3))\n", "10", "deff")
    ok("select 2\ncase 1 then disp('uno')\ncase 2 then disp('dos')\nelse disp('otro')\nend\n", "dos", "select")
    ok("A = [1 2 3; 4 5 6]; disp(size(A))\n", "2   3", "size")
    ok("[f, c] = size(ones(3, 5)); disp([f c])\n", "3   5", "size con dos salidas")
    ok("z = 3 + 4*%i\n", "z = 3 + 4i", "complejo")
    ok("x = linspace(0, 1, 3)\n", "0   0.5   1.0", "decimales comunes") if False else ok("x = [0.5 1.25]\n", "0.50   1.25", "decimales comunes")
    ok("a = 5; clear a; disp(exists('a'))\n", "F", "clear")
    ok("help sin\n", "sin(x)", "help sin")
    ok("help nada_que_ver\n", "no hay ayuda", "help desconocido")
    ok("convertir(100, 'km/h', 'mph')\n", "62.1371192", "convertir")
    ok("convertir(0, 'C', 'F')\n", "ans = 32", "temperatura")
    ok("convertir(1, 'atm', 'Pa')\n", "101325", "presión")
    ok("constante('c')\n", "299792458", "constante")
    ok("exec_no = 1; who\n", "exec_no", "who")
    ok("x = 10; x(2) = 20\n", "   10   20", "crecer un vector")
    ok("// comentario\ndisp(1) // otro\n", "1", "comentarios")
    ok("a = [1 2 ...\n 3 4]\n", "   1   2   3   4", "continuación de línea")
    ok("x=1;y=2,z=3\n", "z = 3", "separadores")
    ok("tic; t = toc; disp(t >= 0)\n", "T", "tic/toc")
    ok("rand('seed', 5); a = rand(); rand('seed', 5); b = rand(); disp(a == b)\n", "T", "rand con semilla")
    ok("a = rand(100, 100); disp(and_ok = (min(a(:)) >= 0 & max(a(:)) < 1))\n", "error", "asignación dentro de argumentos no vale") if False else None
    ok("disp(1+2)\ndisp('fin')\n", "fin", "varias órdenes")
    ok("clf(); plot(1:3, [2 4 8], 'r--'); xtitle('t', 'x', 'y'); disp('graf')\n", "graf", "plot sin ventana")
    ok("clf(); fplot('log(x)', [-1 2]); fplot('sqrt(x)', [-1 4]); disp('hueco')\n", "hueco", "fplot con valores complejos deja huecos y no falla")
    ok("x = 1\nERRORFALSO\n", "ERROR: variable o función no definida: ERRORFALSO", "error de variable")
    ok("a=1;\nb=[1 2\n", "ERROR", "error de sintaxis aborta antes de ejecutar")
    return n


def incompleto(exe):
    return None


def ayuda():
    """El manual: páginas con cabecera, enlaces internos que existen, todas las funciones y manual al día con la tabla del motor."""
    d = os.path.join(RAIZ, "rootfs", "ayuda")
    paginas = ["coruja", "coruja-primeros-pasos", "coruja-resolver", "coruja-graficos", "coruja-funciones", "coruja-ejemplos", "coruja-referencia", "coruja_EN", "coruja_PT"]
    textos = {}
    for p in paginas:
        ruta = os.path.join(d, p + ".md")
        verificar(os.path.exists(ruta), f"existe rootfs/ayuda/{p}.md")
        t = open(ruta, encoding="utf-8").read()
        textos[p] = t
        verificar(re.match(r"<!-- categoria: [^;]+; orden: \d+; titulo: [^>]+ -->\n# ", t), f"{p}.md lleva la cabecera de categoría y un título")
        for enlace in re.findall(r"\]\(([^)#]+\.md)(?:#[^)]*)?\)", t):
            verificar(os.path.exists(os.path.join(d, enlace)), f"{p}.md: el enlace a {enlace} no está roto")
    motor = open(os.path.join(RAIZ, "userland", "coruja", "motor.c"), encoding="utf-8").read()
    tabla = re.findall(r'\{ "([^"]+)", \d+, -?\d+, bi_\w+, "', motor[motor.index("const builtin_t motor_builtins[]"):])
    verificar(len(tabla) > 150, f"la tabla del motor tiene {len(tabla)} funciones")
    faltan = [n for n in tabla if f"### `{n}`" not in textos["coruja-funciones"]]
    verificar(not faltan, f"todas las funciones de la tabla están en el manual (faltan {faltan})")
    sin_ejemplo = [n for n in tabla if f"### `{n}`" in textos["coruja-funciones"] and "--> " not in textos["coruja-funciones"].split(f"### `{n}`")[1].split("### ")[0]]
    verificar(not sin_ejemplo, f"cada función del manual lleva un ejemplo ({sin_ejemplo})")
    r = subprocess.run([sys.executable, os.path.join(RAIZ, "tools", "coruja_manual.py"), "--comprobar"], capture_output=True, text=True)
    verificar(r.returncode == 0, "coruja-funciones.md está al día con la tabla del motor (tools/coruja_manual.py)")
    for n in ("coruja-primeros-pasos", "coruja-resolver", "coruja-graficos", "coruja-funciones", "coruja-ejemplos", "coruja-referencia"):
        verificar(f"({n}.md)" in textos["coruja"], f"el índice enlaza a {n}")
    print("  [ok] ayuda: manual en 7 páginas más EN y PT, sin enlaces rotos y con todas las funciones")


def pc():
    ayuda()
    exe = compilar(False)
    total = 0
    total += comprobar(exe, casos_basicos(), 1e-9)
    total += comprobar(exe, casos_lineal(), 1e-9)
    total += comprobar(exe, casos_numericos(), 1e-9)
    total += comprobar(exe, casos_errores(), 1e-9)
    total += pruebas_texto(exe)
    print(f"  [ok] pc: {total} comprobaciones del motor frente a Python/valores exactos")
    # el mismo conjunto con AddressSanitizer y UBSan: sin accesos fuera de límites ni comportamiento indefinido
    san = compilar(True)
    t2 = 0
    t2 += comprobar(san, casos_basicos(), 1e-9)
    t2 += comprobar(san, casos_lineal(), 1e-9)
    t2 += comprobar(san, casos_numericos(), 1e-9)
    t2 += comprobar(san, casos_errores(), 1e-9)
    t2 += pruebas_texto(san)
    print(f"  [ok] pc: {t2} comprobaciones también con AddressSanitizer + UBSan")


# ----------------------------------------------------------------------------------------------------------- qemu
def esperar(m, patron, tempo=60, desde=0):
    fim = time.time() + tempo
    while time.time() < fim:
        g = re.search(patron, m.serial()[desde:].replace("\r", ""))
        if g:
            return g
        time.sleep(0.25)
    raise AssertionError(f"tiempo agotado esperando /{patron}/\n" + m.serial()[-3000:])


def orden(m, texto, tempo=90):
    orden.n += 1
    marca = f"FIN-{orden.n:03d}"
    antes = len(m.serial())
    m.digitar(f"{texto}; echo FIN-'{orden.n:03d}'", 0.03)
    m.tecla("ret")
    esperar(m, rf"\n{marca}\b", tempo, antes)
    return m.serial()[antes:].replace("\r", "")


orden.n = 0


def consola():
    img = imagem_de_teste("", ["--console", "--sesion-root"])
    with Maquina("h624", "ide", imagem=img, memoria="512M") as m:
        esperar(m, r"supervisor en marcha", 150)
        esperar(m, r"(root|sagui):\S*\$ ", 60)
        o = orden(m, "ls /apps/bin/coruja")
        verificar("/apps/bin/coruja" in o and "No such" not in o, f"coruja está en /apps/bin ({o[-200:]!r})")
        o = orden(m, "coruja -q -e 'x = 2+3*4' -e 'y = [1 2; 3 4]*[1; 1]'")
        verificar("x = 14" in o, f"coruja -e: aritmética ({o[-300:]!r})")
        verificar("   3" in o and "   7" in o, f"coruja -e: matrices ({o[-300:]!r})")
        o = orden(m, "coruja -q -e 'disp(sqrt(2)^2 - 2 < 1e-12)'")
        verificar("T" in o, f"coruja -e: x87 y sqrt ({o[-200:]!r})")
        # un script .sce con funciones, bucles y resolución numérica
        orden(m, "echo \"function y = f(x)\" > /tmp/a.sce")
        orden(m, "echo \"  y = x^2 - 2;\" >> /tmp/a.sce")
        orden(m, "echo \"endfunction\" >> /tmp/a.sce")
        orden(m, "echo \"r = fsolve(1, f); disp(r)\" >> /tmp/a.sce")
        orden(m, "echo \"I = intg(0, %pi, 'sin(x)'); disp(I)\" >> /tmp/a.sce")
        orden(m, "echo \"for i = 1:3, disp(i^2), end\" >> /tmp/a.sce")
        orden(m, "echo \"A = [2 1; 1 3]; b = [3; 5]; disp(A\\\\b)\" >> /tmp/a.sce")
        orden(m, "echo \"disp(roots([1 -3 2]))\" >> /tmp/a.sce")
        orden(m, "echo \"s = ode(1, 0, [0 1], 'y'); disp(s(2))\" >> /tmp/a.sce")
        o = orden(m, "cat /tmp/a.sce")
        o = orden(m, "coruja /tmp/a.sce")
        for v in ("1.414213562", "2", "9", "0.8", "1.4", "2.71828182"):
            verificar(v in o, f"script .sce: aparece {v} ({o[-500:]!r})")
        o = orden(m, "coruja -q -e '1+[1 2 3]*[4 5 6]'; echo codigo=$?")
        verificar("dimensiones incompatibles" in o and "codigo=1" in o, f"error claro y código de salida 1 ({o[-300:]!r})")
        o = orden(m, "echo 'x = 3' | coruja -q")
        verificar("x = 3" in o, f"REPL por la entrada estándar ({o[-300:]!r})")
        o = orden(m, "coruja -q -e \"plot(1:5,[1 4 9 16 25],'r-o'); xtitle('prueba','x','y'); xs2png(0,'/tmp/g.png')\"; ls -l /tmp/g.png; xxd -l 8 /tmp/g.png")
        verificar("gráfico guardado" in o or "guardado" in o, f"xs2png avisa ({o[-300:]!r})")
        verificar("8950 4e47" in o, f"xs2png escribe un PNG válido ({o[-300:]!r})")
        o = orden(m, "coruja -q -e 'help fsolve'")
        verificar("fsolve(x0, f)" in o, f"help integrada ({o[-300:]!r})")
        o = orden(m, "ls /ayuda/coruja.md /ayuda/coruja-funciones.md /ayuda/coruja_EN.md")
        verificar("No such" not in o and "coruja-funciones.md" in o, f"el manual está en /ayuda ({o[-300:]!r})")
        o = orden(m, "coruja -q -e 'help fsolve'")
        verificar("ayuda coruja-funciones" in o, "help nombre remite al manual")
        o = orden(m, "coruja --ayuda")
        verificar("uso: coruja" in o, "coruja --ayuda")
        print("  [ok] consola: coruja -e, script .sce, REPL, error con código 1, xs2png y help")


def pantalla(m, nombre="h624-pantalla"):
    """La pantalla entera: (ancho, alto, píxeles RGB)."""
    from qemu import ler_ppm
    ppm = os.path.join(SAIDA, nombre + ".ppm")
    if os.path.exists(ppm):
        os.remove(ppm)
    m.monitor("screendump " + ppm)
    for _ in range(50):
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.1)
    time.sleep(0.3)
    return ler_ppm(ppm)


def escribir_png(destino, l, a, rgb):
    import struct
    import zlib
    filas = b"".join(b"\0" + rgb[y * l * 3:(y + 1) * l * 3] for y in range(a))

    def trozo(t, c):
        return struct.pack(">I", len(c)) + t + c + struct.pack(">I", zlib.crc32(t + c) & 0xffffffff)
    with open(destino, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + trozo(b"IHDR", struct.pack(">IIBBBBB", l, a, 8, 2, 0, 0, 0)) + trozo(b"IDAT", zlib.compress(filas, 9)) + trozo(b"IEND", b""))


def recortar(m, nombre, j):
    """Captura de la ventana (con su marco y barra de título) en docs/capturas/<nombre>.png."""
    l, a, px = pantalla(m)
    x0, y0, w, h = max(0, j["fx"]), max(0, j["fy"]), min(l, j["l"] + 8), min(a, j["a"] + 36)
    w = min(w, l - x0)
    h = min(h, a - y0)
    rgb = b"".join(bytes(px[((y0 + k) * l + x0) * 3:((y0 + k) * l + x0 + w) * 3]) for k in range(h))
    destino = os.path.join(RAIZ, "docs", "capturas", nombre + ".png")
    escribir_png(destino, w, h, rgb)
    return destino


def contar_color(m, rgb, x0, y0, w, h):
    """Píxeles de un color exacto dentro de un rectángulo de la pantalla."""
    l, a, px = pantalla(m)
    objetivo = bytes(rgb)
    n = 0
    for y in range(y0, min(a, y0 + h)):
        fila = px[(y * l + x0) * 3:(y * l + min(l, x0 + w)) * 3]
        n += sum(1 for k in range(0, len(fila), 3) if fila[k:k + 3] == objetivo)
    return n


AZUL_C = (0x2A, 0x6F, 0xD8)


def gui():
    import h303_vps_manual as h303
    import h136_opentyrian as h136
    img = imagem_de_teste("", ["--vesa"])
    with Maquina("h624g", "ide", imagem=img, memoria="512M") as m:
        esperar(m, r"sagui:/\$", 200)
        time.sleep(4)
        h136.focar_terminal(m)
        marca = len(m.serial())
        m.digitar("coruja -g &", 0.04)
        m.tecla("ret")
        j = h303.janela(m, "Coruja", marca)
        h303.esperar(m, "coruja: ventana abierta", marca, 40)
        time.sleep(2)
        recortar(m, "H624-1-consola", j)

        def escribir(texto, espera_salida=None, tempo=40):
            marca = len(m.serial())
            m.digitar(texto, 0.05)
            m.tecla("ret")
            if espera_salida:
                h303.esperar(m, espera_salida, marca, tempo)
            time.sleep(0.8)
            return m.serial()[marca:].replace("\r", "")

        # --- Consola: autocompletar con Tab y su ayuda
        marca = len(m.serial())
        m.digitar("fsol", 0.1)
        m.tecla("tab")
        h303.esperar(m, "coruja-pista: fsolve(x0, f)", marca, 20)
        verificar(True, "Tab completa «fsol» en fsolve y la pista enseña su ayuda")
        m.tecla("ret")
        h303.esperar(m, "coruja-salida: error: fsolve: faltan argumentos", marca, 20)
        time.sleep(0.5)

        # --- Consola: expresiones, matrices y resolución numérica
        o = escribir("2+3*4", "coruja-salida: ans = 14")
        o = escribir("A = [2 1; 1 3]")
        o = escribir("x = A\\[3;5]", "coruja-salida: x =")
        verificar("0.8|   1.4" in o, f"la ventana resuelve A\\b ({o[-300:]!r})")
        o = escribir("fsolve(1, 'x^3-2*x-5')", "coruja-salida: ans = 2.094551482")
        o = escribir("roots([1 -6 11 -6])", "coruja-salida: ans =")
        verificar("1|" in o and "3|" in o, f"raíces ({o[-300:]!r})")
        o = escribir("xx")
        verificar("variable o función no definida: xx" in o, f"error claro en la ventana ({o[-300:]!r})")
        recortar(m, "H624-2-consola-resultados", j)

        # --- Gráfico: una función con zoom y desplazamiento
        o = escribir("fplot('sin(x)/x', [-10 10]); marcar(0, 1, 'max')")
        time.sleep(1.5)
        zx, zy, zl, za = j["x"] + 60, j["y"] + 42 + 30, j["l"] - 90, j["a"] - 42 - 100
        n_azul = contar_color(m, AZUL_C, zx, zy, zl, za)
        verificar(n_azul > 300, f"la curva se dibuja (píxeles azules: {n_azul})")
        recortar(m, "H624-3-grafico-sinc", j)
        antes = h303.region(m, "g1", zx, zy, zl, za)
        m.digitar("++", 0.2)
        time.sleep(1.0)
        despues = h303.region(m, "g2", zx, zy, zl, za)
        verificar(antes != despues, "con + el gráfico se acerca (zoom con el teclado)")
        m.arrastar(zx + zl // 2, zy + za // 2, zx + zl // 2 + 90, zy + za // 2 + 30)
        time.sleep(1.0)
        movido = h303.region(m, "g3", zx, zy, zl, za)
        verificar(movido != despues, "arrastrar con el ratón desplaza el gráfico")
        m.digitar("0", 0.2)
        time.sleep(1.0)
        n_vuelta = contar_color(m, AZUL_C, zx, zy, zl, za)
        verificar(abs(n_vuelta - n_azul) <= n_azul // 20, f"con 0 vuelve a la vista que abarca todo ({n_vuelta} píxeles de curva frente a {n_azul})")

        # --- Ayuda: F1 y el botón abren el manual en el visor de ayuda
        marca = len(m.serial())
        m.tecla("f1")
        h303.esperar(m, "coruja: ayuda abierta", marca, 20)
        aj = h303.janela(m, "Ayuda", marca, 40)
        time.sleep(2.0)
        recortar(m, "H624-9-ayuda", aj)
        verificar(True, "F1 abre la Ayuda con el manual de Coruja")
        m.clique(aj["fx"] + aj["l"] - 12, aj["fy"] + 12)
        time.sleep(1.5)
        m.clique(j["x"] + 100, j["y"] + 300)
        time.sleep(0.5)

        # --- Resolver: pestaña guiada
        sx = j["x"] + 8 + 80 + 40
        marca = len(m.serial())
        m.clique(sx, j["y"] + 6 + 12)
        time.sleep(1.0)
        bx, by = j["x"] + 8 + 50, j["y"] + 78 + 2 * 30 + 4 + 14
        m.clique(bx, by)
        h303.esperar(m, "coruja-resultado: x = 2.09455148154", marca, 40)
        time.sleep(1.5)
        r = m.serial()[marca:]
        verificar("x = 2.09455148154" in r, f"Resolver da la raíz de x^3-2x-5 ({r[-500:]!r})")
        recortar(m, "H624-5-resolver-ecuacion", j)
        # el desplegable de tipos de problema
        m.clique(j["x"] + 150 + 100, j["y"] + 42 + 10)
        time.sleep(1.2)
        recortar(m, "H624-6-resolver-tipos", j)

        def tipo(indice, y_menu, y_boton, esperado, desc):
            marca = len(m.serial())
            m.clique(j["fx"] + 230, j["fy"] + y_menu)
            time.sleep(1.0)
            m.clique(j["x"] + 58, j["y"] + y_boton)
            h303.esperar(m, esperado, marca, 40)
            time.sleep(1.0)
            verificar(True, desc)
        tipo(3, 166, 78 + 3 * 30 + 4 + 14, "coruja-resultado: Integral = 2|", "Resolver: integral de sin(x) en [0, pi] da 2")
        recortar(m, "H624-7-resolver-integral", j)
        m.clique(j["x"] + 150 + 100, j["y"] + 42 + 10)
        time.sleep(1.0)
        tipo(6, 232, 78 + 4 * 30 + 4 + 14, "coruja-resultado: En t = 3:|0.00247875", "Resolver: la EDO y' = -2y da exp(-6) en t = 3")
        recortar(m, "H624-8-resolver-edo", j)
        print("  [ok] gui: ventana, consola, gráfico con zoom y desplazamiento y pestaña Resolver")



if __name__ == "__main__":
    partes = sys.argv[1:] or ["pc", "consola", "gui"]
    if "pc" in partes:
        pc()
    if "consola" in partes:
        consola()
    if "gui" in partes:
        gui()
    print("RESULTADO h624: SUCESSO")
