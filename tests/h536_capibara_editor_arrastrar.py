#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H536 - el editor de Capibara: arrastrar y soltar y gestos nuevos (D536, v8.5.8).

Criterio (`/apps/bin/capibara-editor` dentro de QEMU con ratón y teclado; cada gesto se comprueba por la serie
«capibara-editor: ...» y por el contenido de la escena guardada; proyecto sintético con gráficos CC0 de Kenney):
  (1) Recursos -> lienzo: una imagen crea un Sprite en el punto soltado (con imán a la rejilla y vista previa fantasma),
      un sonido un ReproductorAudio y una escena una instancia; todo con deshacer;
  (2) Recursos -> árbol: soltar sobre un nodo lo hace hijo; Recursos -> inspector: una imagen sobre la propiedad textura la asigna;
  (3) selección múltiple: Mayús+clic en el lienzo y en el árbol, rectángulo con Mayús; mover, duplicar y borrar varios
      nodos a la vez, cada operación como un solo paso de deshacer;
  (4) Ctrl+arrastre duplica; Mayús durante el arrastre quita el imán; las flechas mueven 1 px (Mayús: una celda);
  (5) mapa de casillas: Mayús+arrastre rellena un rectángulo y Mayús+botón derecho lo borra;
  (6) arrastrar sobre un número del inspector cambia el valor (un solo paso de deshacer);
  (7) la escena guardada la carga el motor sin avisos.
Aparte (PC): documentación (docs/capibara.md, ayuda, decisión D536).
Fuera de alcance, anotado: arrastrar desde el gestor «Archivos» al editor (no hay arrastre entre ventanas en SaguiOS).
"""
import os
import re
import shutil
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, imagem_de_teste, FalhaTeste, RAIZ, APPS_RAIZ  # noqa: E402
from h60_barra_tareas import esperar  # noqa: E402
from h127_navegador_extra import Qmp  # noqa: E402
import h460_capibara_editor as h460  # noqa: E402
from h460_capibara_editor import esperar_serie, pos, nodos, filas, arbol_filas, T, terminal, al_editor, BTN  # noqa: E402

EJ = os.path.join(RAIZ, "userland", "capibara", "ejemplos", "plataformas")
PROY = os.path.join(APPS_RAIZ, "capibara", "dnd_editor")

ESCENA = """# Escena de prueba del arrastrar y soltar
[Nodo2D Raiz]
[Nodo2D Mundo padre=.]
[Sprite A padre=Mundo]
textura = "img/tilemap.png"
region = 0 0 18 18
posicion = 64 48
[Sprite B padre=Mundo]
textura = "img/tilemap.png"
region = 18 0 18 18
posicion = 128 48
[Sprite C padre=Mundo]
textura = "img/tilemap.png"
region = 36 0 18 18
posicion = 192 48
[MapaCasillas Mapa padre=Mundo]
textura = "img/tilemap.png"
casilla = 18 18
tamano = 16 4
posicion = 0 90
"""


def preparar_proyecto():
    """El proyecto de la prueba va a la partición de aplicaciones de la imagen (/apps/capibara/dnd_editor)."""
    shutil.rmtree(PROY, ignore_errors=True)
    os.makedirs(os.path.join(PROY, "escenas"))
    os.makedirs(os.path.join(PROY, "img"))
    os.makedirs(os.path.join(PROY, "audio"))
    shutil.copy(os.path.join(EJ, "img", "tilemap.png"), os.path.join(PROY, "img", "tilemap.png"))
    shutil.copy(os.path.join(EJ, "img", "personajes.png"), os.path.join(PROY, "img", "personajes.png"))
    shutil.copy(os.path.join(EJ, "audio", "golpe.wav"), os.path.join(PROY, "audio", "golpe.wav"))
    open(os.path.join(PROY, "capibara.cfg"), "w").write(
        '[proyecto]\nnombre = "Prueba DnD"\nescena_principal = "escenas/dnd.esc"\nsemilla = 1\n\n'
        '[pantalla]\nancho = 320\nalto = 180\nescala_entera = no\nfondo = "#5fb4ee"\n\n[fisica]\ngravedad = 900\npaso = 60\n')
    open(os.path.join(PROY, "escenas", "dnd.esc"), "w").write(ESCENA)
    open(os.path.join(PROY, "escenas", "item.esc"), "w").write("[Nodo2D Raiz]\n")


def documentacion():
    cap = open(os.path.join(RAIZ, "docs", "capibara.md"), encoding="utf-8").read()
    for clave in ("Arrastrar y soltar", "selección múltiple", "Ctrl+arrastre", "rectángulo de relleno"):
        verificar(clave.lower() in cap.lower(), f"docs/capibara.md describe «{clave}»")
    dec = open(os.path.join(RAIZ, "docs", "decisoes.md"), encoding="utf-8").read()
    verificar(re.search(r"^## D536\. .*\(decidido el 2026-11-28; v8\.5\.8[^,]*, rama `v8\.5\.8-capibara-editor`\)", dec, re.M), "D536 está en decisoes.md con el formato")
    ayuda = open(os.path.join(RAIZ, "rootfs", "ayuda", "capibara-editor.md"), encoding="utf-8").read()
    verificar("Ctrl+arrastre" in ayuda and "Mayús" in ayuda, "la ayuda del editor explica los gestos nuevos")


# ------------------------------------------------------------------------------------------------ ayudas de ratón con teclas
QMP = [None]   # cliente QMP: el HMP no sostiene una tecla mientras el ratón se mueve (solo la primera vez), el QMP sí (como en h127)


def con_tecla(m, p0, p1, tecla=None, boton=1, tarde=False):
    """Arrastra de p0 a p1 con una tecla (shift, ctrl) apretada: desde antes del clic o, con tarde, desde después de pulsar."""
    q = QMP[0]
    m.mouse_para(*p0)
    time.sleep(0.2)
    if tecla and not tarde:
        q.tecla(True, tecla)
        time.sleep(0.25)
    m.monitor(f"mouse_button {boton}")
    time.sleep(0.25)
    if tecla and tarde:
        q.tecla(True, tecla)
        time.sleep(0.25)
    m.mouse_mover(*p1)
    m.monitor("mouse_button 0")
    time.sleep(0.4)
    if tecla:
        q.tecla(False, tecla)
        time.sleep(0.4)


def clic_con(m, p, tecla):
    q = QMP[0]
    m.mouse_para(*p)
    time.sleep(0.2)
    q.tecla(True, tecla)
    time.sleep(0.25)
    m.monitor("mouse_button 1")
    time.sleep(0.08)
    m.monitor("mouse_button 0")
    time.sleep(0.3)
    q.tecla(False, tecla)
    time.sleep(0.4)


CRUDO = ""


def escena(m):
    """El fichero de la escena guardada: {ruta: (tipo, {propiedad: valor})}."""
    global CRUDO
    out = terminal(m, "cat /tmp/d/escenas/dnd.esc; echo FIN_ESC")
    cuerpo = out.split("echo FIN_ESC")[-1] if "echo FIN_ESC" in out else out
    CRUDO = cuerpo
    nodos_ = {}
    capas = []
    act = None
    en_capa = False
    for l in cuerpo.replace("\r", "").split("\n"):
        mm = re.match(r"\[(\w+) (\S+)(?: padre=(\S+))?\]", l)
        if mm:
            tipo, nom, pad = mm.groups()
            ruta = nom if tipo == "Nodo2D" and nom == "Raiz" else ((pad + "/" if pad and pad != "." else "") + nom)
            if nom == "Raiz":
                ruta = "."
            act = nodos_.setdefault(ruta, (tipo, {}))
            en_capa = False
            continue
        if l.startswith("[capa"):
            en_capa = True
            capas.append([])
            continue
        if en_capa and capas:
            capas[-1].append(l)
        elif act is not None and " = " in l:
            k, v = l.split(" = ", 1)
            act[1][k.strip()] = v.strip()
    return nodos_, capas


def num2(txt):
    return tuple(float(x) for x in txt.split())


def sesion():
    if not os.path.isfile(os.path.join(APPS_RAIZ, "bin", "capibara-editor")):
        raise FalhaTeste("la imagen no lleva capibara-editor (make)")
    preparar_proyecto()
    img = imagem_de_teste("h536", ["--vesa", "--apps", APPS_RAIZ])
    qmp_path = f"/tmp/sagui-h536-{os.getpid()}.sock"
    with Maquina("h536", "ide", imagem=img, memoria="512M", extras=["-qmp", f"unix:{qmp_path},server,nowait"]) as m:
        QMP[0] = Qmp(qmp_path)
        esperar(m, r"sagui:/\$", 150)
        time.sleep(4)
        import h136_opentyrian as h136
        h136.focar_terminal(m)
        m.comando("cp -r /apps/capibara/dnd_editor /tmp/d", 60)
        marca0 = len(m.serial())
        m.comando("/apps/bin/capibara-editor /tmp/d &", 30)
        esperar_serie(m, r"capibara-editor: pronto", 90, marca0)
        time.sleep(1.5)
        t = T(m)
        P = pos(m, marca0)
        n0 = int(esperar_serie(m, r"capibara-editor: escena escenas/dnd.esc nodos (\d+)", 10, marca0))
        verificar(n0 == 6, f"abre la escena de prueba ({n0} nodos)")
        zoom = esperar_serie(m, r"capibara-editor: pos vista_zoom (\d+) ox (-?\d+) oy (-?\d+)", 5, marca0)
        Z, OX, OY = int(zoom[0]), int(zoom[1]), int(zoom[2])
        vx, vy, vl, va = P["vista"]
        mundo = lambda wx, wy: (vx + OX + wx * Z // 1000, vy + OY + wy * Z // 1000)
        ax, ay = P["arbol"][0], P["arbol"][1]
        fila_arbol = lambda ruta: ay + 18 + 2 + arbol_filas(m, marca0)[ruta] * 20 + 10
        rx, ry = P["recursos"][0], P["recursos"][1]

        def recursos():
            s = m.serial()[marca0:]
            u = s.rfind("capibara-editor: recfila 0 ")
            return {r: int(i) for i, n, r in re.findall(r"capibara-editor: recfila (\d+) (\d+) (\S+)", s[u:]) if r != "-"}

        plegado = [False]   # con «Escenas» plegado las demás filas suben (el panel solo enseña 8)
        PLEG = {"img/personajes.png": 3, "img/tilemap.png": 4, "audio/golpe.wav": 6}
        fila_rec = lambda ruta: ry + 18 + 2 + (PLEG[ruta] if plegado[0] and ruta in PLEG else recursos()[ruta]) * 20 + 10
        R = recursos()
        verificar({"img/tilemap.png", "img/personajes.png", "audio/golpe.wav", "escenas/item.esc"} <= set(R), f"el panel de recursos lista el proyecto ({sorted(R)})")
        verificar(R["escenas/item.esc"] * 20 + 12 < P["recursos"][3] - 18 and R["img/personajes.png"] * 20 + 12 < P["recursos"][3] - 18, f"las filas que se usan se ven en el panel (alto {P['recursos'][3]})")

        def elegir(wx, wy, ruta):
            """Elige un nodo con un clic en el lienzo; antes vacía la selección (un clic sobre lo ya elegido no avisa: empieza a moverlo)."""
            marca_ = len(m.serial())
            t.clique(*mundo(10, 10))
            esperar_serie(m, r"capibara-editor: sel - total 0", 8, marca_)
            marca_ = len(m.serial())
            t.clique(*mundo(wx, wy))
            esperar_serie(m, r"capibara-editor: sel %s total 1" % ruta, 8, marca_)

        def hash_ult(m, desde):
            """El hash del texto de la escena ahora: el último que anotó el editor (tras un cambio, un deshacer o un rehacer)."""
            return (re.findall(r"capibara-editor: (?:cambio [^\n]*? hash|\w+ deshacer \d rehacer \d hash) ([0-9a-f]{8})", m.serial()[desde:])[-1],)

        def deshacer():
            b = pos(m, marca0)["boton%d" % BTN["deshacer"]]
            marca = len(m.serial())
            t.clique(b[0] + 20, b[1] + 14)
            return esperar_serie(m, r"capibara-editor: deshacer deshacer \d rehacer \d hash ([0-9a-f]{8}) nodos (\d+)", 8, marca)

        # ------------------------------------------------------------ (1) Recursos -> lienzo
        marca = len(m.serial())
        t.arrastar(rx + 90, fila_rec("img/tilemap.png"), *mundo(100, 120))
        f = re.findall(r"capibara-editor: fantasma (\S+) en (-?\d+) (-?\d+) tam (\d+) (\d+)", m.serial()[marca:])
        verificar(f and f[-1][0] == "img/tilemap.png" and int(f[-1][3]) > 0 and int(f[-1][4]) > 0, f"la vista previa fantasma sigue al puntero con el tamaño de la imagen ({f[-1] if f else None})")
        verificar(f and all(int(a) % 16 == 0 and int(b) % 16 == 0 for _, a, b, _, _ in f), "…y se ajusta a la rejilla (imán)")
        r = esperar_serie(m, r"capibara-editor: soltado img/tilemap.png en (-?\d+) (-?\d+) como (\S+)", 10, marca)
        verificar(int(r[0]) % 16 == 0 and int(r[1]) % 16 == 0 and r[2] == "Tilemap", f"soltar una imagen en el lienzo crea un Sprite con imán a la rejilla ({r})")
        h_antes = hash_ult(m, marca0)
        m.tecla("ctrl-s")
        esperar_serie(m, r"capibara-editor: escena guardada", 8, marca)
        E, _ = escena(m)
        verificar("Tilemap" in E and E["Tilemap"][0] == "Sprite" and E["Tilemap"][1].get("textura") == '"img/tilemap.png"' and num2(E["Tilemap"][1]["posicion"]) == (float(r[0]), float(r[1])),
                  f"la escena guardada lleva el sprite con su textura y su posición ({E.get('Tilemap')})")
        al_editor(m)
        h = deshacer()
        verificar(int(h[1]) == n0, "deshacer quita el sprite soltado")
        marca = len(m.serial())
        t.arrastar(rx + 90, fila_rec("escenas/item.esc"), *mundo(220, 130))
        r = esperar_serie(m, r"capibara-editor: soltado escenas/item.esc en (-?\d+) (-?\d+) como (\S+)", 10, marca)
        verificar(r[2] == "Item", f"soltar una escena en el lienzo la instancia ({r[2]})")
        m.tecla("ctrl-s")
        esperar_serie(m, r"capibara-editor: escena guardada", 8, marca)
        E0, _ = escena(m)
        verificar("item.esc" in CRUDO, "la escena queda instanciada en el fichero")
        al_editor(m)
        t.clique(rx + 10, ry + 18 + 2 + 10)      # el triángulo de «Escenas»: pliega la lista y suben las demás filas
        plegado[0] = True
        time.sleep(0.4)
        marca = len(m.serial())
        t.arrastar(rx + 90, fila_rec("audio/golpe.wav"), *mundo(100, 140))
        r = esperar_serie(m, r"capibara-editor: soltado audio/golpe.wav en (-?\d+) (-?\d+) como (\S+)", 10, marca)
        verificar(r[2] == "Golpe", f"soltar un sonido en el lienzo crea un nodo de sonido ({r[2]})")
        m.tecla("ctrl-s")
        esperar_serie(m, r"capibara-editor: escena guardada", 8, marca)
        E, _ = escena(m)
        verificar(E.get("Golpe", ("",))[0] == "ReproductorAudio" and E["Golpe"][1].get("sonido") == '"audio/golpe.wav"', f"el sonido queda como ReproductorAudio con su sonido ({E.get('Golpe')})")
        verificar("item.esc" in CRUDO, "la escena queda instanciada en el fichero")
        al_editor(m)
        deshacer(); h = deshacer()
        verificar(int(h[1]) == n0, "deshacer quita sonido e instancia (uno a uno)")

        # ------------------------------------------------------------ (2) Recursos -> árbol e inspector
        marca = len(m.serial())
        t.arrastar(rx + 90, fila_rec("img/personajes.png"), ax + 90, fila_arbol("Mundo"))
        r = esperar_serie(m, r"capibara-editor: soltado-arbol (\S+) en (\S+) como (\S+)", 10, marca)
        verificar(r == ("img/personajes.png", "Mundo", "Mundo/Personajes"), f"soltar una imagen sobre un nodo del árbol la hace hija suya ({r})")
        h = deshacer()
        verificar(int(h[1]) == n0, "deshacer quita el hijo")
        elegir(64, 48, "Mundo/A")
        F = filas(m, marca)
        verificar("textura" in F, f"el Sprite elegido muestra la propiedad textura ({len(F)} filas)")
        P = pos(m, marca0)
        ix, iy, il, ia = P["inspetor"]
        fila_y = iy + 18 + 1 + F["textura"] * 22 + 11
        verificar(F["textura"] * 22 + 40 < ia, f"la fila textura es visible en el inspector (fila {F['textura']})")
        marca = len(m.serial())
        t.arrastar(rx + 90, fila_rec("img/personajes.png"), ix + max(70, il * 45 // 100) + 20, fila_y)
        esperar_serie(m, r"capibara-editor: soltado-inspector img/personajes.png en textura", 10, marca)
        r = esperar_serie(m, r"capibara-editor: prop Mundo/A textura = (\S+)", 10, marca)
        verificar(r == '"img/personajes.png"', f"soltar una imagen sobre la propiedad textura la asigna ({r})")
        h = deshacer()
        al_editor(m)

        # ------------------------------------------------------------ (3) selección múltiple
        elegir(64, 48, "Mundo/A")
        marca = len(m.serial())
        clic_con(m, t.abs(*mundo(128, 48)), "shift")
        esperar_serie(m, r"capibara-editor: sel Mundo/A total 2", 8, marca)
        verificar(True, "Mayús+clic en el lienzo añade un nodo a la selección")
        marca = len(m.serial())
        clic_con(m, t.abs(ax + 90, fila_arbol("Mundo/C")), "ctrl")
        r = esperar_serie(m, r"capibara-editor: arbol multi (\S+) total (\d+)", 8, marca)
        verificar(r == ("Mundo/C", "3"), f"Ctrl+clic en el árbol añade un nodo ({r})")
        m.captura("H536-multiseleccion")
        # mover los tres a la vez
        h_pre_mov = hash_ult(m, marca0)
        marca = len(m.serial())
        t.arrastar(*mundo(128, 48), mundo(128, 48)[0] + 40, mundo(128, 48)[1] + 36)
        r = esperar_serie(m, r"capibara-editor: movido (\S+) posicion (-?[\d.]+) (-?[\d.]+) rot [^\n]* nsel (\d+)", 10, marca)
        verificar(r[3] == "3", f"arrastrar mueve los tres nodos elegidos ({r})")
        m.tecla("ctrl-s")
        esperar_serie(m, r"capibara-editor: escena guardada", 8, marca)
        E, _ = escena(m)
        d = [(num2(E[k][1]["posicion"])[0] - o[0], num2(E[k][1]["posicion"])[1] - o[1]) for k, o in (("Mundo/A", (64, 48)), ("Mundo/B", (128, 48)), ("Mundo/C", (192, 48)))]
        verificar(len(set(d)) == 1 and d[0] != (0, 0), f"…los tres con el mismo desplazamiento en el fichero ({d})")
        al_editor(m)
        h = deshacer()
        verificar(h[0] == h_pre_mov[0] and int(h[1]) == n0, "mover varios es un solo paso de deshacer")
        # duplicar y borrar varios
        al_editor(m)
        marca = len(m.serial())
        m.tecla("ctrl-d")
        esperar_serie(m, r"capibara-editor: duplicado (\S+)", 8, marca)
        time.sleep(0.8)
        d3 = re.findall(r"capibara-editor: duplicado (\S+)", m.serial()[marca:])
        verificar(len(d3) == 3, f"Ctrl+D duplica los tres nodos elegidos ({d3})")
        for _ in range(2):   # el foco al árbol (el botón de deshacer se lo quitó): Ctrl+clic quita y vuelve a poner un nodo
            marca = len(m.serial())
            clic_con(m, t.abs(ax + 90, fila_arbol("Mundo/A2")), "ctrl")
            esperar_serie(m, r"capibara-editor: arbol multi Mundo/A2 total \d", 8, marca)
        marca = len(m.serial())
        m.tecla("delete")
        esperar_serie(m, r"capibara-editor: borrados 3", 8, marca)
        verificar(True, "Supr borra los tres duplicados que quedaron elegidos")
        h = deshacer()
        verificar(int(h[1]) == n0 + 3, f"deshacer el borrado devuelve los tres nodos en un solo paso ({h[1]} nodos)")
        h = deshacer()
        verificar(int(h[1]) == n0, f"deshacer la duplicación quita los tres (un solo paso, {h[1]} nodos)")
        # rectángulo con Mayús añade
        elegir(128, 48, "Mundo/B")
        marca = len(m.serial())
        con_tecla(m, t.abs(*mundo(176, 20)), t.abs(*mundo(214, 80)), "shift")
        r = esperar_serie(m, r"capibara-editor: rectangulo (-?\d+) (-?\d+) (-?\d+) (-?\d+) toca (\d+)", 10, marca)
        verificar(int(r[4]) == 2, f"Mayús+rectángulo añade lo que toca a lo elegido ({r[4]} nodos: B y C)")

        # ------------------------------------------------------------ (4) Ctrl+arrastre, sin imán al vuelo, flechas
        elegir(64, 48, "Mundo/A")
        marca = len(m.serial())
        con_tecla(m, t.abs(*mundo(64, 48)), t.abs(mundo(64, 48)[0] + 30, mundo(64, 48)[1] + 40), "ctrl")
        esperar_serie(m, r"capibara-editor: duplicando-arrastrando 1", 10, marca)
        r = esperar_serie(m, r"capibara-editor: duplicado-arrastrando (\S+) posicion (-?[\d.]+) (-?[\d.]+) rot", 10, marca)
        verificar(r[0] == "Mundo/A2", f"Ctrl+arrastre arrastra una copia ({r[0]})")
        m.tecla("ctrl-s")
        esperar_serie(m, r"capibara-editor: escena guardada", 8, marca)
        E, _ = escena(m)
        verificar(num2(E["Mundo/A"][1]["posicion"]) == (64, 48) and num2(E["Mundo/A2"][1]["posicion"]) != (64, 48), "el original se queda y la copia está en la posición nueva")
        al_editor(m)
        h = deshacer()
        verificar(int(h[1]) == n0, "Ctrl+arrastre es un solo paso de deshacer")
        # Mayús durante el arrastre: sin imán
        elegir(128, 48, "Mundo/B")
        marca = len(m.serial())
        con_tecla(m, t.abs(*mundo(128, 48)), t.abs(mundo(128, 48)[0] + 23, mundo(128, 48)[1] + 17), "shift", tarde=True)
        r = esperar_serie(m, r"capibara-editor: movido Mundo/B posicion (-?[\d.]+) (-?[\d.]+) rot", 10, marca)
        verificar(float(r[0]) % 16 != 0 or float(r[1]) % 16 != 0, f"Mayús durante el arrastre quita el imán ({r})")
        # flechas
        al_editor(m)
        elegir(192, 48, "Mundo/C")
        h_pre = hash_ult(m, marca0)
        marca = len(m.serial())
        for k in ("right", "right", "right", "down"):
            m.tecla(k, 0.3)
        r = esperar_serie(m, r"capibara-editor: flechas Mundo/C posicion (-?[\d.]+) (-?[\d.]+)", 8, marca)
        time.sleep(0.5)
        verificar((float(r[0]), float(r[1])) == (195.0, 49.0), f"las flechas mueven 1 px ({r})")
        marca = len(m.serial())
        m.tecla("shift-right", 0.4)
        r = esperar_serie(m, r"capibara-editor: flechas Mundo/C posicion (-?[\d.]+) (-?[\d.]+)", 8, marca)
        verificar(float(r[0]) == 211.0, f"Mayús+flecha mueve una celda de la rejilla ({r})")
        h = deshacer()
        verificar(h[0] == h_pre[0], "las flechas seguidas son un solo paso de deshacer")

        # ------------------------------------------------------------ (5) mapa de casillas: relleno y borrado de rectángulos
        al_editor(m)
        P = pos(m, marca0)
        marca = len(m.serial())
        t.clique(ax + 90, fila_arbol("Mundo/Mapa"))
        esperar_serie(m, r"capibara-editor: arbol elegido Mundo/Mapa", 8, marca)
        b = P["boton%d" % BTN["pintar"]]
        marca = len(m.serial())
        t.clique(b[0] + b[2] // 2, b[1] + 14)
        esperar_serie(m, r"capibara-editor: boton %d modo 3" % BTN["pintar"], 8, marca)
        px_, py_ = P["paleta"][0], P["paleta"][1]
        marca = len(m.serial())
        t.clique(px_ + 36 * 2 + 18, py_ + 18 + 36 * 1 + 18)
        esperar_serie(m, r"capibara-editor: casillas 2 1 2 1", 8, marca)
        celda = lambda cx, cy: mundo(cx * 18 + 9, 90 + cy * 18 + 9)
        marca = len(m.serial())
        con_tecla(m, t.abs(*celda(2, 0)), t.abs(*celda(6, 2)), "shift")
        r = esperar_serie(m, r"capibara-editor: rellenadas (\d+) casillas capa (\d+)", 10, marca)
        verificar(int(r[0]) == 15, f"Mayús+arrastre rellena un rectángulo de casillas ({r[0]} = 5 x 3)")
        marca = len(m.serial())
        con_tecla(m, t.abs(*celda(3, 1)), t.abs(*celda(4, 2)), "shift", boton=2)
        r = esperar_serie(m, r"capibara-editor: borradas-rectangulo (\d+) casillas", 10, marca)
        verificar(int(r) == 4, f"Mayús+botón derecho borra un rectángulo ({r} = 2 x 2)")
        m.tecla("ctrl-s")
        esperar_serie(m, r"capibara-editor: escena guardada", 8, marca)
        _, capas = escena(m)
        filas_c = [l.split() for l in capas[0] if len(l.split()) == 16 and all(re.fullmatch(r"\.|\d+", x) for x in l.split())] if capas else []
        llenas = sum(1 for f_ in filas_c for x in f_ if x != ".")
        verificar(len(filas_c) == 4 and llenas == 11 and filas_c[0][2] == "22" and filas_c[1][3] == "." and filas_c[2][4] == ".", f"la escena guardada lleva 15 - 4 = 11 casillas ({llenas}; fila 0: {filas_c[0] if filas_c else None})")
        al_editor(m)
        h = deshacer(); h = deshacer()
        m.captura("H536-casillas")
        # ------------------------------------------------------------ (6) arrastrar sobre un número del inspector
        marca = len(m.serial())
        t.clique(ax + 90, fila_arbol("Mundo/A"))
        esperar_serie(m, r"capibara-editor: arbol elegido Mundo/A", 8, marca)
        F = filas(m, marca)
        P = pos(m, marca0)
        ix, iy, il, ia = P["inspetor"]
        col = max(70, il * 45 // 100)
        fy = iy + 18 + 1 + F["posicion x"] * 22 + 11
        h_pre = hash_ult(m, marca0)
        marca = len(m.serial())
        t.arrastar(ix + col + 20, fy, ix + col + 60, fy)
        time.sleep(0.5)
        v = [float(x) for x in re.findall(r"capibara-editor: prop Mundo/A posicion = (-?[\d.]+) ", m.serial()[marca:])]
        verificar(v and v[-1] > 64 + 4, f"arrastrar sobre un número del inspector cambia el valor ({64} -> {v[-1] if v else None})")
        h = deshacer()
        verificar(h[0] == h_pre[0], "el arrastre sobre un número es un solo paso de deshacer")
        m.captura("H536-arrastrar-soltar")
        # ------------------------------------------------------------ (7) el motor carga lo guardado
        m.tecla("ctrl-s")
        time.sleep(1.0)
        out = terminal(m, "/apps/bin/capibara /tmp/d --cuadros 10 --gpu=no")
        verificar("CAPI_HASH" in out and "desconocida" not in out and "[CAPI] no se pudo" not in out, "el motor carga la escena guardada sin avisos")


def main():
    print("== documentación")
    documentacion()
    print("== QEMU")
    sesion()
    print("H536 OK")


if __name__ == "__main__":
    try:
        main()
    except (FalhaTeste, AssertionError) as e:
        print("FALLO:", e)
        sys.exit(1)
