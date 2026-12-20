#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Monta la hoja de los módulos de Micropolis (D664) a partir de pixel art.

Uso: micropolis_modulos_arte.py servicios_agua_transporte.png kit_carreteras_servicios.png "TopDown Vehicles v1.17.zip" SALIDA.png [metro_subsuelo.png]
     micropolis_modulos_arte.py --anadir-metro modulos.png metro_subsuelo.png SALIDA.png
       (añade las filas del metro a una hoja ya hecha de 1024x544, sin las otras fuentes)

  - La hoja del mantenedor del proyecto (datos/arte_mantenedor/servicios_agua_transporte.png, 2026-12-09, del mantenedor de SaguiOS-Extended, aleanun89; CC BY 4.0):
    depuradora, estación, bomba, depósito, semáforo, parada de autobús (con la señal azul pasada a roja para la del
    tranvía), furgoneta y el tramo recto de tubería. Las 16 tuberías por máscara de vecinas (1 norte, 2 este, 4 sur,
    8 oeste) se montan con el perfil de color del tramo recto (cuerpo y brida) para que empalmen sin costuras.
  - Autobús: «TopDown Vehicles» de MinZiin (https://minzinn.itch.io/, CC BY 4.0), el «BUS TOPDOWN/Yellow» en sus
    cuatro direcciones (primer fotograma). Se lee del zip sin descomprimirlo.
  - El kit de carreteras y servicios del mantenedor (datos/arte_mantenedor/kit_carreteras_servicios.png, mismo autor y
    licencia): tiene un fondo gris difuminado, no transparente, que se quita rellenando desde los bordes de la hoja por los
    píxeles claros y suaves (el contorno oscuro de cada dibujo corta el relleno). De él salen las carreteras de 3 carriles
    (avenida) y de 4 (autovía) como autotiles de 16 piezas (recta, curva, T y cruce, giradas), la rotonda grande y los
    edificios de bomberos, policía y hospital (3x3 casillas).
  Todo se reduce con filtro de área (alfa premultiplicado), que conserva el pixel art al bajar de tamaño. Las cajas son
  medidas a mano sobre cada hoja (rejilla de 4 px) y se ajustan al alfa (o al fondo quitado) del dibujo.

Hoja de salida (RGBA, 1024x544): fila y = 0, las 16 tuberías en celdas de 64 (x = m * 64); y = 64, celdas de 64 con
bomba, depósito, depuradora, estación, semáforo, parada de autobús y parada de tranvía; y = 128, celdas de 96 con el
autobús y la furgoneta hacia el este, oeste, norte y sur; y = 224 y 288, las 16 piezas de avenida y de autovía en celdas
de 64; la rotonda, en la celda 7 de la fila y = 64; y = 352, celdas de 192 (3x3 casillas) con bomberos, policía y
hospital. Con la hoja del metro (datos/arte_mantenedor/metro_subsuelo.png, del mantenedor, CC BY 4.0) la hoja pasa a
1024x928: y = 544, las 16 piezas de la vía del metro por máscara de vecinas, en celdas de 64 (de la recta, la curva este-sur,
la T oeste-este-sur y el cruce de la primera fila, giradas); y = 608, celdas de 64 con el andén en horizontal y en vertical
(la estación de dos vías con andén central) y la boca del metro (el pabellón con la «M»); y = 672, el tren de tres coches
hacia el este (256x48) y, en x = 256, hacia el sur (48x256). Esa hoja tiene un halo rojo, amarillo y verde alrededor de cada
dibujo, opaco y del mismo color que partes de dentro (la franja del tren, la «M»): se quita rellenando desde el fondo
transparente solo por píxeles de color de halo, y el contorno oscuro del dibujo corta el relleno. Solo usa la biblioteca
estándar.
"""
import struct
import sys
import zipfile
import zlib


def leer_png(datos):
    """PNG de 8 bits (RGB, RGBA, gris) o con paleta (1, 2, 4 u 8 bits) -> (w, h, filas de (r, g, b, a))."""
    d = datos
    i, idat, pal, trns = 8, b"", None, b""
    while i < len(d):
        n, t = struct.unpack(">I4s", d[i:i + 8])
        c = d[i + 8:i + 8 + n]
        if t == b"IHDR":
            w, h, prof, ct, _, _, inter = struct.unpack(">IIBBBBB", c)
            assert inter == 0, "sin entrelazado"
        elif t == b"PLTE":
            pal = c
        elif t == b"tRNS":
            trns = c
        elif t == b"IDAT":
            idat += c
        i += 12 + n
    if ct == 3:
        bpp, st = 1, (w * prof + 7) // 8
    else:
        assert prof == 8
        bpp = {0: 1, 2: 3, 4: 2, 6: 4}[ct]
        st = w * bpp
    raw = zlib.decompress(idat)
    filas, prev, o = [], bytearray(st), 0
    for _ in range(h):
        f = raw[o]
        ln = bytearray(raw[o + 1:o + 1 + st])
        o += 1 + st
        for x in range(st):
            a = ln[x - bpp] if x >= bpp else 0
            b = prev[x]
            c = prev[x - bpp] if x >= bpp else 0
            if f == 1:
                ln[x] = (ln[x] + a) & 255
            elif f == 2:
                ln[x] = (ln[x] + b) & 255
            elif f == 3:
                ln[x] = (ln[x] + ((a + b) >> 1)) & 255
            elif f == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                ln[x] = (ln[x] + (a if pa <= pb and pa <= pc else (b if pb <= pc else c))) & 255
        fila = []
        for x in range(w):
            if ct == 3:
                por = 8 // prof
                k = (ln[x // por] >> (8 - prof * (x % por + 1))) & ((1 << prof) - 1)
                r, g, b_ = pal[3 * k:3 * k + 3]
                fila.append((r, g, b_, trns[k] if k < len(trns) else 255))
            elif ct == 6:
                fila.append(tuple(ln[4 * x:4 * x + 4]))
            elif ct == 2:
                fila.append(tuple(ln[3 * x:3 * x + 3]) + (255,))
            elif ct == 4:
                fila.append((ln[2 * x],) * 3 + (ln[2 * x + 1],))
            else:
                fila.append((ln[x],) * 3 + (255,))
        filas.append(fila)
        prev = ln
    return w, h, filas


def escribir_png(ruta, w, h, filas):
    raw = b"".join(b"\0" + bytes(v for p in fila for v in p) for fila in filas)

    def ch(t, c):
        return struct.pack(">I", len(c)) + t + c + struct.pack(">I", zlib.crc32(t + c) & 0xffffffff)
    open(ruta, "wb").write(b"\x89PNG\r\n\x1a\n" + ch(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) +
                           ch(b"IDAT", zlib.compress(raw, 9)) + ch(b"IEND", b""))


def recorte(filas, x0, y0, w, h):
    return [list(f[x0:x0 + w]) for f in filas[y0:y0 + h]]


def reducir(filas, w, h, nw, nh):
    """Filtro de área con alfa premultiplicado."""
    out = []
    for j in range(nh):
        y0, y1 = j * h / nh, (j + 1) * h / nh
        fila = []
        for i in range(nw):
            x0, x1 = i * w / nw, (i + 1) * w / nw
            acc = [0.0, 0.0, 0.0, 0.0]
            area = 0.0
            for y in range(int(y0), min(h, int(y1 + 0.999))):
                fy = min(y + 1, y1) - max(y, y0)
                if fy <= 0:
                    continue
                for x in range(int(x0), min(w, int(x1 + 0.999))):
                    fx = min(x + 1, x1) - max(x, x0)
                    if fx <= 0:
                        continue
                    r, g, b, a = filas[y][x]
                    k = fx * fy
                    acc[0] += r * a * k
                    acc[1] += g * a * k
                    acc[2] += b * a * k
                    acc[3] += a * k
                    area += k
            if acc[3] > 0:
                fila.append((int(acc[0] / acc[3] + 0.5), int(acc[1] / acc[3] + 0.5), int(acc[2] / acc[3] + 0.5),
                             int(acc[3] / area + 0.5)))
            else:
                fila.append((0, 0, 0, 0))
        out.append(fila)
    return out


# Cajas (x0, y0, x1, y1) aproximadas de cada dibujo en la hoja del mantenedor; se ajustan al alfa exacto.
CAJAS = {
    "depuradora": (54, 78, 336, 384),
    "estacion": (396, 54, 714, 384),
    "bomba": (768, 102, 1050, 360),
    "deposito": (1128, 84, 1374, 348),
    "tubo": (426, 468, 672, 546),
    "furgoneta": (1164, 450, 1350, 714),
    "semaforo": (54, 798, 114, 930),
    "parada": (402, 834, 696, 990),
}
# Cajas medidas sobre kit_carreteras_servicios.png (1536x1024).
KIT = {
    "c3_recta": (32, 588, 180, 656), "c3_curva": (284, 580, 384, 672), "c3_t": (396, 580, 512, 676),
    "c3_cruce": (528, 572, 636, 676),
    "c4_recta": (24, 692, 180, 780), "c4_curva": (280, 688, 388, 796), "c4_t": (396, 688, 516, 796),
    "c4_cruce": (524, 680, 644, 796),
    "rotonda": (920, 388, 1252, 732),
    "bomberos": (16, 192, 180, 352), "policia": (192, 200, 344, 356), "hospital": (356, 212, 488, 348),
}
SERVICIOS = ("bomberos", "policia", "hospital")


def quitar_fondo(px, U=6, L=70):
    """Fondo difuminado -> transparente: relleno desde el borde por vecinos claros (luma > L) y sin salto de color."""
    from collections import deque
    h, w = len(px), len(px[0])
    fondo = bytearray(w * h)
    q = deque()
    for x in range(w):
        for y in (0, h - 1):
            fondo[y * w + x] = 1
            q.append((x, y))
    for y in range(h):
        for x in (0, w - 1):
            fondo[y * w + x] = 1
            q.append((x, y))
    while q:
        x, y = q.popleft()
        p = px[y][x]
        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            a, b = x + dx, y + dy
            if 0 <= a < w and 0 <= b < h and not fondo[b * w + a]:
                r = px[b][a]
                if (r[0] * 3 + r[1] * 6 + r[2]) // 10 > L and abs(r[0] - p[0]) + abs(r[1] - p[1]) + abs(r[2] - p[2]) <= U:
                    fondo[b * w + a] = 1
                    q.append((a, b))
    return [[(0, 0, 0, 0) if fondo[y * w + x] else (px[y][x][0], px[y][x][1], px[y][x][2], 255) for x in range(w)]
            for y in range(h)]


def a_celda(px, caja, w, h):
    """Recorta la caja (ajustada al alfa) y la lleva a w x h exactos."""
    x0, y0, x1, y1 = ajustar(px, caja)
    return reducir(recorte(px, x0, y0, x1 - x0, y1 - y0), x1 - x0, y1 - y0, w, h)


def girar_mascara(m):
    """Giro horario: norte -> este -> sur -> oeste."""
    return ((m << 1) | (m >> 3)) & 15


def carretera(kit, pre):
    """16 piezas de 64 (por máscara de vecinas) a partir de la recta, la curva (este-sur), la T (este-sur-oeste) y el cruce."""
    cx0, cy0, cx1, cy1 = ajustar(kit, KIT[pre + "_cruce"])
    # ancho de la calzada: lo opaco de la primera columna del cruce, respecto al alto del cruce
    col = [y for y in range(cy0, cy1) if kit[y][cx0 + 1][3]]
    rw = 2 * round(64 * (max(col) - min(col) + 1) / (cy1 - cy0) / 2)

    def vacio():
        return [[(0, 0, 0, 0)] * 64 for _ in range(64)]

    def poner(t, ox, oy, f):
        for j, fila in enumerate(f):
            for i, c in enumerate(fila):
                if c[3]:
                    t[oy + j][ox + i] = c
    # recta: un trozo del centro con la proporción de la casilla, sin estirar las rayas
    rx0, ry0, rx1, ry1 = ajustar(kit, KIT[pre + "_recta"])
    largo = min(rx1 - rx0, round((ry1 - ry0) * 64 / rw))
    a = rx0 + (rx1 - rx0 - largo) // 2
    recta = vacio()
    poner(recta, 0, 32 - rw // 2, reducir(recorte(kit, a, ry0, largo, ry1 - ry0), largo, ry1 - ry0, 64, rw))
    cruce = vacio()
    poner(cruce, 0, 0, a_celda(kit, KIT[pre + "_cruce"], 64, 64))
    te = vacio()
    poner(te, 0, 32 - rw // 2, a_celda(kit, KIT[pre + "_t"], 64, 32 + rw // 2))
    curva = vacio()
    poner(curva, 32 - rw // 2, 32 - rw // 2, a_celda(kit, KIT[pre + "_curva"], 32 + rw // 2, 32 + rw // 2))
    piezas = {15: cruce}
    for base, t in ((10, recta), (14, te), (6, curva)):
        m = base
        for _ in range(4):
            if m not in piezas:
                piezas[m] = t
            t = rotar_horario(64, 64, t)[2]
            m = girar_mascara(m)
    for m, igual in ((0, 10), (2, 10), (8, 10), (1, 5), (4, 5)):
        piezas[m] = piezas[igual]
    print("  %s: calzada de %d px en la casilla de 64" % (pre, rw))
    return piezas


CELDAS = ("bomba", "deposito", "depuradora", "estacion", "semaforo", "parada", "parada_tranvia")
LADO = {"bomba": 60, "deposito": 58, "depuradora": 62, "estacion": 62, "semaforo": 62, "parada": 62,
        "parada_tranvia": 62}


def ajustar(px, caja):
    x0, y0, x1, y1 = caja
    xs = [x for y in range(y0, y1) for x in range(x0, x1) if px[y][x][3] > 8]
    ys = [y for y in range(y0, y1) for x in range(x0, x1) if px[y][x][3] > 8]
    return min(xs), min(ys), max(xs) + 1, max(ys) + 1


def encajar(px, caja, lado):
    """Recorta la caja y la reduce para que su lado largo mida `lado`; devuelve (w, h, filas)."""
    x0, y0, x1, y1 = caja
    bw, bh = x1 - x0, y1 - y0
    k = float(lado) / max(bw, bh)
    nw, nh = max(1, round(bw * k)), max(1, round(bh * k))
    return nw, nh, reducir(recorte(px, x0, y0, bw, bh), bw, bh, nw, nh)


def pegar(hoja, ox, oy, celda, w, h, filas):
    x, y = ox + (celda - w) // 2, oy + (celda - h) // 2
    for j in range(h):
        for i in range(w):
            hoja[y + j][x + i] = filas[j][i]


def rotar_horario(w, h, filas):
    return h, w, [[filas[h - 1 - i][j] for i in range(h)] for j in range(w)]


def a_rojo(filas):
    """La señal azul de la parada pasa a roja (parada del tranvía)."""
    out = []
    for f in filas:
        g = []
        for r, gg, b, a in f:
            if b > r + 50 and b > gg + 10:
                r, gg, b = b, gg // 2, r // 2
            g.append((r, gg, b, a))
        out.append(g)
    return out


def perfil(px, x0, y0, y1, x):
    """La columna x entre y0 e y1 (el corte del tubo, de arriba abajo)."""
    return [px[y][x] for y in range(y0, y1)]


def reducir_perfil(p, n):
    return [f[0] for f in reducir([[c] for c in p], 1, len(p), 1, n)]


def tuberias(px):
    x0, y0, x1, y1 = ajustar(px, CAJAS["tubo"])
    # el cuerpo: la columna del centro; la brida: la columna con más alto opaco
    alto = [sum(1 for y in range(y0, y1) if px[y][x][3] > 128) for x in range(x0, x1)]
    xm = (x0 + x1) // 2
    xb = x0 + max(range(len(alto) // 3), key=lambda i: alto[i])
    cuerpo = [c for c in perfil(px, x0, y0, y1, xm)]
    brida = [c for c in perfil(px, x0, y0, y1, xb)]

    def recortar(p):
        ys = [i for i, c in enumerate(p) if c[3] > 128]
        return p[min(ys):max(ys) + 1]
    cuerpo, brida = recortar(cuerpo), recortar(brida)
    T = 20                                          # grosor del cuerpo a 64 px por casilla
    TB = max(T + 2, round(T * len(brida) / len(cuerpo)))
    pc, pb = reducir_perfil(cuerpo, T), reducir_perfil(brida, TB)
    hub = reducir_perfil(brida, TB + 2)
    C = 32
    piezas = {}
    for m in range(16):
        t = [[(0, 0, 0, 0)] * 64 for _ in range(64)]

        def banda(xa, xb_, prof, vertical):
            n = len(prof)
            for k in range(n):
                for u in range(xa, xb_):
                    if vertical:
                        t[u][C - n // 2 + k] = prof[k]
                    else:
                        t[C - n // 2 + k][u] = prof[k]
        brazos = [d for d in range(4) if m & (1 << d)]
        if m == 0:
            banda(14, 50, pc, False)
            banda(14, 19, pb, False)
            banda(45, 50, pb, False)
        for d in brazos:                            # 0 norte, 1 este, 2 sur, 3 oeste
            if d == 0:
                banda(0, C, pc, True)
            elif d == 1:
                banda(C, 64, pc, False)
            elif d == 2:
                banda(C, 64, pc, True)
            else:
                banda(0, C, pc, False)
        if m not in (0, 5, 10):                     # codo, T, cruz o final: una pieza de unión en el centro
            n = len(hub)
            banda(C - n // 2, C - n // 2 + n, hub, False)
        for d in brazos:                            # las bridas en el borde: empalman con la casilla vecina
            if d == 0:
                banda(0, 4, pb, True)
            elif d == 1:
                banda(60, 64, pb, False)
            elif d == 2:
                banda(60, 64, pb, True)
            else:
                banda(0, 4, pb, False)
        piezas[m] = t
    return piezas


# Cajas (x0, y0, x1, y1) en metro_subsuelo.png (1254x1254), con margen; se ajustan al alfa tras quitar el halo.
METRO = {
    "recta": (120, 16, 204, 116),       # recta norte-sur
    "curva": (208, 16, 292, 116),       # curva este-sur
    "te": (572, 16, 660, 116),          # T oeste-este-sur
    "cruce": (672, 16, 760, 116),
    "anden": (20, 560, 160, 680),       # estación de dos vías con andén central (horizontal)
    "boca": (556, 744, 648, 830),       # pabellón con la «M»
    "tren": (356, 1094, 648, 1162),     # tren de tres coches, hacia la derecha
}


def es_halo(p):
    r, g, b, a = p
    return ((r > 170 and g < 90 and b < 90) or (r > 170 and g > 170 and b < 90) or (g > 150 and r < 110 and b < 110))


def quitar_halo(px):
    """Halo -> transparente: relleno desde lo transparente (alfa < 16) por píxeles transparentes o de color de halo."""
    from collections import deque
    h, w = len(px), len(px[0])
    fuera = bytearray(w * h)
    q = deque()
    for y in range(h):
        for x in range(w):
            if px[y][x][3] < 16:
                fuera[y * w + x] = 1
                q.append((x, y))
    while q:
        x, y = q.popleft()
        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            a, b = x + dx, y + dy
            if 0 <= a < w and 0 <= b < h and not fuera[b * w + a]:
                c = px[b][a]
                if c[3] < 16 or es_halo(c):
                    fuera[b * w + a] = 1
                    q.append((a, b))
    return [[(0, 0, 0, 0) if fuera[y * w + x] else (px[y][x][0], px[y][x][1], px[y][x][2], 255 if px[y][x][3] > 127 else
             px[y][x][3]) for x in range(w)] for y in range(h)]


def recorte_metro(px, n):
    """La caja n de la hoja del metro, sin halo y ajustada a lo opaco: (w, h, filas)."""
    x0, y0, x1, y1 = METRO[n]
    c = quitar_halo(recorte(px, x0, y0, x1 - x0, y1 - y0))
    a0, b0, a1, b1 = ajustar(c, (0, 0, x1 - x0, y1 - y0))
    return a1 - a0, b1 - b0, recorte(c, a0, b0, a1 - a0, b1 - b0)


def via_metro(px):
    """16 piezas de 64 de la vía del metro (máscara: 1 norte, 2 este, 4 sur, 8 oeste)."""
    base = {}
    for n, m in (("recta", 5), ("curva", 6), ("te", 14), ("cruce", 15)):
        w, h, f = recorte_metro(px, n)
        base[m] = reducir(f, w, h, 64, 64)
    piezas = {15: base[15]}
    for m0 in (5, 6, 14):
        t, m = base[m0], m0
        for _ in range(4):
            if m not in piezas:
                piezas[m] = t
            t = rotar_horario(64, 64, t)[2]
            m = girar_mascara(m)
    for m, igual in ((0, 10), (2, 10), (8, 10), (1, 5), (4, 5)):
        piezas[m] = piezas[igual]
    return piezas


def anadir_metro(hoja, px):
    """Filas y = 544 a 927 de la hoja (ver la cabecera)."""
    for m, t in via_metro(px).items():
        for y in range(64):
            hoja[544 + y][m * 64:m * 64 + 64] = t[y]
    w, h, f = recorte_metro(px, "anden")
    aw, ah, af = encajar(f, (0, 0, w, h), 64)
    pegar(hoja, 0, 608, 64, aw, ah, af)
    pegar(hoja, 64, 608, 64, *rotar_horario(aw, ah, af))
    w, h, f = recorte_metro(px, "boca")
    pegar(hoja, 128, 608, 64, *encajar(f, (0, 0, w, h), 62))
    w, h, f = recorte_metro(px, "tren")
    tren = reducir(f, w, h, 256, 48)
    for y in range(48):
        hoja[672 + y][0:256] = tren[y]
    _, _, sur = rotar_horario(256, 48, tren)
    for y in range(256):
        hoja[672 + y][256:304] = sur[y]
    print("  metro: tren de %dx%d px en la hoja, andén de %dx%d" % (w, h, aw, ah))


def ampliar_con_metro(base, metro, salida):
    w, h, filas = leer_png(open(base, "rb").read())
    if (w, h) != (1024, 544):
        sys.exit("micropolis_modulos_arte: %s mide %dx%d, se esperaba 1024x544" % (base, w, h))
    _, _, px = leer_png(open(metro, "rb").read())
    hoja = [list(f) for f in filas] + [[(0, 0, 0, 0)] * 1024 for _ in range(928 - 544)]
    anadir_metro(hoja, px)
    escribir_png(salida, 1024, 928, hoja)
    print("hoja de los módulos con el metro: %s (1024x928)" % salida)


def main():
    if len(sys.argv) == 5 and sys.argv[1] == "--anadir-metro":
        ampliar_con_metro(sys.argv[2], sys.argv[3], sys.argv[4])
        return
    if len(sys.argv) not in (5, 6):
        print(__doc__)
        sys.exit(2)
    _, _, px = leer_png(open(sys.argv[1], "rb").read())
    _, _, kit = leer_png(open(sys.argv[2], "rb").read())
    kit = quitar_fondo(kit)
    W, H = 1024, (928 if len(sys.argv) == 6 else 544)
    hoja = [[(0, 0, 0, 0)] * W for _ in range(H)]
    for m, t in tuberias(px).items():
        for y in range(64):
            hoja[y][m * 64:m * 64 + 64] = t[y]
    for i, n in enumerate(CELDAS):
        w, h, f = encajar(px, ajustar(px, CAJAS["parada" if n == "parada_tranvia" else n]), LADO[n])
        if n == "parada_tranvia":
            f = a_rojo(f)
        pegar(hoja, i * 64, 64, 64, w, h, f)
    for fila, pre in ((224, "c3"), (288, "c4")):           # avenida (3 carriles) y autovía (4)
        for m, t in carretera(kit, pre).items():
            for y in range(64):
                hoja[fila + y][m * 64:m * 64 + 64] = t[y]
    w, h, f = encajar(kit, ajustar(kit, KIT["rotonda"]), 64)
    pegar(hoja, 7 * 64, 64, 64, w, h, f)
    for i, n in enumerate(SERVICIOS):
        w, h, f = encajar(kit, ajustar(kit, KIT[n]), 186)
        pegar(hoja, i * 192, 352, 192, w, h, f)
    z = zipfile.ZipFile(sys.argv[3])
    for d, nombre in enumerate(("EAST", "WEST", "NORTH", "SOUTH")):
        ruta = "BUS TOPDOWN/Yellow/MOVE/%s/SEPARATED/Yellow_BUS_CLEAN_%s_000.png" % (nombre, nombre)
        w, h, bus = leer_png(z.read(ruta))
        bw, bh, f = encajar(bus, ajustar(bus, (0, 0, w, h)), 92)    # el lado largo, 92 px de la celda de 96
        pegar(hoja, d * 96, 128, 96, bw, bh, f)
    # la furgoneta mira al norte en el original; más corta que el autobús
    fw, fh, norte = encajar(px, ajustar(px, CAJAS["furgoneta"]), 64)
    este = rotar_horario(fw, fh, norte)
    sur = rotar_horario(*este)
    oeste = rotar_horario(*sur)
    for d, (w, h, f) in enumerate((este, oeste, (fw, fh, norte), sur)):
        pegar(hoja, (4 + d) * 96, 128, 96, w, h, f)
    if len(sys.argv) == 6:
        anadir_metro(hoja, leer_png(open(sys.argv[5], "rb").read())[2])
    escribir_png(sys.argv[4], W, H, hoja)
    print("hoja de los módulos: %s (%dx%d)" % (sys.argv[4], W, H))


if __name__ == "__main__":
    main()
