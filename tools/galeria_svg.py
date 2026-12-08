#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""galeria_svg.py - convierte SVG sencillos al formato de la galería de SaguiOS (D538).

Una biblioteca son dos archivos:
  <id>.gal   índice en texto Latin-1: una línea de cabecera y una línea por elemento;
  <id>.gad   los trazados de cada elemento (líneas «P relleno,trazo,grosor,flags d»), que la galería lee a demanda.

  GAL1|id|Nombre|licencia|crédito|n
  I|id|categoría|nombre|palabras clave|ancho|alto|texto x0,y0,x1,y1|desplazamiento|longitud

Los trazados (d) solo llevan M, L, C y Z con enteros absolutos en unidades del elemento (ancho x alto). Relleno y trazo:
«-» ninguno, «f» color de relleno de la figura, «l» color de línea de la figura, o un color fijo #rrggbb / #rrggbbaa.
flags: «e» relleno par-impar. Los colores fijos van con «#» delante (#rrggbb o #rrggbbaa). Grosor 0 con trazo visible = el grosor de la figura.

Este módulo lo usan tools/galeria_datos.sh (iconos e ilustraciones descargadas) y tools/galeria_formas.py (formas propias).
"""
import io
import math
import os
import re
import sys
import xml.etree.ElementTree as ET

NUM = re.compile(r'[-+]?(?:\d*\.\d+|\d+\.?)(?:[eE][-+]?\d+)?')


# ---------------------------------------------------------------- matrices (a b c d e f)

def mmul(m, n):
    a, b, c, d, e, f = m
    A, B, C, D, E, F = n
    return (a * A + c * B, b * A + d * B, a * C + c * D, b * C + d * D, a * E + c * F + e, b * E + d * F + f)


def mpt(m, x, y):
    return (m[0] * x + m[2] * y + m[4], m[1] * x + m[3] * y + m[5])


def mescala(m):
    return math.sqrt(abs(m[0] * m[3] - m[1] * m[2]))


def parse_transform(s):
    m = (1, 0, 0, 1, 0, 0)
    if not s:
        return m
    for nom, args in re.findall(r'(\w+)\s*\(([^)]*)\)', s):
        v = [float(x) for x in NUM.findall(args)]
        if nom == 'translate':
            t = (1, 0, 0, 1, v[0], v[1] if len(v) > 1 else 0)
        elif nom == 'scale':
            t = (v[0], 0, 0, v[1] if len(v) > 1 else v[0], 0, 0)
        elif nom == 'rotate':
            a = math.radians(v[0])
            c, s_ = math.cos(a), math.sin(a)
            t = (c, s_, -s_, c, 0, 0)
            if len(v) == 3:
                t = mmul(mmul((1, 0, 0, 1, v[1], v[2]), t), (1, 0, 0, 1, -v[1], -v[2]))
        elif nom == 'matrix' and len(v) == 6:
            t = tuple(v)
        elif nom == 'skewX':
            t = (1, 0, math.tan(math.radians(v[0])), 1, 0, 0)
        elif nom == 'skewY':
            t = (1, math.tan(math.radians(v[0])), 0, 1, 0, 0)
        else:
            continue
        m = mmul(m, t)
    return m


# ---------------------------------------------------------------- trazados

def arco_a_cubicas(x1, y1, rx, ry, phi, fa, fs, x2, y2):
    """Arco SVG de extremo a centro y a segmentos cúbicos (apéndice B.2.4 de SVG 1.1)."""
    if rx == 0 or ry == 0 or (x1 == x2 and y1 == y2):
        return [('L', x2, y2)]
    rx, ry = abs(rx), abs(ry)
    p = math.radians(phi)
    cp, sp = math.cos(p), math.sin(p)
    dx, dy = (x1 - x2) / 2, (y1 - y2) / 2
    x1p, y1p = cp * dx + sp * dy, -sp * dx + cp * dy
    lam = (x1p / rx) ** 2 + (y1p / ry) ** 2
    if lam > 1:
        s = math.sqrt(lam)
        rx *= s
        ry *= s
    num = rx * rx * ry * ry - rx * rx * y1p * y1p - ry * ry * x1p * x1p
    den = rx * rx * y1p * y1p + ry * ry * x1p * x1p
    co = math.sqrt(max(0, num / den)) if den else 0
    if fa == fs:
        co = -co
    cxp, cyp = co * rx * y1p / ry, -co * ry * x1p / rx
    cx, cy = cp * cxp - sp * cyp + (x1 + x2) / 2, sp * cxp + cp * cyp + (y1 + y2) / 2

    def ang(ux, uy, vx, vy):
        a = math.atan2(ux * vy - uy * vx, ux * vx + uy * vy)
        return a
    t1 = ang(1, 0, (x1p - cxp) / rx, (y1p - cyp) / ry)
    dt = ang((x1p - cxp) / rx, (y1p - cyp) / ry, (-x1p - cxp) / rx, (-y1p - cyp) / ry)
    if not fs and dt > 0:
        dt -= 2 * math.pi
    elif fs and dt < 0:
        dt += 2 * math.pi
    n = max(1, int(math.ceil(abs(dt) / (math.pi / 2) - 1e-9)))
    seg = dt / n
    k = 4 / 3 * math.tan(seg / 4)
    out = []
    t = t1
    for _ in range(n):
        c1, s1 = math.cos(t), math.sin(t)
        c2, s2 = math.cos(t + seg), math.sin(t + seg)
        pts = [(c1 - k * s1, s1 + k * c1), (c2 + k * s2, s2 - k * c2), (c2, s2)]
        q = []
        for ux, uy in pts:
            ux, uy = ux * rx, uy * ry
            q.append((cp * ux - sp * uy + cx, sp * ux + cp * uy + cy))
        out.append(('C', q[0][0], q[0][1], q[1][0], q[1][1], q[2][0], q[2][1]))
        t += seg
    return out


def parse_d(d):
    """d de SVG -> lista de segmentos absolutos: ('M',x,y) ('L',x,y) ('C',x1,y1,x2,y2,x,y) ('Z',)."""
    i, n = 0, len(d)
    seg = []
    cx = cy = sx = sy = 0.0
    ult = None
    qx = qy = None
    cmd = None

    def num():
        nonlocal i
        while i < n and d[i] in ' ,\t\r\n':
            i += 1
        m = NUM.match(d, i)
        if not m:
            raise ValueError('número esperado en %r' % d[i:i + 20])
        i = m.end()
        return float(m.group())

    def flag():
        nonlocal i
        while i < n and d[i] in ' ,\t\r\n':
            i += 1
        v = d[i]
        i += 1
        return int(v)

    while True:
        while i < n and d[i] in ' ,\t\r\n':
            i += 1
        if i >= n:
            break
        if d[i].isalpha():
            cmd = d[i]
            i += 1
            if cmd in 'zZ':
                seg.append(('Z',))
                cx, cy = sx, sy
                ult = 'z'
                continue
        elif cmd is None:
            raise ValueError('trazado sin orden')
        rel = cmd.islower()
        c = cmd.upper()
        if c == 'M':
            x, y = num(), num()
            if rel:
                x += cx
                y += cy
            seg.append(('M', x, y))
            cx, cy = sx, sy = x, y
            cmd = 'l' if rel else 'L'
            ult = 'm'
        elif c == 'L':
            x, y = num(), num()
            if rel:
                x += cx
                y += cy
            seg.append(('L', x, y))
            cx, cy = x, y
            ult = 'l'
        elif c == 'H':
            x = num()
            if rel:
                x += cx
            seg.append(('L', x, cy))
            cx = x
            ult = 'l'
        elif c == 'V':
            y = num()
            if rel:
                y += cy
            seg.append(('L', cx, y))
            cy = y
            ult = 'l'
        elif c == 'C':
            v = [num() for _ in range(6)]
            if rel:
                v = [v[0] + cx, v[1] + cy, v[2] + cx, v[3] + cy, v[4] + cx, v[5] + cy]
            seg.append(('C', *v))
            qx, qy = v[2], v[3]
            cx, cy = v[4], v[5]
            ult = 'c'
        elif c == 'S':
            v = [num() for _ in range(4)]
            if rel:
                v = [v[0] + cx, v[1] + cy, v[2] + cx, v[3] + cy]
            if ult == 'c':
                x1, y1 = 2 * cx - qx, 2 * cy - qy
            else:
                x1, y1 = cx, cy
            seg.append(('C', x1, y1, v[0], v[1], v[2], v[3]))
            qx, qy = v[0], v[1]
            cx, cy = v[2], v[3]
            ult = 'c'
        elif c == 'Q':
            v = [num() for _ in range(4)]
            if rel:
                v = [v[0] + cx, v[1] + cy, v[2] + cx, v[3] + cy]
            seg.append(('C', cx + 2 / 3 * (v[0] - cx), cy + 2 / 3 * (v[1] - cy), v[2] + 2 / 3 * (v[0] - v[2]), v[3] + 2 / 3 * (v[1] - v[3]), v[2], v[3]))
            qx, qy = v[0], v[1]
            cx, cy = v[2], v[3]
            ult = 'q'
        elif c == 'T':
            x, y = num(), num()
            if rel:
                x += cx
                y += cy
            if ult == 'q':
                px, py = 2 * cx - qx, 2 * cy - qy
            else:
                px, py = cx, cy
            seg.append(('C', cx + 2 / 3 * (px - cx), cy + 2 / 3 * (py - cy), x + 2 / 3 * (px - x), y + 2 / 3 * (py - y), x, y))
            qx, qy = px, py
            cx, cy = x, y
            ult = 'q'
        elif c == 'A':
            rx, ry, phi = num(), num(), num()
            fa, fs = flag(), flag()
            x, y = num(), num()
            if rel:
                x += cx
                y += cy
            seg.extend(arco_a_cubicas(cx, cy, rx, ry, phi, fa, fs, x, y))
            cx, cy = x, y
            ult = 'a'
        else:
            raise ValueError('orden desconocida %r' % cmd)
    return seg


def segs_transformar(seg, m):
    out = []
    for s in seg:
        if s[0] == 'Z':
            out.append(s)
        else:
            v = [s[0]]
            for k in range(1, len(s), 2):
                x, y = mpt(m, s[k], s[k + 1])
                v += [x, y]
            out.append(tuple(v))
    return out


def segs_a_d(seg, sx, sy, ox, oy):
    """Segmentos -> texto d con enteros: (x - ox) * sx."""
    partes = []
    for s in seg:
        if s[0] == 'Z':
            partes.append('Z')
            continue
        v = [s[0]]
        for k in range(1, len(s), 2):
            v.append(str(int(round((s[k] - ox) * sx))))
            v.append(str(int(round((s[k + 1] - oy) * sy))))
        partes.append(' '.join(v))
    return ' '.join(partes)


def elipse_segs(cx, cy, rx, ry):
    s = [('M', cx + rx, cy)]
    s += arco_a_cubicas(cx + rx, cy, rx, ry, 0, 0, 1, cx, cy + ry)
    s += arco_a_cubicas(cx, cy + ry, rx, ry, 0, 0, 1, cx - rx, cy)
    s += arco_a_cubicas(cx - rx, cy, rx, ry, 0, 0, 1, cx, cy - ry)
    s += arco_a_cubicas(cx, cy - ry, rx, ry, 0, 0, 1, cx + rx, cy)
    return s + [('Z',)]


def rect_segs(x, y, w, h, rx=0, ry=0):
    if rx <= 0 and ry <= 0:
        return [('M', x, y), ('L', x + w, y), ('L', x + w, y + h), ('L', x, y + h), ('Z',)]
    rx = rx or ry
    ry = ry or rx
    rx, ry = min(rx, w / 2), min(ry, h / 2)
    s = [('M', x + rx, y), ('L', x + w - rx, y)]
    s += arco_a_cubicas(x + w - rx, y, rx, ry, 0, 0, 1, x + w, y + ry)
    s += [('L', x + w, y + h - ry)]
    s += arco_a_cubicas(x + w, y + h - ry, rx, ry, 0, 0, 1, x + w - rx, y + h)
    s += [('L', x + rx, y + h)]
    s += arco_a_cubicas(x + rx, y + h, rx, ry, 0, 0, 1, x, y + h - ry)
    s += [('L', x, y + ry)]
    s += arco_a_cubicas(x, y + ry, rx, ry, 0, 0, 1, x + rx, y)
    s.append(('Z',))
    return s


# ---------------------------------------------------------------- colores y estilos

COLORES = {'black': '000000', 'white': 'ffffff', 'red': 'ff0000', 'green': '008000', 'blue': '0000ff', 'yellow': 'ffff00', 'gray': '808080',
           'grey': '808080', 'orange': 'ffa500', 'purple': '800080', 'brown': 'a52a2a', 'pink': 'ffc0cb', 'cyan': '00ffff', 'magenta': 'ff00ff',
           'lime': '00ff00', 'navy': '000080', 'silver': 'c0c0c0', 'maroon': '800000', 'olive': '808000', 'teal': '008080', 'aqua': '00ffff',
           'fuchsia': 'ff00ff', 'gold': 'ffd700', 'darkgray': 'a9a9a9', 'lightgray': 'd3d3d3', 'lightgrey': 'd3d3d3', 'darkgrey': 'a9a9a9'}


class NoSoportado(Exception):
    pass


def color(v, actual='l'):
    """Valor CSS -> '-', 'l', 'f' o rrggbb; None = sin valor (hereda)."""
    if v is None:
        return None
    v = v.strip().lower()
    if v in ('none', 'transparent'):
        return '-'
    if v == 'currentcolor':
        return actual
    if v.startswith('url('):
        raise NoSoportado('degradado o patrón')
    if v.startswith('#'):
        h = v[1:]
        if len(h) == 3:
            h = ''.join(c * 2 for c in h)
        if len(h) in (6, 8) and re.fullmatch(r'[0-9a-f]+', h):
            return h
        raise NoSoportado('color ' + v)
    m = re.fullmatch(r'rgba?\(([^)]*)\)', v)
    if m:
        p = [x.strip() for x in m.group(1).split(',')]
        c = []
        for x in p[:3]:
            c.append(int(round(float(x[:-1]) * 2.55)) if x.endswith('%') else int(float(x)))
        return '%02x%02x%02x' % tuple(max(0, min(255, k)) for k in c)
    if v in COLORES:
        return COLORES[v]
    raise NoSoportado('color ' + v)


def estilo_de(el):
    d = {}
    st = el.get('style')
    if st:
        for kv in st.split(';'):
            if ':' in kv:
                k, v = kv.split(':', 1)
                d[k.strip()] = v.strip()
    for k in ('fill', 'stroke', 'stroke-width', 'fill-rule', 'fill-opacity', 'stroke-opacity', 'opacity', 'display', 'visibility', 'stroke-linecap'):
        if el.get(k) is not None and k not in d:
            d[k] = el.get(k)
    return d


def con_alfa(c, op):
    if c in ('-', None) or op is None or op >= 0.999:
        return c
    a = max(0, min(255, int(round(op * 255))))
    if c in ('l', 'f'):
        return c
    return c[:6] + '%02x' % a


def etiqueta(el):
    t = el.tag
    return t.split('}', 1)[1] if '}' in t else t


NO_DIBUJABLES = {'defs', 'metadata', 'title', 'desc', 'namedview', 'style', 'script', 'symbol', 'clipPath', 'mask', 'marker', 'pattern',
                 'linearGradient', 'radialGradient', 'filter', 'foreignObject', 'sodipodi:namedview'}
PROHIBIDOS = {'image', 'text', 'tspan', 'use', 'switch', 'foreignObject'}


class Conversor:
    def __init__(self, escala=1000, estricto=True, rel_defecto='l', trazo_defecto='-', actual='l'):
        self.escala = escala
        self.estricto = estricto
        self.rel_defecto = rel_defecto
        self.trazo_defecto = trazo_defecto
        self.actual = actual

    def leer(self, texto):
        """SVG -> (ancho, alto, [(relleno, trazo, grosor, flags, d)]) o NoSoportado."""
        raiz = ET.fromstring(texto if isinstance(texto, bytes) else texto.encode('utf-8'))
        vb = raiz.get('viewBox')
        if vb:
            ox, oy, vw, vh = [float(x) for x in NUM.findall(vb)[:4]]
        else:
            ox = oy = 0.0
            vw = float(NUM.findall(raiz.get('width', '24'))[0])
            vh = float(NUM.findall(raiz.get('height', '24'))[0])
        self.rutas = []
        self.n_pts = 0
        self._visitar(raiz, (1, 0, 0, 1, 0, 0), {'fill': self.rel_defecto, 'stroke': self.trazo_defecto, 'sw': 1.0, 'fr': '', 'fo': None, 'so': None, 'op': 1.0}, True)
        s = self.escala / max(vw, vh)
        W, H = max(1, int(round(vw * s))), max(1, int(round(vh * s)))
        res = []
        for rel, tra, sw, fl, segs in self.rutas:
            d = segs_a_d(segs, s, s, ox, oy)
            res.append((rel, tra, max(1, int(round(sw * s))) if tra != '-' else 0, fl, d))
        return W, H, res

    def _visitar(self, el, m, heredado, raiz=False):
        tag = etiqueta(el)
        if tag in PROHIBIDOS and self.estricto:
            raise NoSoportado('elemento ' + tag)
        if tag in NO_DIBUJABLES or tag.endswith('namedview'):
            return
        st = estilo_de(el)
        if st.get('display') == 'none' or st.get('visibility') == 'hidden':
            return
        h = dict(heredado)
        if 'fill' in st:
            c = color(st['fill'], self.actual)
            if c is not None:
                h['fill'] = c
        if 'stroke' in st:
            c = color(st['stroke'], self.actual)
            if c is not None:
                h['stroke'] = c
        if 'stroke-width' in st:
            h['sw'] = float(NUM.findall(st['stroke-width'])[0])
        if 'fill-rule' in st:
            h['fr'] = 'e' if st['fill-rule'] == 'evenodd' else ''
        if 'fill-opacity' in st:
            h['fo'] = float(st['fill-opacity'])
        if 'stroke-opacity' in st:
            h['so'] = float(st['stroke-opacity'])
        if 'opacity' in st:
            h['op'] = h['op'] * float(st['opacity'])
        mm = mmul(m, parse_transform(el.get('transform')))
        if tag in ('g', 'svg', 'a'):
            for hijo in el:
                self._visitar(hijo, mm, h)
            return
        segs = None
        try:
            if tag == 'path':
                segs = parse_d(el.get('d', ''))
            elif tag == 'rect':
                f = lambda k: float(NUM.findall(el.get(k, '0'))[0]) if el.get(k) else 0.0
                segs = rect_segs(f('x'), f('y'), f('width'), f('height'), f('rx'), f('ry'))
            elif tag == 'circle':
                f = lambda k: float(el.get(k, 0))
                segs = elipse_segs(f('cx'), f('cy'), f('r'), f('r'))
            elif tag == 'ellipse':
                f = lambda k: float(el.get(k, 0))
                segs = elipse_segs(f('cx'), f('cy'), f('rx'), f('ry'))
            elif tag == 'line':
                f = lambda k: float(el.get(k, 0))
                segs = [('M', f('x1'), f('y1')), ('L', f('x2'), f('y2'))]
            elif tag in ('polyline', 'polygon'):
                v = [float(x) for x in NUM.findall(el.get('points', ''))]
                segs = [('M' if i == 0 else 'L', v[2 * i], v[2 * i + 1]) for i in range(len(v) // 2)]
                if tag == 'polygon':
                    segs.append(('Z',))
            else:
                if self.estricto and tag not in ('svg',):
                    raise NoSoportado('elemento ' + tag)
                return
        except (ValueError, IndexError) as e:
            raise NoSoportado(str(e))
        if not segs:
            return
        rel, tra = h['fill'], h['stroke']
        if tag in ('line', 'polyline') and rel != '-' and not el.get('fill') and 'fill' not in st:
            rel = '-'
        rel = con_alfa(rel, (h['fo'] if h['fo'] is not None else 1.0) * h['op'])
        tra = con_alfa(tra, (h['so'] if h['so'] is not None else 1.0) * h['op'])
        if rel == '-' and tra == '-':
            return
        segs = segs_transformar(segs, mm)
        self.n_pts += len(segs)
        self.rutas.append((rel, tra, h['sw'] * mescala(mm), h['fr'], segs))


# ---------------------------------------------------------------- escritura de una biblioteca

def limpio(s):
    return re.sub(r'[|\r\n\t]', ' ', s).strip()


class Biblioteca:
    def __init__(self, ident, nombre, licencia, credito, orden=50):
        self.orden = orden            # los archivos se llaman NN-id.gal: así sale el orden de las paletas
        self.ident, self.nombre, self.licencia, self.credito = ident, limpio(nombre), limpio(licencia), limpio(credito)
        self.items = []
        self.datos = io.BytesIO()

    def añadir(self, ident, categoria, nombre, claves, W, H, rutas, texto=(100, 100, 900, 900)):
        """rutas: [(relleno, trazo, grosor, flags, d)]."""
        if not rutas:
            return False
        def tok(c):                      # los colores fijos llevan «#» para no confundirlos con «f» y «l»
            return c if c in ('-', 'f', 'l') else '#' + c.lstrip('#')
        blob = ''.join('P %s,%s,%d,%s %s\n' % (tok(r), tok(t), g, f, d) for r, t, g, f, d in rutas).encode('latin-1', 'replace')
        off = self.datos.tell()
        self.datos.write(blob)
        self.items.append((limpio(ident), limpio(categoria), limpio(nombre), limpio(claves).lower(), W, H, texto, off, len(blob)))
        return True

    def guardar(self, carpeta):
        os.makedirs(carpeta, exist_ok=True)
        with open(os.path.join(carpeta, '%02d-%s.gad' % (self.orden, self.ident)), 'wb') as f:
            f.write(self.datos.getvalue())
        with open(os.path.join(carpeta, '%02d-%s.gal' % (self.orden, self.ident)), 'wb') as f:
            f.write(('GAL1|%s|%s|%s|%s|%d\n' % (self.ident, self.nombre, self.licencia, self.credito, len(self.items))).encode('latin-1', 'replace'))
            for it in self.items:
                f.write(('I|%s|%s|%s|%s|%d|%d|%d,%d,%d,%d|%d|%d\n' % (it[0], it[1], it[2], it[3], it[4], it[5], *it[6], it[7], it[8])).encode('latin-1', 'replace'))
        return len(self.items), self.datos.tell()


if __name__ == '__main__':
    c = Conversor()
    W, H, r = c.leer(open(sys.argv[1], encoding='utf-8').read())
    print(W, H)
    for x in r:
        print(x)
