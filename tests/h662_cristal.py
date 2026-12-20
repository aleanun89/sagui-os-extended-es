#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H662 (D662, v8.5.9.3) - el estilo de ventanas «Cristal» (título, bordes y barra de tareas translúcidos).

Parte estática (sin QEMU): kernel/gui/cristal.c compilado en el anfitrión (tests/cristal_unidad.c, con ASan) no se sale
de la memoria con rectángulos en los bordes en 1366x768 y otras resoluciones, y desenfoca; «Cristal» es un esquema incluido más (esquemas.h), con marcos de cristal, transparencia y
desenfoque medio de serie; se construye con cualquier acento (el título sale de él, con texto legible) y el texto de
estilo.conf guarda y recupera la transparencia y el desenfoque.

Parte QEMU (por defecto 1024x768 y 1366x768; argumentos: 1024, 1366):
  1024  la Calculadora y el Terminal solapados sobre los iconos del escritorio; con «SaguiOS» se mide el arrastre del
        Terminal (miles de ciclos por cuadro, el registro D195) y se guarda la pantalla; «configuracion estilo cristal»:
          - el título del Terminal deja ver lo de detrás DESENFOCADO (menos variación de un píxel al siguiente que lo de
            detrás, pero no un color plano; su perfil sigue al de lo de detrás) y TEÑIDO (más cerca del acento);
          - con la Calculadora activa, el título del Terminal (inactivo) cambia y lleva menos tinte;
          - el desenfoque fuerte deja menos detalle que el suave; sin transparencia, cada fila del título es lisa;
          - el arrastre con cristal se mide igual (con y sin transparencia) y no se dispara;
          - «configuracion estilo saguios» deja la pantalla como estaba (salvo el reloj y el texto del Terminal).
  1366  pantalla ancha (1360x768 en el QEMU, que no da 1366x768): el cristal sobre los iconos, otro acento (el título se
        tiñe del nuevo) y la casilla de Configuración.
Capturas docs/capturas/H662-*.png."""
import os
import re
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import estilos_png as png  # noqa: E402
import conf_arbol as ca  # noqa: E402
from qemu import Maquina, verificar, imagem_de_teste, RAIZ, SAIDA  # noqa: E402

KVM = os.environ.get("SAGUI_KVM") == "1"
PASSO = 8
APARTE = (600, 300)   # donde se deja el puntero antes de cada captura (escritorio, sin nada que resaltar)
ACENTO = 0x0B7A3E


# ------------------------------------------------------------ utilidades

def mix(a, b, pct):
    """esq_mix de esquemas.h."""
    r = 0
    for sh in (16, 8, 0):
        x, y = (a >> sh) & 255, (b >> sh) & 255
        r |= (x + int((y - x) * pct / 100)) << sh
    return r


def lum3(c):
    return (c[0] * 299 + c[1] * 587 + c[2] * 114) / 1000


def tinte_activo(acento):
    claro = lum3(((acento >> 16) & 255, (acento >> 8) & 255, acento & 255)) > 150
    return mix(acento, 0, 30 if claro else 15)


def rgb(c):
    return ((c >> 16) & 255, (c >> 8) & 255, c & 255)


def dist(a, b):
    return sum((x - y) ** 2 for x, y in zip(a, b)) ** 0.5


class Img:
    def __init__(self, ruta):
        self.l, self.a, self.px = png.leer(ruta)
        self.ruta = ruta

    def p(self, x, y):
        i = (y * self.l + x) * 3
        return self.px[i], self.px[i + 1], self.px[i + 2]

    def zona(self, x0, y0, x1, y1):
        return [[self.p(x, y) for x in range(x0, x1)] for y in range(y0, y1)]


def media(z):
    n = sum(len(f) for f in z)
    return tuple(sum(c[k] for f in z for c in f) / n for k in range(3))


def detalle(z):
    """Variación media de un píxel al siguiente en la fila (lo que borra un desenfoque)."""
    t = n = 0
    for f in z:
        for i in range(len(f) - 1):
            t += abs(lum3(f[i + 1]) - lum3(f[i]))
            n += 1
    return t / max(n, 1)


def variacion_filas(z):
    """Desviación típica media de cada fila (0 = cada fila de un solo color)."""
    t = 0
    for f in z:
        v = [lum3(c) for c in f]
        m = sum(v) / len(v)
        t += (sum((x - m) ** 2 for x in v) / len(v)) ** 0.5
    return t / len(z)


def perfil(z):
    """Luminosidad media de cada columna."""
    return [sum(lum3(z[y][x]) for y in range(len(z))) / len(z) for x in range(len(z[0]))]


def correlacion(a, b):
    n = len(a)
    ma, mb = sum(a) / n, sum(b) / n
    sab = sum((x - ma) * (y - mb) for x, y in zip(a, b))
    sa = sum((x - ma) ** 2 for x in a) ** 0.5
    sb = sum((y - mb) ** 2 for y in b) ** 0.5
    return sab / (sa * sb) if sa and sb else 0.0


def suavizar(v, r):
    return [sum(v[max(0, i - r):i + r + 1]) / len(v[max(0, i - r):i + r + 1]) for i in range(len(v))]


# ------------------------------------------------------------ parte estática

def parte_estatica():
    exe = os.path.join(RAIZ, "build", "testes", "cristal_unidad")
    os.makedirs(os.path.dirname(exe), exist_ok=True)
    fuente = os.path.join(SAIDA, "cristal_unidad.c")
    with open(fuente, "w", encoding="utf-8") as f:
        f.write(r'''
#include <stdint.h>
#include <stdio.h>
#include "esquemas.h"
int main(void)
{
    static const uint32_t acentos[] = { 0xFFFFFFFFu, 0x0B7A3E, 0xF0E040, 0xC03070, 0xFFFFFF, 0x000000, 0x2A6FD8 };
    esquema_t e;
    for (unsigned i = 0; i < sizeof acentos / sizeof acentos[0]; i++) {
        esq_incluido(&e, ESQ_CRISTAL, acentos[i]);
        printf("%08X|%s|%u|%u|%u|%u|%06X|%06X|%06X|%06X|%06X|%d\n", acentos[i], e.nome, e.id, e.marco, e.transparencia, e.desenfoque,
               e.acento, e.titulo_a1, e.titulo_a_texto, e.titulo_i1, e.titulo_i_texto, esq_usa_acento(e.id));
    }
    esq_incluido(&e, ESQ_SAGUIOS, 0xFFFFFFFFu);
    printf("SAGUIOS|%u|%u|%u\n", e.marco, e.transparencia, e.desenfoque);
    printf("QTD|%d|%s\n", ESQ_QTD, esq_claves[ESQ_CRISTAL]);
    return 0;
}
''')
    subprocess.run(["gcc", "-O2", "-Wall", "-I", os.path.join(RAIZ, "kernel", "inc"), "-o", exe, fuente], check=True)
    out = subprocess.run([exe], capture_output=True, text=True, check=True).stdout.splitlines()
    for l in out:
        p = l.split("|")
        if p[0] in ("SAGUIOS", "QTD"):
            continue
        acento = int(p[0], 16)
        verificar(p[1] == "Cristal" and int(p[3]) == 1 and int(p[4]) == 1 and int(p[5]) == 2 and p[11] == "1",
                  f"Cristal (acento {p[0]}): marco de cristal, transparencia y desenfoque medio")
        ac = ACENTO if acento == 0xFFFFFFFF else acento
        verificar(int(p[6], 16) == ac, f"el acento {ac:06X} se conserva")
        ta, tt = int(p[7], 16), int(p[8], 16)
        verificar(png.contraste(ta, tt) >= 4.5, f"texto del título activo legible con el acento {ac:06X}: {png.contraste(ta, tt):.1f}:1")
        verificar(png.contraste(int(p[9], 16), int(p[10], 16)) >= 3.0, "texto del título inactivo legible")
    sag = [l for l in out if l.startswith("SAGUIOS|")][0].split("|")
    verificar(sag[1] == "0", "«SaguiOS» sigue con el marco de siempre")
    q = [l for l in out if l.startswith("QTD|")][0].split("|")
    verificar(q[2] == "cristal", f"la clave del estilo es «cristal» ({q[1]} esquemas incluidos)")
    # cristal.c en el anfitrión (tests/cristal_unidad.c), con ASan y UBSan si el compilador los tiene
    exe2 = os.path.join(RAIZ, "build", "testes", "cristal_unidad2")
    base = ["gcc", "-O1", "-g", "-fno-builtin", "-I", os.path.join(RAIZ, "kernel", "inc"), "-o", exe2,
            os.path.join(RAIZ, "tests", "cristal_unidad.c"), os.path.join(RAIZ, "kernel", "gui", "cristal.c"),
            os.path.join(RAIZ, "kernel", "gui", "desenho.c")]
    if subprocess.run(base[:1] + ["-fsanitize=address,undefined"] + base[1:], capture_output=True).returncode != 0:
        subprocess.run(base, check=True)
    r = subprocess.run([exe2], capture_output=True, text=True)
    print("   " + r.stdout.strip().replace("\n", "\n   "))
    verificar(r.returncode == 0 and "FALLO" not in r.stdout and "ERROR" not in r.stderr,
              "cristal.c en el anfitrión: sin salirse de la memoria en ningún borde ni resolución, y el tablero queda gris")
    src = open(os.path.join(RAIZ, "userland", "libsagui", "gui_moderno.c"), encoding="utf-8").read()
    verificar('"cristal=%u%u\\n"' in src and 'memcmp(p, "cristal", 7)' in src, "estilo.conf guarda y lee «cristal=TD»")


# ------------------------------------------------------------ parte QEMU

def esperar(m, patron, tempo=30, desde=0):
    fim = time.time() + tempo
    while time.time() < fim:
        g = re.findall(patron, m.serial()[desde:])
        if g:
            return g[-1]
        time.sleep(0.25)
    raise AssertionError(f"tiempo agotado esperando /{patron}/\n" + m.serial()[-1500:])


def janela(serial, titulo):
    """(x, y, l, a) del marco de la última ventana con ese título (l y a del marco entero)."""
    g = re.findall(rf'criada por \d+: "{re.escape(titulo)}" (\d+)x(\d+) em \((-?\d+),(-?\d+)\)', serial)[-1]
    return int(g[2]), int(g[3]), int(g[0]) + 4, int(g[1]) + 26


def arrastar_lento(m, x0, y0, x1, y1):
    m.mouse_para(x0, y0)
    m.monitor("mouse_button 1")
    time.sleep(0.2)
    x, y = x0, y0
    while (x, y) != (x1, y1):
        dx = max(-PASSO, min(PASSO, x1 - x))
        dy = max(-PASSO, min(PASSO, y1 - y))
        m.monitor(f"mouse_move {dx} {dy}")
        x += dx
        y += dy
        time.sleep(0.06)
    time.sleep(0.3)
    m.monitor("mouse_button 0")
    time.sleep(1.0)


def medida(m, desde):
    r = re.findall(r"\[GUI\] arrastre: (\d+) cuadros, (\d+) kciclos por cuadro", m.serial()[desde:])
    verificar(r, "el gestor midió el arrastre")
    return int(r[-1][0]), int(r[-1][1])


def mhz(serial):
    g = re.search(r"TSC: (\d+) kHz", serial)
    return int(g.group(1)) / 1000 if g else 0


def ida_vuelta(m, term):
    """Arrastra el Terminal 160 a la derecha y 48 arriba, y lo devuelve: media de las dos medidas (kciclos por cuadro)."""
    x, y = term[0] + 120, term[1] + 12
    r = []
    for a, b in (((x, y), (x + 160, y - 48)), ((x + 160, y - 48), (x, y))):
        n = len(m.serial())
        arrastar_lento(m, *a, *b)
        r.append(medida(m, n)[1])
    m.mouse_para(*APARTE)
    return sum(r) / 2


def estilo(m, args, patron=r"configuracion: estilo '[^']*' aplicado"):
    n = len(m.serial())
    m.comando("configuracion estilo " + args, 30)
    esperar(m, patron, 20, n)
    m.mouse_para(*APARTE)   # el puntero, fuera de lo que se mide
    time.sleep(1.5)


def mover(m, frame, destino, agarre=(120, 12)):
    m.clique(frame[0] + agarre[0], frame[1] + agarre[1])
    m.arrastar(frame[0] + agarre[0], frame[1] + agarre[1], destino[0] + agarre[0], destino[1] + agarre[1])
    time.sleep(0.8)


def tira_titulo(t, titulo):
    """La franja del título sin el texto ni los botones: (x0, y0, x1, y1)."""
    x, y, l, _a = t
    return x + 10 + 8 * len(titulo) + 12, y + 3, x + l - 70, y + 21


def prueba_1024():
    ancho, alto = 1024, 768
    img = imagem_de_teste("h662", ["--vesa", "--resolucao", f"{ancho}x{alto}"])
    with Maquina("h662", "ide", imagem=img) as m:
        m.esperar_serial("sagui:/$", 240)
        time.sleep(3)
        s = m.serial()
        term = janela(s, "Terminal")
        n = len(m.serial())
        m.comando("calculadora &", 20)
        esperar(m, r'criada por \d+: "Calculadora"', 30, n)
        time.sleep(1.5)
        calc = janela(m.serial(), "Calculadora")
        # La Calculadora sobre la columna de iconos; el Terminal, a un lado, todavía sin tapar la franja de prueba
        mover(m, calc, (12, 150))
        calc = (12, 150, calc[2], calc[3])
        # el Terminal casi fuera de la pantalla por abajo (solo asoma el título): la franja de prueba queda libre
        mover(m, term, (term[0], alto - 28))
        term = (term[0], alto - 28, term[2], term[3])
        # adónde va el Terminal: su título cruza la Calculadora (contenido) y los iconos de al lado
        destino = (calc[0] + 40, calc[1] + calc[3] - 70)
        tira = tira_titulo((destino[0], destino[1], term[2], term[3]), "Terminal")
        m.mouse_para(*APARTE)
        ref = Img(m.captura("H662-detras", guardar=False))
        z_ref = ref.zona(*tira)
        baja = (tira[0], tira[1] + 10, tira[2], tira[3])   # la mitad de abajo del título: sin el reflejo
        zb_ref = ref.zona(*baja)
        # --- SaguiOS: medida del arrastre y la pantalla
        n = len(m.serial())
        arrastar_lento(m, term[0] + 120, term[1] + 12, destino[0] + 120, destino[1] + 12)
        q_s, k_s = medida(m, n)
        term = (destino[0], destino[1], term[2], term[3])
        m.mouse_para(*APARTE)
        s1 = Img(m.captura("H662-saguios", guardar=False))
        k_s = ida_vuelta(m, term)
        # --- Cristal
        estilo(m, "cristal")
        c1 = Img(m.captura("H662-cristal"))
        z = c1.zona(*tira)
        d_ref, d_c = detalle(z_ref), detalle(z)
        v_c = variacion_filas(z)
        tinte = rgb(tinte_activo(ACENTO))
        corr = correlacion(perfil(z), suavizar(perfil(z_ref), 6))
        print(f"   detalle detrás {d_ref:.2f}, título {d_c:.2f}; variación por fila {v_c:.2f}; correlación {corr:.2f}")
        verificar(d_ref > 1.5 and d_c < d_ref * 0.5, f"el título desenfoca lo de detrás ({d_c:.2f} frente a {d_ref:.2f})")
        verificar(v_c > 2.0, f"el título no es un color plano (variación por fila {v_c:.2f})")
        verificar(corr > 0.6, f"el título deja ver lo de detrás (correlación {corr:.2f})")
        zb = c1.zona(*baja)
        verificar(dist(media(zb), tinte) < dist(media(zb_ref), tinte) - 10,
                  f"el título está teñido con el acento ({dist(media(zb), tinte):.0f} frente a {dist(media(zb_ref), tinte):.0f})")
        # --- la Calculadora activa: el Terminal pasa a inactivo
        m.clique(calc[0] + 30, calc[1] + 60)
        m.mouse_para(*APARTE)
        time.sleep(1)
        c2 = Img(m.captura("H662-inactiva"))
        # la Calculadora subió y tapa la izquierda del título: se mira la parte de la derecha
        ti = (calc[0] + calc[2] + 8, tira[1], tira[2], tira[3])
        bi = (ti[0], baja[1], ti[2], baja[3])
        zi, za = c2.zona(*ti), c1.zona(*ti)
        verificar(dist(media(zi), media(za)) > 12, f"activa e inactiva se distinguen ({dist(media(zi), media(za)):.0f})")
        verificar(dist(media(c2.zona(*bi)), tinte) > dist(media(c1.zona(*bi)), tinte), "la inactiva lleva menos tinte del acento")
        verificar(detalle(zi) <= detalle(za) * 1.5 + 0.3, f"la inactiva también desenfoca ({detalle(zi):.2f})")
        m.clique(term[0] + term[2] // 2, term[1] + term[3] // 2)   # el foco vuelve al Terminal
        time.sleep(1)
        # --- el arrastre con cristal (ida y vuelta: el Terminal acaba donde estaba)
        k_c = ida_vuelta(m, term)
        # --- desenfoque suave y fuerte
        estilo(m, "desenfoque 1")
        d1 = detalle(Img(m.captura("H662-suave", guardar=False)).zona(*tira))
        estilo(m, "desenfoque 3")
        d3 = detalle(Img(m.captura("H662-fuerte")).zona(*tira))
        verificar(d3 < d1, f"el desenfoque fuerte deja menos detalle que el suave ({d3:.2f} < {d1:.2f})")
        estilo(m, "desenfoque 2")
        # --- sin transparencia: el cristal opaco
        estilo(m, "transparencia 0")
        c3 = Img(m.captura("H662-opaco"))
        vo = variacion_filas(c3.zona(*tira))
        verificar(vo < 0.6, f"sin transparencia cada fila del título es lisa (variación {vo:.2f})")
        k_o = ida_vuelta(m, term)
        estilo(m, "transparencia 1")
        # --- vuelta a SaguiOS: como antes (salvo el reloj y el texto del Terminal)
        estilo(m, "saguios")
        s2 = Img(m.captura("H662-vuelta", guardar=False))
        tx0, ty0, tx1, ty1 = term[0] + 2, term[1] + 24, term[0] + term[2] - 2, term[1] + term[3] - 2
        dif = 0
        for y in range(alto):
            for x in range(ancho):
                if y < 24 or (tx0 <= x < tx1 and ty0 <= y < ty1):
                    continue
                if s1.p(x, y) != s2.p(x, y):
                    dif += 1
        verificar(dif == 0, f"de vuelta a «SaguiOS» la pantalla queda como antes ({dif} píxeles distintos)")
        k_s2 = ida_vuelta(m, term)
        f = mhz(m.serial())

        def ms(k):
            return f" ({k / f:.3f} ms)" if f else ""
        print(f"   arrastre (ida y vuelta, kciclos por cuadro): SaguiOS {k_s:.0f}{ms(k_s)}; Cristal {k_c:.0f}{ms(k_c)}; "
              f"Cristal opaco {k_o:.0f}{ms(k_o)}; SaguiOS de nuevo {k_s2:.0f}{ms(k_s2)}")
        verificar(k_c < k_s * 8 + 2000, f"el cristal no dispara el coste del arrastre ({k_c:.0f} frente a {k_s:.0f})")
        verificar(k_s2 < k_s * 1.5 + 200, f"de vuelta a «SaguiOS» el arrastre cuesta lo mismo ({k_s2:.0f} frente a {k_s:.0f})")
        verificar("EXCECAO" not in m.serial() and "PANICO" not in m.serial(), "sin excepciones")


def prueba_1366():
    # La VGA del QEMU no da 1366x768 (el VBE no lo lista y el cambio en caliente pide un ancho múltiplo de 8): se usa
    # 1360x768, el mismo alto y casi el mismo ancho. El 1366x768 de verdad lo cubre la parte estática (cristal_unidad.c).
    ancho, alto = 1360, 768
    img = imagem_de_teste("h662", ["--vesa", "--resolucao", "1024x768"])
    with Maquina("h662-1366", "ide", imagem=img) as m:
        m.esperar_serial("sagui:/$", 240)
        time.sleep(3)
        m.comando(f"pantalla {ancho}x{alto}", 60)   # el cambio en caliente (D059): el VBE no lista 1360x768
        time.sleep(3)
        verificar(f"{ancho}x{alto}" in m.serial(), f"la pantalla está en {ancho}x{alto}")
        term = janela(m.serial(), "Terminal")
        mover(m, term, (20, 64))   # el título sobre los iconos de arriba (Archivos y Tareas)
        term = (20, 64, term[2], term[3])
        tira = tira_titulo(term, "Terminal")
        tira = (tira[0], tira[1], tira[0] + 160, tira[3])   # la parte del título que pasa por encima del icono de Tareas
        estilo(m, "cristal")
        c = Img(m.captura("H662-1366"))
        z = c.zona(*tira)
        verificar(c.l == ancho and variacion_filas(z) > 1.0, f"{ancho}x{alto}: el cristal deja ver los iconos ({variacion_filas(z):.2f})")
        t1 = rgb(tinte_activo(ACENTO))
        verificar(dist(media(z), t1) < 120, f"{ancho}x{alto}: título teñido con el acento de serie")
        n = len(m.serial())
        m.comando("configuracion acento C03070", 30)
        time.sleep(2)
        z2 = Img(m.captura("H662-acento")).zona(*tira)
        t2 = rgb(tinte_activo(0xC03070))
        verificar(dist(media(z2), t2) < dist(media(z), t2) - 10, "otro acento: el cristal se tiñe del nuevo color")
        out = m.comando("configuracion estilo", 20)
        verificar("Cristal" in out, "el estilo sigue siendo «Cristal» tras cambiar el acento")
        # Configuración > Estilos con las opciones del cristal
        n = len(m.serial())
        m.comando("configuracion --ventana estilos &", 20)
        g = esperar(m, r"configuracion: estilos cristal x=(\d+) y=(\d+)", 40, n)
        time.sleep(2)
        m.captura("H662-configuracion")
        v = ca.ventana(m)
        n = len(m.serial())
        m.clique(*ca.panel(v, int(g[0]) + 5, int(g[1]) + 7))   # la casilla «Transparencia»
        esperar(m, r"configuracion: estilo 'Cristal' aplicado", 20, n)
        time.sleep(1.5)
        m.captura("H662-configuracion-opaco")
        n = len(m.serial())
        m.clique(*ca.panel(v, int(g[0]) + 5, int(g[1]) + 7))   # y otra vez: con transparencia
        esperar(m, r"configuracion: estilo 'Cristal' aplicado", 20, n)
        verificar("EXCECAO" not in m.serial() and "PANICO" not in m.serial(), "sin excepciones")


def main():
    parte_estatica()
    print("parte estática: ok")
    if os.environ.get("SAGUI_SIN_QEMU"):
        return
    pedidas = sys.argv[1:] or ["1024", "1366"]
    if "1024" in pedidas:
        prueba_1024()
    if "1366" in pedidas:
        prueba_1366()


if __name__ == "__main__":
    main()
