#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H540 (D540) - mejoras del menú Inicio: estilos «Dos columnas» y «Moderno».

Criterio (imagen gráfica con /home persistente, 1024x768, datos sintéticos):
  - anclar y quitar programas (clic derecho > «Anclar a Inicio» / «Quitar de Inicio»); queda en ~/.config/inicio.conf y
    tras reiniciar el menú sigue con el anclado;
  - los «más usados» salen de un contador por programa (se guarda en la misma cuenta);
  - el buscador encuentra programas, páginas de Configuración (por nombre y por palabra clave), documentos recientes y
    acciones (apagar, captura...), agrupados por tipo, e Intro abre el primero;
  - «Todos los programas» alfabético (cabeceras de letra) y por grupos;
  - la columna de la derecha: carpetas de la persona (se crean), Impresoras (lleva a su página), Configuración y Ayuda;
  - el botón de la cuenta y el de apagado abren su menú;
  - documentos recientes por programa (los que anotan los diálogos de abrir y guardar de la libsagui);
  - teclado: la tecla Windows abre y cierra, escribir busca al momento, flechas, Intro, Esc y Tab entre zonas;
  - clic derecho: abrir, anclar, acceso directo en el escritorio, carpeta del programa;
  - la animación de apertura dura unos 120 ms y el acento del sistema colorea la selección.
Capturas: docs/capturas/H540-*.png.
"""
import os
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, cor_do_pixel  # noqa: E402
import h363_barra_menu as h  # noqa: E402

A = h.A


def abrir(m, estilo, nome=None, teclado=False):
    """Abre el menú (con el ratón o con la tecla Windows) y devuelve (rectángulo, captura)."""
    k = len(m.serial())
    if teclado:
        m.tecla("meta_l")
        h.esperar(m, rf"menu Inicio aberto \(teclado, estilo {estilo}\)", 15, k)
    else:
        m.clique(30, 12)
        h.esperar(m, rf"menu Inicio aberto \(mouse, estilo {estilo}\)", 15, k)
    time.sleep(0.9)
    r = h.painel(m, k)
    png = m.captura(f"H540-{nome}") if nome else None
    return r, png


def cerrar(m):
    k = len(m.serial())
    m.tecla("esc")
    time.sleep(0.5)
    if "inicio painel fechado" not in m.serial()[k:]:
        m.tecla("esc")
        time.sleep(0.5)


def diseno(m):
    g = re.findall(r"inicio diseno busca=\(([-\d,]+)\) lista=\(([-\d,]+)\) dir=\(([-\d,]+)\) botoes=\(([-\d,]+)\) cuenta=\(([-\d,]+)\)", m.serial())[-1]
    return [tuple(int(v) for v in x.split(",")) for x in g]


def lineas(m, desde=0):
    """Las líneas de la lista del último panel (o búsqueda): [(tipo/texto, y, alto)] con y relativa a la lista."""
    g = re.findall(r"inicio lineas: (\S.*)", m.serial()[desde:])[-1].replace("\r", "")
    return [(n, int(y), int(a)) for n, y, a in (re.match(r"(.*)@(\d+)\+(\d+)$", e).groups() for e in g.split("|"))]


def fila(m, nombre, desde=0):
    """Coordenadas de pantalla (x, y) del centro de la línea «nombre» de la lista del panel abierto."""
    busca, lista, dire, boton, cuenta = diseno(m)
    for n, y, a in lineas(m, desde):
        if n == nombre:
            return lista[0] + 80, lista[1] + y + a // 2
    raise AssertionError(f"no hay una línea «{nombre}» en {lineas(m, desde)}")


def fichero(m, ruta):
    return m.comando(f"cat {ruta}")


def principal():
    img = h.imagem_persistente("h540")
    with Maquina("h540", "ide", imagem=img, snapshot=False) as m:
        m.pos_barra_arriba = True
        m.cy = 12
        m.esperar_serial("sagui:/$", 180)
        time.sleep(3)

        # ---- 0. datos sintéticos: un documento y su anotación de «recientes» (como la que deja el diálogo de abrir)
        m.comando("echo hola > /home/h540-nota.txt")
        m.comando("mkdir -p /home/.config")
        m.comando("printf 'editor\\t/home/h540-nota.txt\\n' > /home/.config/recientes")
        out = fichero(m, "/home/.config/recientes")
        verificar("h540-nota.txt" in out, "datos sintéticos: el documento reciente está anotado")

        # ---- 1. «Dos columnas»: vacío, anclar y quitar
        h.ajustar(m, "inicio_menu=2", "inicio_animacion=0", "inicio_iconos=1")
        r, png = abrir(m, 2, "1-dos-columnas")
        mx, my, ml, ma = r["mx"], r["my"], r["ml"], r["ma"]
        verificar(ml == 500 and ma >= 400, f"dos columnas: tamaño {ml}x{ma}")
        log = m.serial()
        verificar(re.search(r"inicio painel aberto estilo 2 .* 0 anclados", log) is not None, "dos columnas: sin anclados al principio")
        # el primer «más usado» está en y = cabecera 54 + tres títulos (22) = 120 (iconos grandes: 40 px de alto)
        k = len(m.serial())
        ls = lineas(m, 0)
        primero = [n for n, y, a in ls if n not in ("titulo", "cuadricula", "otro", "grupo")][0]
        px, py = fila(m, primero)
        m.clique(px, py, botao=2)
        h.esperar(m, r"inicio menu contextual de '(.*?)' \((\d) entradas\)", 10, k)
        n_ent = int(re.findall(r"inicio menu contextual de '.*?' \((\d) entradas\)", m.serial()[k:])[-1])
        verificar(n_ent >= 4, f"clic derecho: menú contextual con {n_ent} entradas (abrir, anclar, acceso directo, carpeta...)")
        time.sleep(0.4)
        m.captura("H540-2-menu-contextual")
        # popup en el clic (clamp dentro del panel): «Anclar a Inicio» es la segunda entrada
        k = len(m.serial())
        m.clique(px + 40, py + 3 + 24 + 12)
        h.esperar(m, r"inicio: anclado (\S+) \((\d+) anclados\)", 10, k)
        time.sleep(0.5)
        prog = re.findall(r"inicio: anclado (\S+) \(", m.serial()[k:])[-1]
        png = m.captura("H540-3-anclado")
        verificar(len(h.regiao(png, mx + 8, my + 54 + 22 + 4, 32, 32)) > 2, "anclar: el icono del anclado se ve en la cuadrícula (32 px)")
        cerrar(m)   # con el menú abierto el teclado es suyo: para usar la consola se cierra
        conf = fichero(m, "/home/.config/inicio.conf")
        verificar(f"fijar={prog}" in conf, f"anclar: inicio.conf guarda fijar={prog}")
        # quitar: clic derecho sobre la casilla y «Quitar de Inicio»
        r, _ = abrir(m, 2)
        k = len(m.serial())
        qx, qy = mx + 6 + 30, my + 54 + 22 + 20
        m.clique(qx, qy, botao=2)
        h.esperar(m, r"inicio menu contextual de", 10, k)
        time.sleep(0.3)
        m.captura("H540-3b-menu-de-anclado")
        k = len(m.serial())
        m.clique(qx + 40, qy + 3 + 24 + 12)
        h.esperar(m, r"inicio: desanclado (\S+) \((\d+) anclados\)", 10, k)
        cerrar(m)
        verificar(f"fijar={prog}" not in fichero(m, "/home/.config/inicio.conf"), "quitar: inicio.conf ya no lo tiene")
        # se vuelve a anclar para la prueba de persistencia
        r, _ = abrir(m, 2)
        k = len(m.serial())
        m.clique(px, py, botao=2)
        h.esperar(m, r"inicio menu contextual de", 10, k)
        time.sleep(0.3)
        k = len(m.serial())
        m.clique(px + 40, py + 3 + 24 + 12)
        h.esperar(m, r"inicio: anclado", 10, k)
        cerrar(m)

        # ---- 2. el buscador: programa, página de Configuración (nombre y palabra clave), documento reciente y acción
        r, _ = abrir(m, 2)
        k = len(m.serial())
        m.digitar("wallpaper", 0.1)
        n = int(h.esperar(m, r"inicio busca 'wallpaper': (\d+) resultados", 10, k))
        verificar(n >= 1, f"buscar «wallpaper» (palabra clave de Colores y fondo): {n} resultado(s)")
        time.sleep(0.5)
        m.captura("H540-4-busca-ajuste")
        k = len(m.serial())
        m.tecla("ret")
        h.esperar(m, r"inicio -> configuracion --ventana escritorio", 15, k)
        verificar("inicio painel fechado" in m.serial()[k:], "buscar: Intro abre la página de Configuración y cierra el menú")
        time.sleep(2.0)
        h.foco(m)
        r, _ = abrir(m, 2)
        k = len(m.serial())
        m.digitar("h540", 0.1)
        h.esperar(m, r"inicio busca 'h540': (\d+) resultados", 10, k)
        time.sleep(0.4)
        m.captura("H540-5-busca-documento")
        k = len(m.serial())
        m.tecla("ret")
        h.esperar(m, r"inicio -> /bin/editor /home/h540-nota.txt", 15, k)
        verificar(True, "buscar: el documento reciente se abre con el programa que lo anotó")
        time.sleep(2.0)
        h.foco(m)
        r, _ = abrir(m, 2)
        k = len(m.serial())
        m.digitar("hacer una captura", 0.1)
        h.esperar(m, r"inicio busca 'hacer una captura': (\d+) resultados", 10, k)
        time.sleep(0.4)
        m.captura("H540-6-busca-accion")
        k = len(m.serial())
        m.tecla("ret")
        h.esperar(m, r"inicio -> captura \(pid", 15, k)
        verificar(True, "buscar: la acción «captura de pantalla» se ejecuta")
        time.sleep(2.0)
        h.foco(m)
        r, _ = abrir(m, 2)
        k = len(m.serial())
        m.digitar("apagar", 0.1)
        n = int(h.esperar(m, r"inicio busca 'apagar': (\d+) resultados", 10, k))
        verificar(n >= 1, f"buscar «apagar»: la acción sale ({n})")
        # Esc borra la búsqueda y otro Esc cierra
        k = len(m.serial())
        m.tecla("esc")
        h.esperar(m, r"inicio busca '': (\d+) resultados", 10, k)
        verificar("inicio painel fechado" not in m.serial()[k:], "Esc con texto en el buscador solo lo borra")
        cerrar(m)

        # ---- 3. «Todos los programas»: alfabético con cabeceras de letra y por grupos
        r, _ = abrir(m, 2)
        k = len(m.serial())
        m.tecla("end")
        m.tecla("ret")
        h.esperar(m, r"inicio: todos os programas", 10, k)
        time.sleep(0.6)
        png = m.captura("H540-7-todos-alfabetico")
        mx, my = r["mx"], r["my"]
        verificar(len(h.regiao(png, mx + 8, my + 54 + 28 + 28 + 2, 24, 18)) >= 2, "alfabético: la primera cabecera de letra se dibuja")
        k = len(m.serial())
        m.tecla("down")
        m.tecla("ret")
        h.esperar(m, r"inicio: todos os programas por grupos", 10, k)
        m.captura("H540-8-todos-por-grupos")
        cerrar(m)
        time.sleep(0.5)
        h.foco(m)

        # ---- 4. la columna de la derecha: carpetas, Impresoras, Configuración, Ayuda; la cuenta y el apagado
        out = m.comando("ls /home")
        for d in ("Documentos", "Imagenes", "Descargas", "Musica", "Videos"):
            verificar(d in out, f"carpeta de la persona creada: /home/{d}")
        r, png = abrir(m, 2, "9-columna-derecha", teclado=True)
        busca, lista, dire, boton, cuenta = diseno(m)
        # Tab: de la lista a los lugares; abajo 7 veces hasta «Impresoras» (Archivos + 5 carpetas = 6; la 7.ª fila)
        m.tecla("tab")
        for _ in range(6):
            m.tecla("down")
        k = len(m.serial())
        m.tecla("ret")
        h.esperar(m, r"inicio -> configuracion --ventana impresoras", 15, k)
        verificar(True, "Impresoras lleva a su página de Configuración")
        time.sleep(2.5)
        h.foco(m)
        # unidades de red de la cuenta (D485): una más en la columna de la derecha
        m.comando("printf 'nube\\thttps://ejemplo.invalid/dav\\t-\\t0\\t-\\t0\\n' > /home/.config/unidades-red")
        k = len(m.serial())
        r, _ = abrir(m, 2)
        verificar(re.search(r"inicio painel aberto estilo 2 .* 13 lugares", m.serial()[k:]) is not None, "la unidad de red «nube» sale en la columna de la derecha (13 lugares)")
        cerrar(m)
        m.comando("rm /home/.config/unidades-red")
        r, _ = abrir(m, 2)
        busca, lista, dire, boton, cuenta = diseno(m)
        k = len(m.serial())
        m.clique(boton[0] + 20, boton[1] + 12)
        h.esperar(m, r"inicio menu de apagado \((\d+) entradas\)", 10, k)
        time.sleep(0.4)
        m.captura("H540-10-menu-apagado")
        m.tecla("esc")
        time.sleep(0.4)
        k = len(m.serial())
        m.clique(cuenta[0] + 60, cuenta[1] + 20)
        h.esperar(m, r"inicio menu de cuenta \((\d+) entradas\)", 10, k)
        time.sleep(0.4)
        m.captura("H540-11-menu-cuenta")
        cerrar(m)
        time.sleep(0.4)
        cerrar(m)

        # ---- 5. documentos recientes por programa: «Editor» es de los más usados; con el ratón encima se abre su lista
        k = len(m.serial())
        r, _ = abrir(m, 2)
        ex, ey = fila(m, "Editor de texto", k)
        k = len(m.serial())
        m.mouse_para(ex, ey)
        h.esperar(m, r"inicio recientes de 'Editor de texto': (\d+)", 10, k)
        verificar(True, "documentos recientes: el ratón quieto sobre «Editor de texto» abre su lista")
        time.sleep(0.4)
        m.captura("H540-12-recientes-por-programa")
        k = len(m.serial())
        m.tecla("ret")
        h.esperar(m, r"inicio -> /bin/editor /home/h540-nota.txt", 15, k)
        time.sleep(2.0)
        h.foco(m)

        # ---- 6. teclado: la tecla Windows abre y cierra; escribir busca; Tab recorre las zonas
        k = len(m.serial())
        m.tecla("meta_l")
        h.esperar(m, r"menu Inicio aberto \(teclado", 15, k)
        time.sleep(0.5)
        k = len(m.serial())
        m.tecla("meta_l")
        h.esperar(m, r"inicio painel fechado", 10, k)
        verificar(True, "la tecla Windows abre y vuelve a cerrar el menú")
        k = len(m.serial())
        m.tecla("meta_l")
        h.esperar(m, r"menu Inicio aberto \(teclado", 15, k)
        time.sleep(0.5)
        k = len(m.serial())
        m.digitar("cal", 0.1)
        h.esperar(m, r"inicio busca 'cal': (\d+) resultados", 10, k)
        verificar(True, "escribir con el menú abierto busca al momento")
        k = len(m.serial())
        m.tecla("down")
        m.tecla("up")
        cerrar(m)
        cerrar(m)

        # ---- 7. acceso directo en el escritorio y carpeta del programa (clic derecho)
        r, _ = abrir(m, 2)
        mx, my = r["mx"], r["my"]
        k = len(m.serial())
        ls = lineas(m, 0)
        usado = [n for n, y, a in ls if n not in ("titulo", "cuadricula", "otro", "grupo")][0]
        cx, cy = fila(m, usado)
        m.clique(cx, cy, botao=2)
        h.esperar(m, r"inicio menu contextual de", 10, k)
        time.sleep(0.3)
        k = len(m.serial())
        m.clique(cx + 40, cy + 3 + 48 + 12)
        h.esperar(m, r"inicio: acceso directo a .* en el escritorio: creado", 10, k)
        time.sleep(1.0)
        verificar("atajo=" in fichero(m, "/home/.config/inicio.conf"), "acceso directo: inicio.conf lo recuerda")
        png = m.captura("H540-13-acceso-directo")
        verificar("[ICONOS] acceso directo" in m.serial(), "acceso directo: el icono ocupa una casilla del escritorio")

        # ---- 8. animación de apertura (unos 120 ms) y acento del sistema
        h.ajustar(m, "inicio_animacion=1")
        k = len(m.serial())
        m.clique(30, 12)
        h.esperar(m, r"inicio painel aberto estilo 2 .* con animacion", 15, k)
        ms = int(h.esperar(m, r"inicio animacion terminada \((\d+) ms\)", 10, k))
        verificar(100 <= ms <= 250, f"la animación de apertura dura {ms} ms (unos 120)")
        time.sleep(0.5)
        cerrar(m)
        time.sleep(0.5)
        h.ajustar(m, "inicio_animacion=0")
        m.comando("configuracion acento 2E7D32")
        time.sleep(1.5)
        r, png = abrir(m, 2, "14-acento-verde", teclado=True)
        mx, my = r["mx"], r["my"]
        c = cor_do_pixel(png, mx + 10, my + 54 + 22 + 3)   # la casilla seleccionada de los anclados
        verificar(h.perto(c, (0x2E, 0x7D, 0x32), 6), f"el acento del sistema colorea la selección {c}")
        cerrar(m)
        m.comando("configuracion acento 1B3F94")

        # ---- 9. «Moderno»: anclados, buscador, columna con la cuenta
        h.ajustar(m, "inicio_menu=3")
        r, png = abrir(m, 3, "15-moderno")
        verificar(r["ml"] == 540, f"moderno: tamaño {r['ml']}x{r['ma']}")
        k = len(m.serial())
        m.digitar("impre", 0.1)
        h.esperar(m, r"inicio busca 'impre': (\d+) resultados", 10, k)
        time.sleep(0.4)
        m.captura("H540-16-moderno-busca")
        cerrar(m)
        cerrar(m)
        m.comando("sync")
        time.sleep(1.0)

    # ---- 10. tras reiniciar, el anclado sigue ahí y los más usados guardan el contador
    with Maquina("h540-b", "ide", imagem=img, snapshot=False) as m:
        m.pos_barra_arriba = True
        m.cy = 12
        m.esperar_serial("sagui:/$", 180)
        time.sleep(3)
        conf = fichero(m, "/home/.config/inicio.conf")
        verificar("fijar=" in conf and "uso=" in conf, "tras reiniciar: inicio.conf sigue con los anclados y los usos")
        h.ajustar(m, "inicio_menu=2")
        k = len(m.serial())
        m.clique(30, 12)
        h.esperar(m, r"menu Inicio aberto \(mouse, estilo 2\)", 15, k)
        time.sleep(0.8)
        verificar(re.search(r"inicio painel aberto estilo 2 .* 1 anclados", m.serial()[k:]) is not None, "tras reiniciar: el menú abre con 1 anclado")
        m.captura("H540-17-tras-reiniciar")
        cerrar(m)
        m.comando("configuracion barra restablecer")
    return 0


if __name__ == "__main__":
    sys.exit(principal())
