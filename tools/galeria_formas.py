#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""galeria_formas.py - las formas propias de la galería de SaguiOS (D538): dibujadas aquí, sin código ni dibujos de terceros.

Genera en la carpeta de salida las bibliotecas «formas» (básicas), «flujo», «uml», «bpmn», «red», «plano», «electrico»,
«organigrama» y «mapas» (.gal + .gad, formato de tools/galeria_svg.py). Son de SaguiOS-Extended (GPL v3).

  python3 tools/galeria_formas.py userland/apps/galeria

Las formas son «estilo diagrama»: relleno de la figura (f) y línea de la figura (l) con el grosor que ponga el usuario; los
detalles claros llevan colores fijos. Coordenadas enteras en una caja de 1000 de ancho.
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import galeria_svg as G  # noqa: E402

F, L, N = 'f', 'l', '-'
BLANCO = 'ffffff'
GRIS = 'd0d0d0'
GRIS2 = 'a8a8a8'
SOMBRA = '00000026'
VERDE = '40b040'
AMBAR = 'e0a030'
AZUL = '9fc5e8'
CIELO = 'd6eaf8'


class D:
    """Constructor de trazados (M, L, C, Z con arcos y cuadráticas convertidos a cúbicas)."""
    def __init__(s):
        s.s = []
        s.x = s.y = s.x0 = s.y0 = 0.0

    def m(s, x, y):
        s.s.append(('M', x, y))
        s.x = s.x0 = x
        s.y = s.y0 = y
        return s

    def l(s, x, y):
        s.s.append(('L', x, y))
        s.x, s.y = x, y
        return s

    def c(s, x1, y1, x2, y2, x, y):
        s.s.append(('C', x1, y1, x2, y2, x, y))
        s.x, s.y = x, y
        return s

    def q(s, x1, y1, x, y):
        s.c(s.x + 2 / 3 * (x1 - s.x), s.y + 2 / 3 * (y1 - s.y), x + 2 / 3 * (x1 - x), y + 2 / 3 * (y1 - y), x, y)
        return s

    def a(s, rx, ry, x, y, large=0, sweep=1):
        s.s.extend(G.arco_a_cubicas(s.x, s.y, rx, ry, 0, large, sweep, x, y))
        s.x, s.y = x, y
        return s

    def z(s):
        s.s.append(('Z',))
        s.x, s.y = s.x0, s.y0
        return s

    def __str__(s):
        return G.segs_a_d(s.s, 1, 1, 0, 0)


def poly(pts, cerrar=True):
    d = D().m(*pts[0])
    for p in pts[1:]:
        d.l(*p)
    if cerrar:
        d.z()
    return str(d)


def ell(cx, cy, rx, ry):
    return G.segs_a_d(G.elipse_segs(cx, cy, rx, ry), 1, 1, 0, 0)


def rr(x, y, w, h, r=0):
    return G.segs_a_d(G.rect_segs(x, y, w, h, r, r), 1, 1, 0, 0)


def linea(x0, y0, x1, y1):
    return poly([(x0, y0), (x1, y1)], False)


def polar(cx, cy, r, grados):
    a = math.radians(grados)
    return cx + r * math.cos(a), cy + r * math.sin(a)


def regular(cx, cy, r, n, rot=-90, ry=None):
    ry = ry or r
    return [(cx + r * math.cos(math.radians(rot + 360 * i / n)), cy + ry * math.sin(math.radians(rot + 360 * i / n))) for i in range(n)]


def estrella(cx, cy, r1, r2, n, rot=-90):
    pts = []
    for i in range(2 * n):
        r = r1 if i % 2 == 0 else r2
        pts.append((cx + r * math.cos(math.radians(rot + 180 * i / n)), cy + r * math.sin(math.radians(rot + 180 * i / n))))
    return pts


def sector(cx, cy, rx, ry, a0, a1):
    """Cuña desde a0 hasta a1 grados (el eje y baja)."""
    x0, y0 = math.cos(math.radians(a0)), math.sin(math.radians(a0))
    x1, y1 = math.cos(math.radians(a1)), math.sin(math.radians(a1))
    d = D().m(cx, cy).l(cx + rx * x0, cy + ry * y0)
    d.a(rx, ry, cx + rx * x1, cy + ry * y1, 1 if (a1 - a0) % 360 > 180 else 0, 1)
    return str(d.z())


def gr(sw):
    """Los grosores se dan en «décimas»: 0 = el de la figura, 6 = una línea fina de 18 milésimas de la caja, etc."""
    return sw * 3 if 0 < sw <= 20 else sw


def p(d, rel=F, tra=L, sw=0, eo=False):
    return (str(d), rel, tra, gr(sw), 'e' if eo else '')


def fina(d, tra=L, sw=0):                  # detalle: solo línea
    return (str(d), N, tra, gr(sw), '')


def solido(d, color=L):                    # relleno sin línea
    return (str(d), color, N, 0, '')


def detalle(d, rel=BLANCO, tra=L):         # relleno fijo con la línea de la figura
    return (str(d), rel, tra, 0, '')



TEXTO = None                  # por defecto el 6 % de margen en cada lado
BIBS = {}


ORDEN = {'formas': 10, 'flujo': 11, 'uml': 12, 'bpmn': 13, 'red': 14, 'plano': 15, 'electrico': 16, 'organigrama': 17, 'mapas': 18}


def lib(ident, nombre):
    b = G.Biblioteca(ident, nombre, 'GPL-3.0-or-later', 'SaguiOS-Extended (formas propias, GPL v3)', ORDEN[ident])
    BIBS[ident] = b
    return b


def item(b, ident, cat, nombre, claves, W, H, partes, texto=TEXTO):
    """texto: zona del rótulo en unidades de la propia forma (x0, y0, x1, y1); el índice la guarda en milésimas de W y H."""
    if texto is None:
        tx = (60, 60, 940, 940)
    else:
        mil = lambda v, n: max(0, min(1000, v * 1000 // n))
        tx = (mil(texto[0], W), mil(texto[1], H), mil(texto[2], W), mil(texto[3], H))
    rutas = []
    for d, rel, tra, sw, fl in partes:
        rutas.append((rel, tra, sw, fl, d))
    assert b.añadir(ident, cat, nombre, claves, W, H, rutas, tx), ident


# =========================================================================================== básicas

def basicas():
    b = lib('formas', 'Formas básicas')
    C = 'Básicas'
    W = 1000
    item(b, 'rectangulo', C, 'Rectángulo', 'rectangle caja cuadrado box', W, 600, [p(rr(0, 0, 1000, 600))])
    item(b, 'cuadrado', C, 'Cuadrado', 'square', W, 1000, [p(rr(0, 0, 1000, 1000))])
    item(b, 'redondeado', C, 'Rectángulo redondeado', 'rounded rectangle esquinas redondas', W, 600, [p(rr(0, 0, 1000, 600, 120))])
    item(b, 'pastilla', C, 'Cápsula', 'pill capsule terminal pastilla', W, 500, [p(rr(0, 0, 1000, 500, 250))], (200, 60, 800, 940))
    item(b, 'elipse', C, 'Elipse', 'ellipse oval ovalo', W, 600, [p(ell(500, 300, 500, 300))], (150, 150, 850, 850))
    item(b, 'circulo', C, 'Círculo', 'circle redondo', W, 1000, [p(ell(500, 500, 500, 500))], (150, 150, 850, 850))
    item(b, 'triangulo', C, 'Triángulo', 'triangle', W, 866, [p(poly([(500, 0), (1000, 866), (0, 866)]))], (250, 430, 750, 900))
    item(b, 'triangulo-rect', C, 'Triángulo rectángulo', 'right triangle', W, 800, [p(poly([(0, 0), (1000, 800), (0, 800)]))], (60, 400, 560, 900))
    item(b, 'rombo', C, 'Rombo', 'diamond rhombus', W, 700, [p(poly([(500, 0), (1000, 350), (500, 700), (0, 350)]))], (250, 175, 750, 525))
    item(b, 'pentagono', C, 'Pentágono', 'pentagon', W, 950, [p(poly(regular(500, 525, 500, 5)))], (150, 250, 850, 850))
    item(b, 'hexagono', C, 'Hexágono', 'hexagon', W, 866, [p(poly(regular(500, 433, 500, 6, 0)))], (150, 150, 850, 850))
    item(b, 'heptagono', C, 'Heptágono', 'heptagon', W, 980, [p(poly(regular(500, 510, 500, 7)))], (150, 200, 850, 850))
    item(b, 'octagono', C, 'Octágono', 'octagon stop', W, 1000, [p(poly(regular(500, 500, 540, 8, -22.5)))], (150, 150, 850, 850))
    item(b, 'paralelogramo', C, 'Paralelogramo', 'parallelogram', W, 600, [p(poly([(220, 0), (1000, 0), (780, 600), (0, 600)]))], (180, 40, 820, 560))
    item(b, 'trapecio', C, 'Trapecio', 'trapezoid', W, 600, [p(poly([(200, 0), (800, 0), (1000, 600), (0, 600)]))], (180, 40, 820, 560))
    item(b, 'estrella4', C, 'Estrella de 4 puntas', 'star four sparkle destello', W, 1000, [p(poly(estrella(500, 500, 500, 160, 4)))], (300, 300, 700, 700))
    item(b, 'estrella5', C, 'Estrella', 'star five estrella', W, 950, [p(poly(estrella(500, 535, 520, 210, 5)))], (300, 330, 700, 760))
    item(b, 'estrella6', C, 'Estrella de 6 puntas', 'star six david', W, 866, [p(poly(estrella(500, 433, 500, 290, 6)))], (300, 250, 700, 620))
    item(b, 'estrella8', C, 'Estrella de 8 puntas', 'star eight sello', W, 1000, [p(poly(estrella(500, 500, 500, 330, 8)))], (250, 250, 750, 750))
    item(b, 'estrella12', C, 'Sello de 12 puntas', 'burst seal explosion explosión', W, 1000, [p(poly(estrella(500, 500, 500, 400, 12)))], (200, 200, 800, 800))
    item(b, 'cruz', C, 'Cruz', 'cross plus mas más', W, 1000, [p(poly([(350, 0), (650, 0), (650, 350), (1000, 350), (1000, 650), (650, 650), (650, 1000), (350, 1000), (350, 650), (0, 650), (0, 350), (350, 350)]))], (350, 350, 650, 650))
    item(b, 'x', C, 'Aspa', 'times x cancel cancelar', W, 1000, [p(poly([(200, 0), (500, 300), (800, 0), (1000, 200), (700, 500), (1000, 800), (800, 1000), (500, 700), (200, 1000), (0, 800), (300, 500), (0, 200)]))], (300, 300, 700, 700))
    item(b, 'mas', C, 'Más', 'plus add sumar', W, 1000, [p(poly([(380, 100), (620, 100), (620, 380), (900, 380), (900, 620), (620, 620), (620, 900), (380, 900), (380, 620), (100, 620), (100, 380), (380, 380)]))])
    item(b, 'menos', C, 'Menos', 'minus subtract restar', W, 400, [p(rr(0, 100, 1000, 200))])
    item(b, 'igual', C, 'Igual', 'equals', W, 700, [p(rr(0, 100, 1000, 200)), p(rr(0, 400, 1000, 200))])
    item(b, 'flecha-der', C, 'Flecha a la derecha', 'arrow right flecha', W, 600, [p(poly([(0, 180), (620, 180), (620, 0), (1000, 300), (620, 600), (620, 420), (0, 420)]))], (30, 190, 600, 410))
    item(b, 'flecha-izq', C, 'Flecha a la izquierda', 'arrow left flecha', W, 600, [p(poly([(1000, 180), (380, 180), (380, 0), (0, 300), (380, 600), (380, 420), (1000, 420)]))], (400, 190, 970, 410))
    item(b, 'flecha-arriba', C, 'Flecha arriba', 'arrow up flecha', 600, W, [p(poly([(180, 1000), (180, 380), (0, 380), (300, 0), (600, 380), (420, 380), (420, 1000)]))], (190, 400, 410, 970))
    item(b, 'flecha-abajo', C, 'Flecha abajo', 'arrow down flecha', 600, W, [p(poly([(180, 0), (180, 620), (0, 620), (300, 1000), (600, 620), (420, 620), (420, 0)]))], (190, 30, 410, 600))
    item(b, 'flecha-doble', C, 'Flecha doble', 'arrow double bidirectional', W, 600, [p(poly([(0, 300), (300, 0), (300, 180), (700, 180), (700, 0), (1000, 300), (700, 600), (700, 420), (300, 420), (300, 600)]))], (300, 190, 700, 410))
    item(b, 'flecha-cuatro', C, 'Flecha de cuatro direcciones', 'arrow four move mover', W, 1000, [p(poly([(500, 0), (700, 200), (580, 200), (580, 420), (800, 420), (800, 300), (1000, 500), (800, 700), (800, 580), (580, 580), (580, 800), (700, 800), (500, 1000), (300, 800), (420, 800), (420, 580), (200, 580), (200, 700), (0, 500), (200, 300), (200, 420), (420, 420), (420, 200), (300, 200)]))])
    item(b, 'flecha-u', C, 'Flecha en U', 'arrow u turn', W, 800, [p(poly([(0, 800), (0, 300), (200, 100), (600, 100), (600, 0), (1000, 200), (600, 400), (600, 300), (300, 300), (300, 800)]))])
    item(b, 'flecha-curva', C, 'Flecha curva', 'arrow curved curva', W, 800, [p(D().m(0, 800).c(0, 300, 300, 100, 700, 100).l(700, 0).l(1000, 220).l(700, 440).l(700, 300).c(450, 300, 330, 400, 330, 800).z())])
    item(b, 'chevron', C, 'Chevrón', 'chevron arrow pentagon', W, 600, [p(poly([(0, 0), (700, 0), (1000, 300), (700, 600), (0, 600), (300, 300)]))], (250, 60, 700, 540))
    item(b, 'pentagono-flecha', C, 'Pentágono de flecha', 'homeplate arrow proceso', W, 600, [p(poly([(0, 0), (720, 0), (1000, 300), (720, 600), (0, 600)]))], (60, 60, 720, 540))
    item(b, 'corazon', C, 'Corazón', 'heart love', W, 900, [p(D().m(500, 900).c(100, 600, 0, 400, 0, 250).c(0, 80, 150, 0, 270, 0).c(380, 0, 460, 70, 500, 160).c(540, 70, 620, 0, 730, 0).c(850, 0, 1000, 80, 1000, 250).c(1000, 400, 900, 600, 500, 900).z())], (200, 120, 800, 620))
    item(b, 'nube', C, 'Nube', 'cloud', W, 640, [p(D().m(250, 620).c(100, 620, 0, 530, 0, 420).c(0, 320, 70, 250, 170, 230).c(160, 100, 270, 0, 400, 0).c(500, 0, 580, 50, 620, 120).c(660, 90, 710, 70, 760, 70).c(880, 70, 960, 170, 940, 280).c(990, 320, 1000, 380, 1000, 430).c(1000, 540, 920, 620, 800, 620).z())], (130, 150, 880, 590))
    item(b, 'luna', C, 'Luna', 'moon crescent', 700, W, [p(D().m(500, 0).c(200, 0, 0, 220, 0, 500).c(0, 780, 200, 1000, 500, 1000).c(280, 900, 180, 700, 180, 500).c(180, 300, 280, 100, 500, 0).z())], (150, 250, 500, 750))
    item(b, 'sol', C, 'Sol', 'sun', W, 1000, [p(poly(estrella(500, 500, 500, 340, 12))), detalle(ell(500, 500, 250, 250), F)], (300, 300, 700, 700))
    item(b, 'rayo', C, 'Rayo', 'lightning bolt electricidad energia', 600, W, [p(poly([(380, 0), (50, 560), (290, 560), (180, 1000), (560, 400), (320, 400), (460, 0)]))])
    item(b, 'gota', C, 'Gota', 'drop water agua', 700, W, [p(D().m(350, 0).c(350, 0, 0, 420, 0, 650).c(0, 850, 160, 1000, 350, 1000).c(540, 1000, 700, 850, 700, 650).c(700, 420, 350, 0, 350, 0).z())], (150, 500, 550, 900))
    item(b, 'anillo', C, 'Anillo', 'ring donut', W, 1000, [p(ell(500, 500, 500, 500) + ' ' + ell(500, 500, 250, 250), F, L, 0, True)])
    item(b, 'marco', C, 'Marco', 'frame marco', W, 800, [p(rr(0, 0, 1000, 800) + ' ' + rr(140, 140, 720, 520), F, L, 0, True)], (150, 150, 850, 650))
    item(b, 'forma-l', C, 'Forma en L', 'l shape', W, 1000, [p(poly([(0, 0), (400, 0), (400, 600), (1000, 600), (1000, 1000), (0, 1000)]))])
    item(b, 'cilindro', C, 'Cilindro', 'cylinder can', 700, W, [p(D().m(0, 130).a(350, 130, 700, 130, 0, 1).l(700, 870).a(350, 130, 0, 870, 0, 1).z()), fina(D().m(0, 130).a(350, 130, 700, 130, 0, 0))], (50, 300, 650, 850))
    item(b, 'cubo', C, 'Cubo', 'cube box caja 3d', W, 900, [p(poly([(0, 250), (250, 0), (1000, 0), (1000, 650), (750, 900), (0, 900)])), fina(poly([(0, 250), (750, 250), (750, 900)], False)), fina(linea(750, 250, 1000, 0))], (30, 290, 710, 870))
    item(b, 'cono', C, 'Cono', 'cone', 700, W, [p(D().m(350, 0).l(700, 830).a(350, 170, 0, 830, 0, 1).z())], (200, 500, 500, 880))
    item(b, 'piramide', C, 'Pirámide', 'pyramid', W, 800, [p(poly([(500, 0), (1000, 800), (500, 650), (0, 800)])), fina(linea(500, 0, 500, 650))])
    item(b, 'esfera', C, 'Esfera', 'sphere ball', W, 1000, [p(ell(500, 500, 500, 500)), detalle(ell(360, 340, 110, 80), 'ffffff70', N)], (150, 150, 850, 850))
    item(b, 'globo-rect', C, 'Globo de diálogo', 'speech bubble callout dialogo bocadillo', W, 800, [p(D().m(60, 0).l(940, 0).a(60, 60, 1000, 60).l(1000, 440).a(60, 60, 940, 500).l(400, 500).l(180, 800).l(240, 500).l(60, 500).a(60, 60, 0, 440).l(0, 60).a(60, 60, 60, 0).z())], (40, 40, 960, 460))
    item(b, 'globo-ovalo', C, 'Globo ovalado', 'speech bubble oval round bocadillo', W, 800, [p(D().m(200, 560).c(60, 500, 0, 400, 0, 300).c(0, 130, 220, 0, 500, 0).c(780, 0, 1000, 130, 1000, 300).c(1000, 470, 780, 600, 500, 600).c(440, 600, 390, 595, 340, 585).l(150, 800).z())], (120, 80, 880, 520))
    item(b, 'globo-pensar', C, 'Globo de pensamiento', 'thought bubble pensar', W, 900, [p(ell(500, 330, 500, 330)), p(ell(250, 700, 90, 70)), p(ell(120, 850, 50, 40))], (120, 120, 880, 540))
    item(b, 'llave-der', C, 'Llave de cierre', 'brace curly right', 300, W, [fina(D().m(0, 0).c(120, 0, 150, 40, 150, 160).l(150, 340).c(150, 430, 200, 490, 300, 500).c(200, 510, 150, 570, 150, 660).l(150, 840).c(150, 960, 120, 1000, 0, 1000))])
    item(b, 'llave-izq', C, 'Llave de apertura', 'brace curly left', 300, W, [fina(D().m(300, 0).c(180, 0, 150, 40, 150, 160).l(150, 340).c(150, 430, 100, 490, 0, 500).c(100, 510, 150, 570, 150, 660).l(150, 840).c(150, 960, 180, 1000, 300, 1000))])
    item(b, 'corchete-der', C, 'Corchete', 'bracket right', 250, W, [fina(poly([(0, 0), (250, 0), (250, 1000), (0, 1000)], False))])
    item(b, 'parentesis', C, 'Paréntesis', 'parenthesis', 250, W, [fina(D().m(0, 0).c(220, 250, 220, 750, 0, 1000))])
    item(b, 'cinta', C, 'Cinta', 'ribbon banner', W, 560, [p(poly([(0, 80), (140, 80), (140, 0), (860, 0), (860, 80), (1000, 80), (900, 270), (1000, 460), (860, 460), (860, 560), (140, 560), (140, 460), (0, 460), (100, 270)]))], (160, 40, 840, 520))
    item(b, 'pergamino', C, 'Pergamino', 'scroll pergamino', W, 700, [p(rr(60, 0, 880, 640, 40)), p(D().m(60, 0).c(0, 0, 0, 120, 60, 120).l(60, 0).z()), p(D().m(940, 640).c(1000, 640, 1000, 520, 940, 520).l(940, 640).z())], (110, 60, 890, 580))
    item(b, 'nota', C, 'Nota con esquina', 'note folded corner nota', W, 800, [p(poly([(0, 0), (780, 0), (1000, 220), (1000, 800), (0, 800)])), fina(poly([(780, 0), (780, 220), (1000, 220)], False))], (40, 40, 760, 780))
    item(b, 'onda', C, 'Onda', 'wave', W, 500, [p(D().m(0, 60).c(200, -80, 300, 200, 500, 60).c(700, -80, 800, 200, 1000, 60).l(1000, 440).c(800, 580, 700, 300, 500, 440).c(300, 580, 200, 300, 0, 440).z())], (60, 120, 940, 400))
    item(b, 'prohibido', C, 'Prohibido', 'no forbidden not allowed', W, 1000, [p(ell(500, 500, 480, 480)), solido(D().m(190, 280).l(280, 190).l(810, 720).l(720, 810).z(), L)], (150, 150, 850, 850))
    item(b, 'verificar', C, 'Marca de verificación', 'check tick ok correcto', W, 800, [p(poly([(0, 450), (150, 300), (380, 530), (850, 0), (1000, 150), (380, 830)]))])
    item(b, 'pastel', C, 'Sector circular', 'pie chart sector', W, 1000, [p(sector(500, 500, 500, 500, -90, 180))], (300, 300, 800, 800))
    item(b, 'arco-bloque', C, 'Arco de bloque', 'block arc semicircle', W, 600, [p(D().m(0, 600).a(500, 600, 1000, 600, 0, 1).l(750, 600).a(250, 300, 250, 600, 0, 0).z())])
    item(b, 'llamada', C, 'Línea de llamada', 'callout line', W, 600, [p(rr(0, 0, 1000, 400)), fina(linea(300, 400, 120, 600))], (40, 40, 960, 360))
    item(b, 'sticker', C, 'Etiqueta', 'tag label etiqueta', W, 600, [p(poly([(0, 100), (700, 100), (1000, 300), (700, 500), (0, 500)])), detalle(ell(120, 300, 40, 40), BLANCO)], (200, 130, 680, 470))
    item(b, 'cuadro-texto', C, 'Cuadro de texto', 'text box texto', W, 400, [(rr(0, 0, 1000, 400), 'ffffff00', N, 0, '')], (20, 20, 980, 380))
    return b


# =========================================================================================== flujo

def flujo():
    b = lib('flujo', 'Flujo ampliado')
    C = 'Diagrama de flujo'
    item(b, 'proceso', C, 'Proceso', 'process proceso paso', 1000, 600, [p(rr(0, 0, 1000, 600))])
    item(b, 'proceso-alt', C, 'Proceso alternativo', 'alternate process', 1000, 600, [p(rr(0, 0, 1000, 600, 140))])
    item(b, 'decision', C, 'Decisión', 'decision si no condicion', 1000, 700, [p(poly([(500, 0), (1000, 350), (500, 700), (0, 350)]))], (250, 175, 750, 525))
    item(b, 'datos', C, 'Datos (entrada/salida)', 'data input output entrada salida', 1000, 600, [p(poly([(200, 0), (1000, 0), (800, 600), (0, 600)]))], (180, 40, 820, 560))
    item(b, 'predefinido', C, 'Proceso predefinido', 'predefined process subrutina', 1000, 600, [p(rr(0, 0, 1000, 600)), fina(linea(120, 0, 120, 600)), fina(linea(880, 0, 880, 600))], (140, 40, 860, 560))
    item(b, 'documento', C, 'Documento', 'document documento', 1000, 700, [p(D().m(0, 0).l(1000, 0).l(1000, 560).c(800, 460, 650, 460, 500, 560).c(350, 660, 150, 660, 0, 560).z())], (40, 40, 960, 520))
    item(b, 'multidoc', C, 'Varios documentos', 'multidocument documentos', 1000, 760, [
        p(D().m(120, 0).l(1000, 0).l(1000, 520).l(880, 520).l(880, 580).l(760, 580).l(760, 560).l(120, 560).z()),
        p(D().m(60, 60).l(880, 60).l(880, 520).c(700, 440, 550, 440, 400, 530).c(270, 600, 140, 600, 60, 540).z()),
        p(D().m(0, 120).l(820, 120).l(820, 580).c(640, 500, 490, 500, 340, 590).c(210, 660, 80, 660, 0, 600).z())], (40, 150, 760, 550))
    item(b, 'terminador', C, 'Terminador (inicio/fin)', 'terminator start end inicio fin', 1000, 500, [p(rr(0, 0, 1000, 500, 250))], (200, 40, 800, 460))
    item(b, 'preparacion', C, 'Preparación', 'preparation hexagon', 1000, 600, [p(poly([(180, 0), (820, 0), (1000, 300), (820, 600), (180, 600), (0, 300)]))], (180, 40, 820, 560))
    item(b, 'entrada-manual', C, 'Entrada manual', 'manual input teclado', 1000, 600, [p(poly([(0, 160), (1000, 0), (1000, 600), (0, 600)]))], (40, 200, 960, 580))
    item(b, 'operacion-manual', C, 'Operación manual', 'manual operation', 1000, 600, [p(poly([(0, 0), (1000, 0), (800, 600), (200, 600)]))], (180, 40, 820, 560))
    item(b, 'conector', C, 'Conector', 'connector punto de union', 600, 600, [p(ell(300, 300, 300, 300))], (100, 100, 500, 500))
    item(b, 'fuera-pagina', C, 'Conector fuera de página', 'off page connector', 600, 700, [p(poly([(0, 0), (600, 0), (600, 450), (300, 700), (0, 450)]))], (40, 40, 560, 420))
    item(b, 'cinta-perforada', C, 'Cinta perforada', 'punched tape', 1000, 600, [p(D().m(0, 80).c(200, -60, 300, 220, 500, 80).c(700, -60, 800, 220, 1000, 80).l(1000, 520).c(800, 660, 700, 380, 500, 520).c(300, 660, 200, 380, 0, 520).z())], (40, 150, 960, 450))
    item(b, 'tarjeta', C, 'Tarjeta perforada', 'punched card tarjeta', 1000, 600, [p(poly([(200, 0), (1000, 0), (1000, 600), (0, 600), (0, 200)]))], (60, 80, 960, 560))
    item(b, 'union-suma', C, 'Unión de suma', 'summing junction suma', 600, 600, [p(ell(300, 300, 300, 300)), fina(linea(88, 88, 512, 512)), fina(linea(512, 88, 88, 512))], (100, 100, 500, 500))
    item(b, 'o', C, 'O lógico', 'or junction o', 600, 600, [p(ell(300, 300, 300, 300)), fina(linea(300, 0, 300, 600)), fina(linea(0, 300, 600, 300))], (100, 100, 500, 500))
    item(b, 'intercalar', C, 'Intercalar', 'collate', 600, 800, [p(poly([(0, 0), (600, 0), (0, 800), (600, 800)]))])
    item(b, 'ordenar', C, 'Ordenar', 'sort', 800, 800, [p(poly([(400, 0), (800, 400), (400, 800), (0, 400)])), fina(linea(0, 400, 800, 400))], (200, 200, 600, 600))
    item(b, 'extraer', C, 'Extraer', 'extract triangle', 800, 700, [p(poly([(400, 0), (800, 700), (0, 700)]))], (200, 350, 600, 680))
    item(b, 'fusionar', C, 'Fusionar', 'merge triangle', 800, 700, [p(poly([(0, 0), (800, 0), (400, 700)]))], (200, 40, 600, 330))
    item(b, 'base-datos', C, 'Base de datos', 'database disk cylinder almacenamiento', 700, 900, [p(D().m(0, 150).a(350, 150, 700, 150, 0, 1).l(700, 750).a(350, 150, 0, 750, 0, 1).z()), fina(D().m(0, 150).a(350, 150, 700, 150, 0, 0))], (30, 330, 670, 780))
    item(b, 'almacen-interno', C, 'Almacenamiento interno', 'internal storage', 1000, 700, [p(rr(0, 0, 1000, 700)), fina(linea(130, 0, 130, 700)), fina(linea(0, 130, 1000, 130))], (150, 150, 980, 680))
    item(b, 'acceso-secuencial', C, 'Acceso secuencial', 'sequential access tape cinta', 800, 800, [p(ell(400, 400, 380, 380) + ' ' + poly([(400, 780), (800, 780)], False)), fina(linea(400, 780, 800, 780))], (150, 150, 650, 650))
    item(b, 'acceso-directo', C, 'Almacenamiento de acceso directo', 'direct access storage', 1000, 600, [p(D().m(150, 0).l(850, 0).a(150, 300, 850, 600, 0, 1).l(150, 600).a(150, 300, 150, 0, 0, 1).z()), fina(D().m(850, 0).a(150, 300, 850, 600, 0, 0))], (180, 60, 740, 540))
    item(b, 'retraso', C, 'Retraso', 'delay espera', 1000, 600, [p(D().m(0, 0).l(600, 0).a(400, 300, 600, 600, 0, 1).l(0, 600).z())], (40, 40, 700, 560))
    item(b, 'pantalla', C, 'Pantalla', 'display screen monitor', 1000, 600, [p(D().m(0, 300).l(220, 0).l(780, 0).a(220, 300, 780, 600, 0, 1).l(220, 600).z())], (230, 40, 780, 560))
    item(b, 'comentario', C, 'Nota (comentario)', 'annotation comment nota', 400, 800, [fina(poly([(400, 0), (0, 0), (0, 800), (400, 800)], False))])
    item(b, 'linea-tiempo', C, 'Cabecera de carril', 'swimlane header lane carril', 1000, 700, [p(rr(0, 0, 1000, 700)), p(rr(0, 0, 1000, 130))], (20, 150, 980, 680))
    item(b, 'inicio', C, 'Inicio', 'start begin', 1000, 500, [p(rr(0, 0, 1000, 500, 250), '90d090')], (200, 40, 800, 460))
    item(b, 'fin', C, 'Fin', 'end stop', 1000, 500, [p(rr(0, 0, 1000, 500, 250), 'e8a0a0')], (200, 40, 800, 460))
    return b


# =========================================================================================== UML

def uml():
    b = lib('uml', 'UML')
    C = 'UML'
    item(b, 'clase', C, 'Clase', 'class clase', 1000, 800, [p(rr(0, 0, 1000, 800)), fina(linea(0, 200, 1000, 200)), fina(linea(0, 500, 1000, 500))], (30, 20, 970, 190))
    item(b, 'clase-simple', C, 'Clase (dos compartimentos)', 'class simple', 1000, 600, [p(rr(0, 0, 1000, 600)), fina(linea(0, 220, 1000, 220))], (30, 20, 970, 210))
    item(b, 'clase-abstracta', C, 'Clase abstracta', 'abstract class', 1000, 800, [p(rr(0, 0, 1000, 800)), fina(linea(0, 200, 1000, 200)), fina(linea(0, 500, 1000, 500)), fina(linea(120, 150, 880, 150), L, 0)], (30, 20, 970, 190))
    item(b, 'interfaz', C, 'Interfaz', 'interface interfaz', 1000, 600, [p(rr(0, 0, 1000, 600)), fina(linea(0, 260, 1000, 260))], (30, 20, 970, 250))
    item(b, 'interfaz-circulo', C, 'Interfaz (círculo)', 'interface lollipop', 400, 400, [p(ell(200, 200, 200, 200))], (50, 50, 350, 350))
    item(b, 'enumeracion', C, 'Enumeración', 'enumeration enum', 1000, 600, [p(rr(0, 0, 1000, 600)), fina(linea(0, 240, 1000, 240))], (30, 20, 970, 230))
    item(b, 'actor', C, 'Actor', 'actor stick figure usuario persona', 500, 1000, [fina(ell(250, 100, 100, 100)), fina(linea(250, 200, 250, 600)), fina(linea(30, 330, 470, 330)), fina(linea(250, 600, 40, 960)), fina(linea(250, 600, 460, 960))], (0, 0, 0, 0))
    item(b, 'caso-uso', C, 'Caso de uso', 'use case caso uso', 1000, 560, [p(ell(500, 280, 500, 280))], (130, 120, 870, 440))
    item(b, 'sistema', C, 'Límite del sistema', 'system boundary', 1000, 1000, [p(rr(0, 0, 1000, 1000), 'ffffff00')], (20, 10, 980, 120))
    item(b, 'paquete', C, 'Paquete', 'package paquete', 1000, 800, [p(poly([(0, 0), (400, 0), (400, 120), (1000, 120), (1000, 800), (0, 800)])), fina(linea(0, 120, 400, 120))], (30, 150, 970, 780))
    item(b, 'componente', C, 'Componente', 'component componente', 1000, 700, [p(rr(80, 0, 920, 700)), p(rr(0, 120, 200, 110)), p(rr(0, 470, 200, 110))], (240, 40, 960, 660))
    item(b, 'nodo', C, 'Nodo', 'node nodo 3d servidor', 1000, 850, [p(poly([(0, 180), (180, 0), (1000, 0), (1000, 670), (820, 850), (0, 850)])), fina(poly([(0, 180), (820, 180), (820, 850)], False)), fina(linea(820, 180, 1000, 0))], (30, 210, 790, 820))
    item(b, 'artefacto', C, 'Artefacto', 'artifact artefacto', 800, 1000, [p(poly([(0, 0), (580, 0), (800, 220), (800, 1000), (0, 1000)])), fina(poly([(580, 0), (580, 220), (800, 220)], False))], (40, 240, 760, 960))
    item(b, 'nota-uml', C, 'Nota', 'note nota comentario', 1000, 700, [p(poly([(0, 0), (800, 0), (1000, 200), (1000, 700), (0, 700)])), fina(poly([(800, 0), (800, 200), (1000, 200)], False))], (40, 40, 780, 680))
    item(b, 'estado', C, 'Estado', 'state estado', 1000, 600, [p(rr(0, 0, 1000, 600, 160)), fina(linea(0, 190, 1000, 190))], (30, 20, 970, 180))
    item(b, 'estado-simple', C, 'Estado (simple)', 'state simple', 1000, 500, [p(rr(0, 0, 1000, 500, 200))], (60, 40, 940, 460))
    item(b, 'estado-inicial', C, 'Estado inicial', 'initial state', 400, 400, [solido(ell(200, 200, 200, 200))])
    item(b, 'estado-final', C, 'Estado final', 'final state', 400, 400, [p(ell(200, 200, 200, 200), BLANCO), solido(ell(200, 200, 120, 120))])
    item(b, 'decision-uml', C, 'Decisión / fusión', 'decision merge', 500, 500, [p(poly([(250, 0), (500, 250), (250, 500), (0, 250)]))], (125, 125, 375, 375))
    item(b, 'barra', C, 'Barra de bifurcación', 'fork join bar bifurcacion', 1000, 100, [solido(rr(0, 0, 1000, 100))])
    item(b, 'objeto', C, 'Objeto', 'object objeto', 1000, 500, [p(rr(0, 0, 1000, 500))], (30, 30, 970, 470))
    item(b, 'linea-vida', C, 'Línea de vida', 'lifeline linea de vida', 1000, 1400, [p(rr(0, 0, 1000, 220)), (poly([(500, 220), (500, 1400)], False), N, L, 0, ''), fina(linea(500, 220, 500, 1400))], (30, 20, 970, 200))
    item(b, 'activacion', C, 'Barra de activación', 'activation focus', 160, 700, [p(rr(0, 0, 160, 700))])
    item(b, 'destruccion', C, 'Destrucción', 'destroy x terminate', 400, 400, [fina(linea(0, 0, 400, 400)), fina(linea(400, 0, 0, 400))])
    item(b, 'frame', C, 'Marco de interacción', 'frame fragment combined', 1000, 800, [p(rr(0, 0, 1000, 800), 'ffffff00'), p(poly([(0, 0), (330, 0), (330, 80), (260, 150), (0, 150)]))], (20, 8, 300, 130))
    item(b, 'borde', C, 'Frontera (boundary)', 'boundary robustness', 1000, 800, [fina(ell(640, 400, 360, 360)), fina(linea(0, 400, 280, 400)), fina(linea(0, 140, 0, 660))], (440, 250, 840, 550))
    item(b, 'control', C, 'Control', 'control robustness', 800, 900, [p(ell(400, 480, 360, 360)), p(poly([(400, 120), (520, 40), (520, 200)]), L, N)], (100, 200, 700, 760))
    item(b, 'entidad', C, 'Entidad', 'entity robustness', 800, 900, [p(ell(400, 400, 360, 360)), fina(linea(40, 880, 760, 880))], (100, 150, 700, 650))
    item(b, 'senal', C, 'Envío de señal', 'signal send', 1000, 500, [p(poly([(0, 0), (800, 0), (1000, 250), (800, 500), (0, 500)]))], (40, 40, 780, 460))
    item(b, 'recepcion', C, 'Recepción de señal', 'signal receive', 1000, 500, [p(poly([(0, 0), (1000, 0), (1000, 500), (0, 500), (200, 250)]))], (230, 40, 960, 460))
    item(b, 'agregacion', C, 'Rombo de agregación', 'aggregation diamond', 300, 160, [p(poly([(0, 80), (150, 0), (300, 80), (150, 160)]), BLANCO)])
    item(b, 'composicion', C, 'Rombo de composición', 'composition diamond', 300, 160, [solido(poly([(0, 80), (150, 0), (300, 80), (150, 160)]))])
    item(b, 'herencia', C, 'Triángulo de herencia', 'generalization triangle', 200, 240, [p(poly([(0, 120), (200, 0), (200, 240)]), BLANCO)])
    return b


# =========================================================================================== BPMN

def bpmn():
    b = lib('bpmn', 'BPMN')
    C = 'BPMN'
    item(b, 'tarea', C, 'Tarea', 'task tarea actividad', 1000, 640, [p(rr(0, 0, 1000, 640, 100))], (40, 40, 960, 600))
    item(b, 'subproceso', C, 'Subproceso', 'sub process subproceso', 1000, 640, [p(rr(0, 0, 1000, 640, 100)), p(rr(450, 520, 100, 100), BLANCO), fina(linea(470, 570, 530, 570), L, 0), fina(linea(500, 540, 500, 600), L, 0)], (40, 40, 960, 500))
    item(b, 'actividad-llamada', C, 'Actividad de llamada', 'call activity', 1000, 640, [p(rr(0, 0, 1000, 640, 100), F, L, 6)], (40, 40, 960, 600))
    item(b, 'tarea-usuario', C, 'Tarea de usuario', 'user task usuario', 1000, 640, [p(rr(0, 0, 1000, 640, 100)), fina(ell(105, 110, 28, 28)), fina(D().m(55, 190).c(55, 140, 155, 140, 155, 190).l(55, 190))], (190, 40, 960, 600))
    item(b, 'tarea-servicio', C, 'Tarea de servicio', 'service task', 1000, 640, [p(rr(0, 0, 1000, 640, 100)), fina(ell(100, 110, 36, 36)), p(poly(estrella(100, 110, 58, 40, 8)), 'ffffff00')], (190, 40, 960, 600))
    item(b, 'evento-inicio', C, 'Evento de inicio', 'start event inicio', 500, 500, [p(ell(250, 250, 250, 250), 'c0e8c0')], (60, 60, 440, 440))
    item(b, 'evento-intermedio', C, 'Evento intermedio', 'intermediate event', 500, 500, [p(ell(250, 250, 250, 250)), fina(ell(250, 250, 205, 205))], (60, 60, 440, 440))
    item(b, 'evento-fin', C, 'Evento de fin', 'end event fin', 500, 500, [p(ell(250, 250, 250, 250), 'f0b0b0', L, 8)], (60, 60, 440, 440))
    item(b, 'evento-mensaje', C, 'Evento de mensaje', 'message event', 500, 500, [p(ell(250, 250, 250, 250)), fina(ell(250, 250, 205, 205)), fina(rr(130, 160, 240, 180)), fina(poly([(130, 160), (250, 270), (370, 160)], False))])
    item(b, 'evento-temporizador', C, 'Evento temporizador', 'timer event reloj', 500, 500, [p(ell(250, 250, 250, 250)), fina(ell(250, 250, 205, 205)), fina(ell(250, 250, 130, 130)), fina(poly([(250, 160), (250, 250), (310, 285)], False))])
    item(b, 'compuerta-x', C, 'Compuerta exclusiva', 'exclusive gateway xor', 600, 600, [p(poly([(300, 0), (600, 300), (300, 600), (0, 300)])), fina(linea(200, 200, 400, 400), L, 6), fina(linea(400, 200, 200, 400), L, 6)], (150, 150, 450, 450))
    item(b, 'compuerta-mas', C, 'Compuerta paralela', 'parallel gateway and', 600, 600, [p(poly([(300, 0), (600, 300), (300, 600), (0, 300)])), fina(linea(300, 150, 300, 450), L, 6), fina(linea(150, 300, 450, 300), L, 6)], (150, 150, 450, 450))
    item(b, 'compuerta-o', C, 'Compuerta inclusiva', 'inclusive gateway or', 600, 600, [p(poly([(300, 0), (600, 300), (300, 600), (0, 300)])), fina(ell(300, 300, 130, 130), L, 6)], (150, 150, 450, 450))
    item(b, 'compuerta-eventos', C, 'Compuerta basada en eventos', 'event based gateway', 600, 600, [p(poly([(300, 0), (600, 300), (300, 600), (0, 300)])), fina(ell(300, 300, 150, 150)), fina(poly(regular(300, 300, 95, 5)))], (150, 150, 450, 450))
    item(b, 'objeto-datos', C, 'Objeto de datos', 'data object documento', 640, 800, [p(poly([(0, 0), (440, 0), (640, 200), (640, 800), (0, 800)])), fina(poly([(440, 0), (440, 200), (640, 200)], False))], (30, 230, 610, 780))
    item(b, 'almacen-datos', C, 'Almacén de datos', 'data store', 800, 800, [p(D().m(0, 140).a(400, 140, 800, 140, 0, 1).l(800, 660).a(400, 140, 0, 660, 0, 1).z()), fina(D().m(0, 140).a(400, 140, 800, 140, 0, 0)), fina(D().m(0, 240).a(400, 140, 800, 240, 0, 0))], (40, 330, 760, 760))
    item(b, 'anotacion', C, 'Anotación de texto', 'text annotation anotacion', 400, 800, [fina(poly([(300, 0), (0, 0), (0, 800), (300, 800)], False))], (40, 40, 400, 760))
    item(b, 'piscina', C, 'Piscina (pool)', 'pool piscina', 1000, 500, [p(rr(0, 0, 1000, 500), 'ffffff00'), p(rr(0, 0, 100, 500))], (130, 20, 980, 480))
    item(b, 'carril', C, 'Carril (lane)', 'lane carril', 1000, 300, [p(rr(0, 0, 1000, 300), 'ffffff00'), p(rr(0, 0, 100, 300))], (130, 20, 980, 280))
    item(b, 'mensaje', C, 'Mensaje', 'message sobre carta', 500, 340, [p(rr(0, 0, 500, 340)), fina(poly([(0, 0), (250, 190), (500, 0)], False))], (30, 150, 470, 330))
    item(b, 'grupo', C, 'Grupo', 'group agrupacion', 1000, 700, [p(rr(0, 0, 1000, 700, 60), 'ffffff00')], (20, 20, 980, 680))
    item(b, 'transaccion', C, 'Transacción', 'transaction', 1000, 640, [p(rr(0, 0, 1000, 640, 100)), fina(rr(30, 30, 940, 580, 80))], (60, 60, 940, 580))
    return b


# =========================================================================================== red

def red():
    b = lib('red', 'Red e infraestructura')
    C = 'Red'
    pie = (0, 760, 1000, 1000)
    item(b, 'pc', C, 'PC de sobremesa', 'computer desktop pc ordenador', 1000, 1000, [
        p(rr(60, 40, 880, 560, 40)), detalle(rr(130, 110, 740, 420, 10), CIELO), p(rr(440, 600, 120, 100)), p(rr(260, 700, 480, 60, 20))], pie)
    item(b, 'portatil', C, 'Portátil', 'laptop portatil notebook', 1000, 1000, [
        p(rr(150, 60, 700, 500, 40)), detalle(rr(210, 120, 580, 380, 10), CIELO), p(poly([(60, 600), (940, 600), (1000, 740), (0, 740)]))], pie)
    item(b, 'servidor', C, 'Servidor', 'server servidor', 1000, 1000, [
        p(rr(150, 20, 700, 220, 30)), p(rr(150, 270, 700, 220, 30)), p(rr(150, 520, 700, 220, 30)),
        solido(ell(260, 130, 30, 30), VERDE), solido(ell(260, 380, 30, 30), AMBAR), solido(ell(260, 630, 30, 30), VERDE),
        fina(linea(360, 130, 760, 130)), fina(linea(360, 380, 760, 380)), fina(linea(360, 630, 760, 630))], pie)
    item(b, 'router', C, 'Router', 'router encaminador wifi', 1000, 1000, [
        fina(linea(240, 440, 130, 60), L, 8), fina(linea(760, 440, 870, 60), L, 8), p(rr(0, 440, 1000, 300, 60)),
        solido(ell(150, 590, 28, 28), VERDE), solido(ell(250, 590, 28, 28), 'a0d0a0'), solido(ell(350, 590, 28, 28), 'a0d0a0'), fina(linea(560, 590, 880, 590))], pie)
    item(b, 'switch', C, 'Conmutador (switch)', 'switch conmutador', 1000, 1000, [
        p(rr(0, 300, 1000, 340, 50))] + [detalle(rr(60 + i * 115, 400, 85, 140, 8), 'e0e0e0') for i in range(8)], pie)
    item(b, 'hub', C, 'Concentrador (hub)', 'hub concentrador', 1000, 1000, [
        p(rr(0, 340, 1000, 260, 40))] + [detalle(rr(70 + i * 150, 420, 100, 100, 8), 'e0e0e0') for i in range(6)], pie)
    ladr = [fina(linea(0, 150 + i * 150, 1000, 150 + i * 150)) for i in range(4)]
    for i in range(5):
        for j in range(4):
            if (j % 2 == 0 and i > 0) or (j % 2 == 1 and i > 0 and i < 5):
                ladr.append(fina(linea(i * 200 - (0 if j % 2 == 0 else 100), j * 150, i * 200 - (0 if j % 2 == 0 else 100), (j + 1) * 150)))
    item(b, 'cortafuegos', C, 'Cortafuegos (firewall)', 'firewall cortafuegos muro', 1000, 1000, [p(rr(0, 100, 1000, 600))] + ladr[:4] + [fina(linea(250 + 250 * k, 100 + 150 * j, 250 + 250 * k, 250 + 150 * j)) for j in (0, 2) for k in range(3)] + [fina(linea(125 + 250 * k, 250 + 150 * j, 125 + 250 * k, 400 + 150 * j)) for j in (0, 2) for k in range(4) if 125 + 250 * k < 1000], pie)
    item(b, 'nube-red', C, 'Nube / Internet', 'cloud internet nube', 1000, 700, [p(D().m(250, 680).c(100, 680, 0, 590, 0, 470).c(0, 370, 70, 300, 170, 280).c(160, 140, 270, 30, 400, 30).c(500, 30, 580, 80, 620, 150).c(660, 120, 710, 100, 760, 100).c(880, 100, 960, 200, 940, 310).c(990, 350, 1000, 410, 1000, 460).c(1000, 590, 920, 680, 800, 680).z())], (140, 200, 880, 640))
    item(b, 'internet', C, 'Internet (globo)', 'globe world internet mundo', 1000, 1000, [p(ell(500, 450, 440, 440)), fina(ell(500, 450, 180, 440)), fina(linea(60, 450, 940, 450)), fina(D().m(110, 250).c(300, 330, 700, 330, 890, 250)), fina(D().m(110, 650).c(300, 570, 700, 570, 890, 650))], pie)
    item(b, 'impresora', C, 'Impresora', 'printer impresora', 1000, 1000, [
        p(rr(250, 60, 500, 260)), p(rr(40, 300, 920, 360, 50)), detalle(rr(220, 520, 560, 330), BLANCO), fina(linea(300, 620, 700, 620)), fina(linea(300, 720, 700, 720)), solido(ell(820, 420, 28, 28), VERDE)], pie)
    item(b, 'movil', C, 'Teléfono móvil', 'mobile phone smartphone movil', 560, 1000, [p(rr(0, 0, 560, 800, 70)), detalle(rr(50, 110, 460, 520, 10), CIELO), solido(ell(280, 710, 30, 30), GRIS2)], (0, 810, 560, 1000))
    item(b, 'tablet', C, 'Tableta', 'tablet', 1000, 1000, [p(rr(0, 80, 1000, 680, 60)), detalle(rr(70, 150, 860, 540, 10), CIELO), solido(ell(500, 725, 24, 24), GRIS2)], pie)
    item(b, 'base-datos', C, 'Base de datos', 'database db', 1000, 1000, [p(D().m(150, 100).a(350, 100, 850, 100, 0, 1).l(850, 600).a(350, 100, 150, 600, 0, 1).z()), fina(D().m(150, 100).a(350, 100, 850, 100, 0, 0)), fina(D().m(150, 250).a(350, 100, 850, 250, 0, 0)), fina(D().m(150, 400).a(350, 100, 850, 400, 0, 0))], pie)
    item(b, 'punto-acceso', C, 'Punto de acceso Wi-Fi', 'access point wifi inalambrico', 1000, 1000, [
        p(rr(100, 500, 800, 200, 60)), solido(ell(240, 600, 24, 24), VERDE), solido(ell(330, 600, 24, 24), 'a0d0a0'),
        fina(D().m(300, 330).c(400, 220, 600, 220, 700, 330), L, 8), fina(D().m(380, 410).c(440, 350, 560, 350, 620, 410), L, 8), solido(ell(500, 450, 22, 22))], pie)
    item(b, 'modem', C, 'Módem', 'modem', 1000, 1000, [p(rr(60, 300, 880, 380, 50)), solido(ell(200, 480, 28, 28), VERDE), solido(ell(300, 480, 28, 28), AMBAR), solido(ell(400, 480, 28, 28), 'a0d0a0'), fina(linea(250, 300, 150, 80), L, 8)], pie)
    item(b, 'nas', C, 'Almacenamiento en red (NAS)', 'nas storage almacenamiento', 1000, 1000, [p(rr(200, 0, 600, 780, 40))] + [detalle(rr(250, 60 + i * 180, 500, 150, 10), 'e0e0e0') for i in range(4)], pie)
    item(b, 'camara-ip', C, 'Cámara IP', 'camera ip camara vigilancia', 1000, 1000, [p(rr(80, 200, 640, 360, 60)), detalle(ell(720, 380, 150, 150), CIELO), p(poly([(300, 560), (500, 560), (440, 740), (360, 740)]))], pie)
    item(b, 'usuario', C, 'Usuario', 'user person usuario', 1000, 1000, [p(ell(500, 220, 190, 190)), p(D().m(100, 800).c(100, 480, 300, 440, 500, 440).c(700, 440, 900, 480, 900, 800).z())], pie)
    item(b, 'antena', C, 'Antena', 'antenna antena radio', 1000, 1000, [p(poly([(500, 250), (700, 800), (300, 800)])), solido(ell(500, 200, 40, 40)), fina(D().m(380, 90).c(330, 160, 330, 240, 380, 310), L, 6), fina(D().m(620, 90).c(670, 160, 670, 240, 620, 310), L, 6), fina(D().m(280, 40).c(190, 150, 190, 250, 280, 360), L, 6), fina(D().m(720, 40).c(810, 150, 810, 250, 720, 360), L, 6)], pie)
    item(b, 'balanceador', C, 'Balanceador de carga', 'load balancer balanceador', 1000, 1000, [p(rr(150, 280, 700, 300, 50)), fina(linea(250, 430, 750, 430), L, 6), solido(poly([(740, 380), (820, 430), (740, 480)])), solido(poly([(260, 380), (180, 430), (260, 480)]))], pie)
    item(b, 'cable', C, 'Cable de red', 'cable ethernet rj45', 1000, 400, [p(rr(0, 120, 220, 160, 30)), fina(linea(220, 200, 780, 200), L, 10), p(rr(780, 120, 220, 160, 30))])
    return b


# =========================================================================================== plano

def plano():
    b = lib('plano', 'Planos de planta')
    C = 'Plano'
    item(b, 'muro', C, 'Muro', 'wall muro pared', 1000, 100, [p(rr(0, 0, 1000, 100), '808080')])
    item(b, 'muro-hueco', C, 'Muro con hueco', 'wall gap', 1000, 100, [p(rr(0, 0, 350, 100), '808080'), p(rr(650, 0, 350, 100), '808080')])
    item(b, 'puerta', C, 'Puerta', 'door puerta', 1000, 1000, [fina(linea(0, 0, 0, 1000)), (D().m(0, 0).a(1000, 1000, 1000, 1000, 0, 0).l(0, 1000).z().__str__(), 'ffffff00', L, 0, '')])
    item(b, 'puerta-doble', C, 'Puerta doble', 'double door', 1600, 800, [
        fina(D().m(0, 800).l(0, 0).a(800, 800, 800, 800, 0, 1)), fina(D().m(1600, 800).l(1600, 0).a(800, 800, 800, 800, 0, 0))])
    item(b, 'puerta-corredera', C, 'Puerta corredera', 'sliding door', 1000, 200, [p(rr(0, 40, 500, 60), BLANCO), p(rr(500, 100, 500, 60), BLANCO), fina(linea(0, 100, 1000, 100), GRIS2)])
    item(b, 'ventana', C, 'Ventana', 'window ventana', 1000, 160, [p(rr(0, 0, 1000, 160), BLANCO), fina(linea(0, 80, 1000, 80))])
    item(b, 'ventana-doble', C, 'Ventana doble', 'double window', 1000, 160, [p(rr(0, 0, 1000, 160), BLANCO), fina(linea(0, 80, 1000, 80)), fina(linea(500, 0, 500, 160))])
    item(b, 'cama-individual', C, 'Cama individual', 'single bed cama', 500, 1000, [p(rr(0, 0, 500, 1000, 30), BLANCO), p(rr(50, 50, 400, 200, 40), 'e8e8f0'), fina(linea(0, 330, 500, 330))])
    item(b, 'cama-doble', C, 'Cama doble', 'double bed cama matrimonio', 800, 1000, [p(rr(0, 0, 800, 1000, 30), BLANCO), p(rr(50, 50, 320, 200, 40), 'e8e8f0'), p(rr(430, 50, 320, 200, 40), 'e8e8f0'), fina(linea(0, 330, 800, 330))])
    item(b, 'mesa', C, 'Mesa rectangular', 'table mesa', 1000, 560, [p(rr(0, 0, 1000, 560, 20), 'e0cfa8')])
    item(b, 'mesa-redonda', C, 'Mesa redonda', 'round table mesa redonda', 1000, 1000, [p(ell(500, 500, 500, 500), 'e0cfa8')])
    item(b, 'silla', C, 'Silla', 'chair silla', 600, 600, [p(rr(60, 0, 480, 120, 40), 'c8b080'), p(rr(40, 140, 520, 420, 50), 'e0cfa8')])
    item(b, 'sofa', C, 'Sofá', 'sofa couch', 1000, 450, [p(rr(0, 0, 1000, 450, 50), 'b8c8d8'), p(rr(80, 50, 840, 120, 30), 'a8b8c8'), p(rr(80, 170, 840, 230, 30), 'c8d8e8')])
    item(b, 'sillon', C, 'Sillón', 'armchair sillon', 500, 500, [p(rr(0, 0, 500, 500, 50), 'b8c8d8'), p(rr(60, 40, 380, 100, 30), 'a8b8c8'), p(rr(60, 140, 380, 310, 30), 'c8d8e8')])
    item(b, 'inodoro', C, 'Inodoro', 'toilet wc inodoro', 450, 700, [p(rr(50, 0, 350, 220, 30), BLANCO), p(ell(225, 470, 200, 230), BLANCO), fina(ell(225, 470, 120, 150))])
    item(b, 'lavabo', C, 'Lavabo', 'sink basin lavabo', 700, 500, [p(rr(0, 0, 700, 500, 70), BLANCO), p(ell(350, 260, 240, 170), BLANCO), solido(ell(350, 90, 30, 30), GRIS2)])
    item(b, 'banera', C, 'Bañera', 'bathtub banera bañera', 1000, 500, [p(rr(0, 0, 1000, 500, 70), BLANCO), p(rr(60, 60, 880, 380, 120), 'e0f0f8'), solido(ell(900, 250, 24, 24), GRIS2)])
    item(b, 'ducha', C, 'Ducha', 'shower ducha', 700, 700, [p(rr(0, 0, 700, 700), BLANCO), fina(linea(0, 0, 700, 700), GRIS2), solido(ell(350, 350, 50, 50), GRIS2)])
    item(b, 'cocina', C, 'Cocina (fogones)', 'stove cooker cocina', 700, 700, [p(rr(0, 0, 700, 700, 20), BLANCO)] + [p(ell(x, y, 120, 120), 'c8c8c8') for x in (190, 510) for y in (190, 510)])
    item(b, 'nevera', C, 'Nevera', 'fridge refrigerator nevera', 600, 700, [p(rr(0, 0, 600, 700, 20), BLANCO), fina(linea(0, 260, 600, 260)), fina(linea(520, 70, 520, 190)), fina(linea(520, 320, 520, 520))])
    item(b, 'fregadero', C, 'Fregadero', 'kitchen sink fregadero', 1000, 560, [p(rr(0, 0, 1000, 560, 20), BLANCO), p(rr(60, 70, 400, 420, 40), 'e0e8f0'), p(rr(540, 70, 400, 420, 40), 'e0e8f0')])
    item(b, 'escalera', C, 'Escalera', 'stairs escalera', 700, 1000, [p(rr(0, 0, 700, 1000), BLANCO)] + [fina(linea(0, 100 * i, 700, 100 * i)) for i in range(1, 10)] + [fina(linea(350, 950, 350, 150), L, 0), solido(poly([(290, 220), (350, 100), (410, 220)]))])
    item(b, 'armario', C, 'Armario', 'wardrobe closet armario', 1000, 400, [p(rr(0, 0, 1000, 400), BLANCO), fina(linea(500, 0, 500, 400)), fina(linea(0, 0, 500, 400), GRIS2), fina(linea(500, 0, 0, 400), GRIS2)])
    item(b, 'television', C, 'Televisión', 'tv television', 1000, 300, [p(rr(0, 0, 1000, 120), '404040'), p(poly([(350, 120), (650, 120), (800, 300), (200, 300)]), 'c0c0c0')])
    item(b, 'planta', C, 'Planta', 'plant planta maceta', 600, 600, [p(ell(300, 300, 300, 300), 'c8d8c0'), p(poly(estrella(300, 300, 270, 110, 8)), '70b070')])
    item(b, 'columna', C, 'Columna', 'column pilar', 300, 300, [p(rr(0, 0, 300, 300), '808080')])
    item(b, 'alfombra', C, 'Alfombra', 'rug carpet alfombra', 1000, 700, [p(rr(0, 0, 1000, 700, 30), 'e0d0c0'), fina(rr(60, 60, 880, 580, 10))])
    item(b, 'escritorio', C, 'Escritorio', 'desk escritorio', 1000, 500, [p(rr(0, 0, 1000, 500, 20), 'e0cfa8'), p(rr(350, 80, 300, 40), 'a0a0a0'), p(rr(400, 140, 200, 120), 'c0d8e8')])
    item(b, 'lavadora', C, 'Lavadora', 'washing machine lavadora', 600, 650, [p(rr(0, 0, 600, 650, 20), BLANCO), p(ell(300, 360, 190, 190), 'e0f0f8'), fina(ell(300, 360, 120, 120)), fina(linea(40, 70, 220, 70))])
    item(b, 'chimenea', C, 'Chimenea', 'fireplace chimenea', 1000, 400, [p(rr(0, 0, 1000, 400), 'b0a090'), p(rr(250, 100, 500, 300), '404040')])
    item(b, 'cotas', C, 'Cota', 'dimension cota medida', 1000, 160, [fina(linea(0, 80, 1000, 80), L, 0), fina(linea(0, 10, 0, 150)), fina(linea(1000, 10, 1000, 150)), solido(poly([(0, 80), (80, 50), (80, 110)])), solido(poly([(1000, 80), (920, 50), (920, 110)]))])
    item(b, 'norte', C, 'Indicador del norte', 'north arrow norte brujula', 600, 800, [p(poly([(300, 0), (480, 600), (300, 480), (120, 600)])), fina(linea(300, 0, 300, 480))])
    return b


# =========================================================================================== eléctrico

def electrico():
    b = lib('electrico', 'Eléctrico y electrónico')
    C = 'Eléctrico'
    N_ = 'Puertas lógicas'
    nf = (N, L, 0)
    # los símbolos son dibujos de línea: sin relleno (salvo los marcados)
    item(b, 'resistencia', C, 'Resistencia', 'resistor resistencia', 1000, 300, [fina(poly([(0, 150), (150, 150), (200, 0), (300, 300), (400, 0), (500, 300), (600, 0), (700, 300), (800, 150), (1000, 150)], False))], (200, 20, 800, 280))
    item(b, 'resistencia-iec', C, 'Resistencia (rectángulo)', 'resistor iec rectangular', 1000, 300, [fina(linea(0, 150, 250, 150)), p(rr(250, 20, 500, 260), BLANCO), fina(linea(750, 150, 1000, 150))], (250, 20, 750, 280))
    item(b, 'potenciometro', C, 'Resistencia variable', 'potentiometer variable potenciometro', 1000, 500, [fina(linea(0, 300, 250, 300)), p(rr(250, 170, 500, 260), BLANCO), fina(linea(750, 300, 1000, 300)), fina(linea(500, 0, 500, 170)), solido(poly([(430, 90), (500, 190), (570, 90)]))])
    item(b, 'condensador', C, 'Condensador', 'capacitor condensador', 600, 700, [fina(linea(0, 350, 250, 350)), fina(linea(250, 50, 250, 650), L, 12), fina(linea(350, 50, 350, 650), L, 12), fina(linea(350, 350, 600, 350))])
    item(b, 'condensador-pol', C, 'Condensador polarizado', 'electrolytic capacitor electrolitico', 600, 700, [fina(linea(0, 350, 250, 350)), fina(linea(250, 50, 250, 650), L, 12), fina(D().m(350, 50).c(310, 250, 310, 450, 350, 650), L, 12), fina(linea(350, 350, 600, 350)), fina(linea(130, 120, 130, 220)), fina(linea(80, 170, 180, 170))])
    item(b, 'bobina', C, 'Bobina (inductor)', 'inductor coil bobina', 1000, 300, [fina(D().m(0, 200).l(150, 200).a(75, 75, 300, 200, 0, 1).a(75, 75, 450, 200, 0, 1).a(75, 75, 600, 200, 0, 1).a(75, 75, 750, 200, 0, 1).l(1000, 200))], (150, 20, 850, 180))
    item(b, 'transformador', C, 'Transformador', 'transformer transformador', 1000, 800, [fina(D().m(300, 100).a(80, 80, 300, 260, 0, 0).a(80, 80, 300, 420, 0, 0).a(80, 80, 300, 580, 0, 0).a(80, 80, 300, 740, 0, 0)), fina(D().m(700, 100).a(80, 80, 700, 260, 0, 1).a(80, 80, 700, 420, 0, 1).a(80, 80, 700, 580, 0, 1).a(80, 80, 700, 740, 0, 1)), fina(linea(440, 80, 440, 760)), fina(linea(560, 80, 560, 760)), fina(linea(0, 100, 300, 100)), fina(linea(0, 740, 300, 740)), fina(linea(700, 100, 1000, 100)), fina(linea(700, 740, 1000, 740))])
    item(b, 'diodo', C, 'Diodo', 'diode diodo', 800, 500, [fina(linea(0, 250, 250, 250)), p(poly([(250, 50), (250, 450), (550, 250)]), BLANCO), fina(linea(550, 50, 550, 450), L, 12), fina(linea(550, 250, 800, 250))])
    item(b, 'led', C, 'LED', 'led light emitting diode diodo luminoso', 800, 650, [fina(linea(0, 350, 250, 350)), p(poly([(250, 150), (250, 550), (550, 350)]), BLANCO), fina(linea(550, 150, 550, 550), L, 12), fina(linea(550, 350, 800, 350)), fina(linea(380, 20, 480, 110)), solido(poly([(500, 130), (440, 110), (480, 70)])), fina(linea(500, 0, 600, 90)), solido(poly([(615, 110), (565, 80), (610, 50)]))])
    item(b, 'zener', C, 'Diodo Zener', 'zener diode', 800, 500, [fina(linea(0, 250, 250, 250)), p(poly([(250, 50), (250, 450), (550, 250)]), BLANCO), fina(poly([(500, 50), (550, 50), (550, 450), (600, 450)], False), L, 12), fina(linea(550, 250, 800, 250))])
    item(b, 'transistor-npn', C, 'Transistor NPN', 'npn transistor bjt', 800, 900, [fina(ell(400, 450, 340, 340)), fina(linea(0, 450, 250, 450)), fina(linea(250, 250, 250, 650), L, 14), fina(linea(250, 350, 600, 130)), fina(linea(600, 130, 600, 0)), fina(linea(250, 550, 600, 770)), fina(linea(600, 770, 600, 900)), solido(poly([(600, 770), (500, 760), (545, 695)]))])
    item(b, 'transistor-pnp', C, 'Transistor PNP', 'pnp transistor bjt', 800, 900, [fina(ell(400, 450, 340, 340)), fina(linea(0, 450, 250, 450)), fina(linea(250, 250, 250, 650), L, 14), fina(linea(250, 350, 600, 130)), fina(linea(600, 130, 600, 0)), fina(linea(250, 550, 600, 770)), fina(linea(600, 770, 600, 900)), solido(poly([(250, 350), (330, 295), (350, 355)]))])
    item(b, 'mosfet-n', C, 'MOSFET canal N', 'mosfet nmos transistor', 800, 900, [fina(linea(0, 450, 200, 450)), fina(linea(200, 250, 200, 650), L, 14), fina(linea(280, 250, 280, 330), L, 14), fina(linea(280, 400, 280, 500), L, 14), fina(linea(280, 570, 280, 650), L, 14), fina(linea(280, 290, 600, 290)), fina(linea(600, 290, 600, 0)), fina(linea(280, 610, 600, 610)), fina(linea(600, 610, 600, 900)), fina(linea(280, 450, 600, 450)), fina(linea(600, 450, 600, 610)), solido(poly([(280, 450), (360, 410), (360, 490)]))])
    item(b, 'bateria', C, 'Batería', 'battery bateria pila', 700, 700, [fina(linea(0, 350, 220, 350)), fina(linea(220, 100, 220, 600), L, 12), fina(linea(320, 200, 320, 500), L, 20), fina(linea(420, 100, 420, 600), L, 12), fina(linea(520, 200, 520, 500), L, 20), fina(linea(520, 350, 700, 350))])
    item(b, 'fuente-tension', C, 'Fuente de tensión', 'voltage source fuente', 700, 900, [fina(linea(350, 0, 350, 150)), p(ell(350, 450, 300, 300), BLANCO), fina(linea(350, 750, 350, 900)), fina(linea(350, 280, 350, 420)), fina(linea(280, 350, 420, 350)), fina(linea(280, 560, 420, 560))])
    item(b, 'fuente-corriente', C, 'Fuente de corriente', 'current source', 700, 900, [fina(linea(350, 0, 350, 150)), p(ell(350, 450, 300, 300), BLANCO), fina(linea(350, 750, 350, 900)), fina(linea(350, 560, 350, 340)), solido(poly([(350, 300), (300, 390), (400, 390)]))])
    item(b, 'tierra', C, 'Tierra', 'ground tierra masa', 500, 500, [fina(linea(250, 0, 250, 250)), fina(linea(30, 250, 470, 250), L, 12), fina(linea(110, 340, 390, 340), L, 12), fina(linea(190, 430, 310, 430), L, 12)])
    item(b, 'chasis', C, 'Chasis', 'chassis ground', 500, 500, [fina(linea(250, 0, 250, 250)), fina(linea(30, 250, 470, 250), L, 12), fina(linea(30, 250, 0, 330)), fina(linea(150, 250, 120, 330)), fina(linea(270, 250, 240, 330)), fina(linea(390, 250, 360, 330))])
    item(b, 'interruptor', C, 'Interruptor', 'switch interruptor', 1000, 500, [fina(linea(0, 400, 300, 400)), fina(linea(300, 400, 750, 150)), fina(linea(800, 400, 1000, 400)), p(ell(300, 400, 35, 35), BLANCO), p(ell(800, 400, 35, 35), BLANCO)])
    item(b, 'pulsador', C, 'Pulsador', 'push button pulsador', 1000, 500, [fina(linea(0, 400, 280, 400)), fina(linea(280, 280, 720, 280)), fina(linea(500, 280, 500, 100)), fina(linea(380, 100, 620, 100)), fina(linea(720, 400, 1000, 400)), p(ell(280, 400, 35, 35), BLANCO), p(ell(720, 400, 35, 35), BLANCO)])
    item(b, 'lampara', C, 'Lámpara', 'lamp bulb lampara bombilla', 800, 800, [p(ell(400, 400, 300, 300), BLANCO), fina(linea(190, 190, 610, 610)), fina(linea(610, 190, 190, 610)), fina(linea(0, 400, 100, 400)), fina(linea(700, 400, 800, 400))])
    item(b, 'motor', C, 'Motor', 'motor', 800, 900, [fina(linea(400, 0, 400, 100)), p(ell(400, 450, 340, 340), BLANCO), fina(linea(400, 790, 400, 900)), fina(poly([(250, 600), (250, 320), (400, 520), (550, 320), (550, 600)], False), L, 12)])
    item(b, 'generador', C, 'Generador', 'generator generador', 800, 900, [fina(linea(400, 0, 400, 100)), p(ell(400, 450, 340, 340), BLANCO), fina(linea(400, 790, 400, 900)), fina(D().m(220, 470).c(260, 350, 340, 350, 400, 450).c(460, 550, 540, 550, 580, 430), L, 12)])
    item(b, 'fusible', C, 'Fusible', 'fuse fusible', 1000, 300, [fina(linea(0, 150, 250, 150)), p(rr(250, 40, 500, 220), BLANCO), fina(linea(250, 150, 750, 150)), fina(linea(750, 150, 1000, 150))])
    item(b, 'altavoz', C, 'Altavoz', 'speaker altavoz', 700, 800, [p(rr(0, 250, 250, 300), BLANCO), p(poly([(250, 250), (700, 0), (700, 800), (250, 550)]), BLANCO)])
    item(b, 'microfono', C, 'Micrófono', 'microphone microfono', 500, 900, [p(rr(120, 0, 260, 500, 130), BLANCO), fina(D().m(40, 340).c(40, 640, 460, 640, 460, 340)), fina(linea(250, 600, 250, 800)), fina(linea(130, 800, 370, 800))])
    item(b, 'amp-op', C, 'Amplificador operacional', 'op amp operational amplifier amplificador', 1000, 800, [fina(linea(0, 200, 150, 200)), fina(linea(0, 600, 150, 600)), p(poly([(150, 0), (850, 400), (150, 800)]), BLANCO), fina(linea(850, 400, 1000, 400)), fina(linea(200, 200, 280, 200)), fina(linea(200, 600, 280, 600)), fina(linea(240, 560, 240, 640))])
    item(b, 'voltimetro', C, 'Voltímetro', 'voltmeter voltimetro', 700, 700, [p(ell(350, 350, 340, 340), BLANCO), fina(poly([(190, 200), (350, 540), (510, 200)], False), L, 10)])
    item(b, 'amperimetro', C, 'Amperímetro', 'ammeter amperimetro', 700, 700, [p(ell(350, 350, 340, 340), BLANCO), fina(poly([(190, 540), (350, 180), (510, 540)], False), L, 10), fina(linea(250, 420, 450, 420))])
    item(b, 'conexion', C, 'Nudo de conexión', 'junction dot nudo', 200, 200, [solido(ell(100, 100, 100, 100))])
    item(b, 'cruce', C, 'Cruce sin conexión', 'crossing wire cruce', 600, 600, [fina(linea(0, 300, 600, 300)), fina(linea(300, 0, 300, 600))])
    item(b, 'antena-el', C, 'Antena', 'antenna antena', 600, 800, [fina(linea(300, 800, 300, 250)), fina(poly([(60, 0), (300, 250), (540, 0)], False))])
    # puertas lógicas
    def entradas(y0, y1, x0=0, x1=170):
        return [fina(linea(x0, y0, x1, y0)), fina(linea(x0, y1, x1, y1))]
    cuerpo_and = D().m(150, 0).l(500, 0).c(800, 0, 900, 220, 900, 350).c(900, 480, 800, 700, 500, 700).l(150, 700).z()
    item(b, 'puerta-and', N_, 'Puerta AND', 'and gate puerta logica y', 1100, 700, entradas(200, 500, 0, 150) + [p(cuerpo_and, BLANCO), fina(linea(900, 350, 1100, 350))], (200, 80, 760, 620))
    cuerpo_or = D().m(100, 0).l(450, 0).c(750, 0, 900, 200, 950, 350).c(900, 500, 750, 700, 450, 700).l(100, 700).c(220, 520, 220, 180, 100, 0).z()
    item(b, 'puerta-or', N_, 'Puerta OR', 'or gate puerta logica o', 1100, 700, entradas(200, 500, 0, 190) + [p(cuerpo_or, BLANCO), fina(linea(950, 350, 1100, 350))], (250, 80, 760, 620))
    item(b, 'puerta-xor', N_, 'Puerta XOR', 'xor gate puerta logica', 1150, 700, entradas(200, 500, 0, 160) + [p(D().m(170, 0).l(500, 0).c(780, 0, 920, 200, 970, 350).c(920, 500, 780, 700, 500, 700).l(170, 700).c(290, 520, 290, 180, 170, 0).z(), BLANCO), fina(D().m(80, 0).c(200, 180, 200, 520, 80, 700)), fina(linea(970, 350, 1150, 350))], (300, 80, 780, 620))
    item(b, 'puerta-not', N_, 'Puerta NOT', 'not gate inversor puerta logica', 1000, 600, [fina(linea(0, 300, 150, 300)), p(poly([(150, 0), (700, 300), (150, 600)]), BLANCO), p(ell(750, 300, 50, 50), BLANCO), fina(linea(800, 300, 1000, 300))], (180, 120, 520, 480))
    item(b, 'puerta-nand', N_, 'Puerta NAND', 'nand gate puerta logica', 1200, 700, entradas(200, 500, 0, 150) + [p(cuerpo_and, BLANCO), p(ell(950, 350, 50, 50), BLANCO), fina(linea(1000, 350, 1200, 350))], (200, 80, 760, 620))
    item(b, 'puerta-nor', N_, 'Puerta NOR', 'nor gate puerta logica', 1200, 700, entradas(200, 500, 0, 190) + [p(cuerpo_or, BLANCO), p(ell(1000, 350, 50, 50), BLANCO), fina(linea(1050, 350, 1200, 350))], (250, 80, 760, 620))
    item(b, 'puerta-buffer', N_, 'Búfer', 'buffer gate', 1000, 600, [fina(linea(0, 300, 150, 300)), p(poly([(150, 0), (850, 300), (150, 600)]), BLANCO), fina(linea(850, 300, 1000, 300))], (180, 120, 520, 480))
    return b


# =========================================================================================== organigrama

def organigrama():
    b = lib('organigrama', 'Organigrama ampliado')
    C = 'Organigrama'
    item(b, 'caja', C, 'Cargo', 'position role cargo puesto', 1000, 500, [p(rr(0, 0, 1000, 500, 40))], (40, 40, 960, 460))
    item(b, 'caja-titulo', C, 'Cargo con franja', 'position stripe cargo franja', 1000, 560, [p(rr(0, 0, 1000, 560, 40)), p(poly([(0, 0), (1000, 0), (1000, 130), (0, 130)]), L, L)], (40, 150, 960, 540))
    item(b, 'persona', C, 'Persona con foto', 'person photo persona', 1000, 560, [p(rr(0, 0, 1000, 560, 40)), detalle(ell(190, 240, 90, 90), BLANCO), detalle(D().m(60, 520).c(60, 380, 320, 380, 320, 520).z(), BLANCO)], (330, 40, 970, 520))
    item(b, 'silueta', C, 'Silueta de persona', 'silhouette person silueta', 600, 800, [p(ell(300, 190, 170, 170)), p(D().m(0, 800).c(0, 480, 150, 400, 300, 400).c(450, 400, 600, 480, 600, 800).z())])
    item(b, 'equipo', C, 'Equipo', 'team group equipo grupo', 1000, 700, [p(ell(500, 200, 130, 130)), p(D().m(300, 700).c(300, 420, 400, 360, 500, 360).c(600, 360, 700, 420, 700, 700).z()), p(ell(190, 280, 95, 95)), p(D().m(30, 700).c(30, 500, 100, 440, 190, 440).c(240, 440, 280, 460, 300, 480).l(300, 700).z()), p(ell(810, 280, 95, 95)), p(D().m(970, 700).c(970, 500, 900, 440, 810, 440).c(760, 440, 720, 460, 700, 480).l(700, 700).z())])
    item(b, 'departamento', C, 'Departamento', 'department area departamento', 1000, 620, [p(rr(0, 0, 1000, 620, 30)), p(poly([(0, 0), (1000, 0), (1000, 150), (0, 150)]), L, L)], (30, 170, 970, 600))
    item(b, 'cinta-cargo', C, 'Cargo en cinta', 'ribbon position cargo', 1000, 400, [p(poly([(0, 0), (900, 0), (1000, 200), (900, 400), (0, 400), (100, 200)]))], (130, 40, 880, 360))
    item(b, 'empresa', C, 'Organización', 'company building empresa edificio', 800, 1000, [p(rr(100, 50, 600, 900)), detalle(rr(180, 130, 140, 120), CIELO), detalle(rr(460, 130, 140, 120), CIELO), detalle(rr(180, 330, 140, 120), CIELO), detalle(rr(460, 330, 140, 120), CIELO), detalle(rr(180, 530, 140, 120), CIELO), detalle(rr(460, 530, 140, 120), CIELO), p(rr(320, 760, 160, 190), BLANCO)])
    item(b, 'vacante', C, 'Vacante', 'vacant position vacante', 1000, 500, [p(rr(0, 0, 1000, 500, 40), 'f0f0f0'), fina(ell(500, 170, 70, 70)), fina(D().m(330, 400).c(330, 270, 670, 270, 670, 400))], (40, 40, 960, 460))
    item(b, 'asistente', C, 'Asistente', 'assistant asistente', 800, 400, [p(rr(0, 0, 800, 400, 40))], (40, 30, 760, 370))
    item(b, 'consejo', C, 'Consejo', 'board consejo', 1000, 500, [p(ell(500, 250, 500, 250))], (140, 70, 860, 430))
    item(b, 'proyecto', C, 'Proyecto', 'project proyecto', 1000, 500, [p(poly([(0, 0), (900, 0), (1000, 250), (900, 500), (0, 500)]))], (40, 40, 860, 460))
    item(b, 'linea-h', C, 'Línea de enlace horizontal', 'link line', 1000, 200, [fina(poly([(500, 0), (500, 100), (0, 100), (0, 200)], False)), fina(poly([(500, 100), (1000, 100), (1000, 200)], False))])
    return b


# =========================================================================================== mapas mentales

def mapas():
    b = lib('mapas', 'Mapas mentales')
    C = 'Mapas mentales'
    item(b, 'central', C, 'Idea central', 'central idea main topic tema central', 1000, 640, [p(ell(500, 320, 500, 320))], (120, 100, 880, 540))
    item(b, 'rama', C, 'Rama principal', 'branch rama topic', 1000, 400, [p(rr(0, 0, 1000, 400, 200))], (100, 40, 900, 360))
    item(b, 'subrama', C, 'Subrama', 'subtopic subrama', 1000, 300, [p(rr(0, 0, 1000, 300, 150), 'ffffff00')], (100, 20, 900, 280))
    item(b, 'nube-idea', C, 'Nube de ideas', 'cloud nube ideas', 1000, 640, [p(D().m(250, 620).c(100, 620, 0, 530, 0, 420).c(0, 320, 70, 250, 170, 230).c(160, 100, 270, 0, 400, 0).c(500, 0, 580, 50, 620, 120).c(660, 90, 710, 70, 760, 70).c(880, 70, 960, 170, 940, 280).c(990, 320, 1000, 380, 1000, 430).c(1000, 540, 920, 620, 800, 620).z())], (130, 150, 880, 590))
    item(b, 'bombilla', C, 'Idea (bombilla)', 'idea light bulb bombilla', 700, 1000, [p(D().m(350, 0).c(150, 0, 0, 150, 0, 340).c(0, 480, 80, 570, 150, 660).c(190, 710, 200, 750, 200, 800).l(500, 800).c(500, 750, 510, 710, 550, 660).c(620, 570, 700, 480, 700, 340).c(700, 150, 550, 0, 350, 0).z()), p(rr(200, 830, 300, 70, 30), BLANCO), p(rr(240, 920, 220, 70, 30), BLANCO)], (100, 120, 600, 560))
    item(b, 'estrella-prioridad', C, 'Prioridad', 'priority star prioridad', 1000, 950, [p(poly(estrella(500, 535, 520, 210, 5)), 'f0c040')])
    item(b, 'bandera', C, 'Bandera', 'flag bandera', 800, 1000, [fina(linea(60, 0, 60, 1000), L, 10), p(D().m(60, 40).c(260, -40, 400, 120, 600, 60).c(700, 30, 760, 20, 800, 20).l(800, 520).c(700, 520, 640, 540, 600, 560).c(400, 640, 260, 480, 60, 560).z())])
    item(b, 'interrogacion', C, 'Pregunta', 'question mark pregunta', 800, 1000, [p(ell(400, 500, 400, 500)), p(D().m(240, 340).c(240, 240, 310, 190, 400, 190).c(500, 190, 570, 250, 570, 330).c(570, 420, 470, 440, 440, 510).l(440, 560), 'ffffff00', BLANCO, 70), solido(ell(440, 700, 45, 45), BLANCO)])
    item(b, 'exclamacion', C, 'Importante', 'exclamation important importante', 800, 1000, [p(poly([(400, 0), (800, 900), (0, 900)])), fina(linea(400, 320, 400, 640), BLANCO, 70), solido(ell(400, 770, 45, 45), BLANCO)], (250, 450, 550, 850))
    item(b, 'relacion', C, 'Relación (flecha curva)', 'relation arrow relacion', 1000, 500, [fina(D().m(0, 450).c(200, 0, 700, 0, 920, 380), L, 0), solido(poly([(1000, 450), (890, 470), (930, 370)]))])
    item(b, 'resumen', C, 'Resumen (llave)', 'summary brace resumen', 400, 1000, [fina(D().m(0, 0).c(150, 0, 200, 40, 200, 160).l(200, 340).c(200, 430, 250, 480, 350, 500).c(250, 520, 200, 570, 200, 660).l(200, 840).c(200, 960, 150, 1000, 0, 1000))])
    item(b, 'limite', C, 'Límite', 'boundary limite', 1000, 700, [p(rr(0, 0, 1000, 700, 200), 'ffffff00')], (80, 40, 920, 660))
    item(b, 'nota-mapa', C, 'Nota adhesiva', 'sticky note nota', 800, 800, [p(poly([(0, 0), (800, 0), (800, 560), (560, 800), (0, 800)]), 'f8e888'), fina(poly([(560, 800), (560, 560), (800, 560)], False))], (40, 40, 760, 540))
    item(b, 'comprobado', C, 'Tarea hecha', 'task done check hecho', 800, 800, [p(ell(400, 400, 400, 400), 'a8d8a8'), fina(poly([(190, 420), (340, 570), (620, 250)], False), L, 60)])
    item(b, 'pendiente', C, 'Tarea pendiente', 'task pending pendiente', 800, 800, [p(ell(400, 400, 400, 400), 'ffffff')])
    item(b, 'enlace', C, 'Enlace', 'link enlace hipervinculo', 1000, 500, [fina(D().m(430, 100).l(250, 100).a(150, 150, 250, 400, 0, 0).l(430, 400), L, 70), fina(D().m(570, 100).l(750, 100).a(150, 150, 750, 400, 0, 1).l(570, 400), L, 70), fina(linea(330, 250, 670, 250), L, 70)])
    item(b, 'flechas-bidireccionales', C, 'Conexión bidireccional', 'bidirectional connection', 1000, 300, [solido(poly([(0, 150), (180, 30), (180, 270)])), fina(linea(160, 150, 840, 150), L, 0), solido(poly([(1000, 150), (820, 30), (820, 270)]))])
    return b


def main():
    destino = sys.argv[1] if len(sys.argv) > 1 else 'userland/apps/galeria'
    total = 0
    for f in (basicas, flujo, uml, bpmn, red, plano, electrico, organigrama, mapas):
        b = f()
        n, tam = b.guardar(destino)
        total += n
        print('%-12s %3d elementos %6d bytes' % (b.ident, n, tam))
    print('total', total)


if __name__ == '__main__':
    main()
