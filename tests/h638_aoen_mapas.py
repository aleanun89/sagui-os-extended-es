#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""H638 - AoEN: editor de mapas (D644).

En el PC (tests/aoen_mapas.c, sin datos del juego original): un mapa hecho con las funciones del editor (lago con agua honda,
bosque, oro, peces, caballos y tres inicios) se guarda, se vuelve a abrir igual y se juega: la partida tiene el tamaño del mapa
(no el del menú), tantos jugadores como inicios (aunque se pidan más), cada centro urbano en su inicio, el árbol pegado al inicio
despejado y la máquina (en los tres inicios) recoge recursos durante dos minutos.

Editor de escenarios (D644 ampliada), también en el PC y sin datos: mapa de partida hecho con el generador (terreno, recursos y animales
sin jugadores; sus posiciones pasan a ser los inicios; misma semilla, mismo mapa), nombre del mapa (solo ASCII, límite de largo, se guarda),
deshacer (terreno, objetos, inicios y datos de jugadores; 24 pasos), pinceles de bosque (claros, densidad por trazo) y de costa (no queda
agua honda a menos de 3 casillas de tierra), escenario versión 2 (unidades y edificios de un jugador, civilización, edad y recursos
iniciales; el jugador con unidades no recibe el inicio estándar) y la lectura de mapas de la versión 1.
"""
import os
import re
import subprocess
import sys
import tempfile

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def main():
    d0 = os.path.join(RAIZ, "userland", "juegos", "aoen")
    fuentes = [os.path.join(d0, f) for f in sorted(os.listdir(d0)) if f.endswith(".c") and f not in ("aoen_config.c", "puente.c", "main.c", "rendimiento.c") and not f.startswith("ui_")]
    sdl = subprocess.run(["sdl2-config", "--cflags"], capture_output=True, text=True).stdout.split()
    libs = subprocess.run(["sdl2-config", "--libs"], capture_output=True, text=True).stdout.split()
    tmp = tempfile.mkdtemp(prefix="h638_")
    exe = os.path.join(tmp, "aoen_mapas")
    subprocess.run(["gcc", "-std=gnu99", "-O2", "-w", "-I", d0, "-I", os.path.join(RAIZ, "userland", "terceros", "stbimage")] + sdl +
                   ["-o", exe, os.path.join(RAIZ, "tests", "aoen_mapas.c")] + fuentes + libs + ["-lm", "-lpthread"], check=True, cwd=RAIZ)
    env = dict(os.environ, HOME=tmp, XDG_CONFIG_HOME=os.path.join(tmp, "cfg"), SDL_VIDEODRIVER="dummy", AOEN_NOSOUND="1")
    r = subprocess.run([exe, os.path.join(tmp, "lago.aoenmap")], capture_output=True, text=True, timeout=600, env=env, cwd=tmp)
    print(r.stdout)
    v = {}
    for linea in r.stdout.splitlines():
        for k, val in re.findall(r"(\w+)=(\S+)", linea):
            primero = linea.split()[0]
            v[primero + "." + k if "=" not in primero else k] = val
    fallos = []
    def mira(cond, texto):
        print(("OK   " if cond else "FALLO ") + texto)
        if not cond:
            fallos.append(texto)
    mira(r.returncode == 0, "el arnés termina bien")
    mira(v.get("guardar") == "1" and v.get("ocupado") == "1", "se guarda; no se pone un árbol encima de los peces")
    mira(v.get("abrir") == "1" and v.get("nombre") == "Lago" and v.get("lado") == "80" and v.get("inicios") == "3", "se abre con su nombre, tamaño e inicios")
    mira(v.get("agua") == str(20 * 15) and v.get("arboles") == "11" and v.get("oro") == "2" and v.get("peces") == "1" and v.get("caballos") == "1", "terreno y objetos iguales al abrir")
    mira(v.get("partida.lado") == "80" and v.get("partida.jugadores") == "3" and v.get("partida.centros") == "3", "la partida usa el mapa: 80x80 y 3 jugadores aunque se pidan 4 en 150")
    mira(v.get("partida.centros_en_inicio") == "1" and v.get("partida.aldeanos") == "12", "centros urbanos en los inicios, 4 aldeanos cada uno")
    mira(v.get("partida.arboles") == "10" and v.get("partida.oro") == "2", "el árbol junto al inicio se despeja; el resto se queda")
    mira(int(v.get("minuto.recogido", "0")) > 0, "la máquina recoge recursos en el mapa editado")
    # --- editor de escenarios ---
    mira(v.get("generado.ok") == "1" and v.get("generado.lado") == "100" and v.get("generado.inicios") == "4", "mapa generado: 100x100 con 4 inicios")
    mira(v.get("generado.dueno") == "0" and v.get("generado.centros") == "0" and v.get("generado.aldeanos") == "0", "el mapa generado no trae unidades ni edificios de jugadores")
    mira(v.get("generado.arboles") == "1" and v.get("generado.oro") == "1" and v.get("generado.agua") == "1", "conserva bosques, minas y agua del generador")
    mira(v.get("generado.separados") == "1" and v.get("generado.en_tierra") == "1", "los inicios salen separados y en tierra")
    mira(v.get("generado.igual") == "1" and v.get("generado.otro") == "1", "misma semilla, mismo terreno; otro tipo o semilla, otro")
    mira(v.get("generado.guardar") == "1" and v.get("generado.abrir") == "1" and v.get("generado.inicios") == "4" and v.get("generado.ini0") == "1", "el mapa generado se guarda y se abre con sus inicios")
    mira(v.get("nombre.texto") == "IslaOr", "el nombre admite ASCII imprimible, ignora el resto y borra con retroceso")
    mira(v.get("nombre.largo") == "31" and v.get("nombre.guardado") == "IslaOr", "el nombre tiene límite de largo y se guarda con el mapa")
    mira(v.get("deshacerb.ok") == "1" and v.get("deshacerb.terreno") == "1" and v.get("deshacerb.arboles") == "1" and v.get("deshacerb.inicios") == "2" and v.get("deshacerb.civ") == "4", "deshacer vuelve al estado B: terreno, árboles, 2 inicios y la civilización del jugador 2")
    mira(v.get("deshacera.ok") == "1" and v.get("deshacera.terreno") == "1" and v.get("deshacera.arboles") == "0" and v.get("deshacera.inicios") == "1" and v.get("deshacera.civ") == "-1", "y al estado A: sin los árboles, con 1 inicio y la civilización por defecto")
    mira(v.get("deshacer.vacio") == "0", "con la pila vacía no hay nada que deshacer")
    mira(v.get("deshacer.pila") == "24", "la pila de deshacer guarda 24 pasos")
    mira(v.get("bosque.repetido") == "0" and v.get("bosque.claros") == "1" and v.get("bosque.otro") == "1", "el bosque deja claros, no se pisa y cambia de un trazo a otro")
    area = int(v.get("bosque.area", "1")); puestos = int(v.get("bosque.puestos", "0"))
    mira(0.25 * area < puestos < 0.9 * area, "densidad del bosque natural: %d árboles en %d casillas" % (puestos, area))
    mira(v.get("costa.cambio") == "1" and v.get("costa.hondas") == "1" and v.get("costa.queda_hondo") == "1" and v.get("costa.honda_junto_a_tierra") == "0", "la costa pone agua poco honda junto a la tierra y deja el centro hondo")
    mira(v.get("escenario.aldeanos") == "3" and v.get("escenario.cuartel") == "1" and v.get("escenario.muro") == "1", "se ponen aldeanos, un cuartel y una muralla de un jugador")
    mira(v.get("escenario.en_agua") == "0" and v.get("escenario.barco") == "1" and v.get("escenario.barco_tierra") == "0" and v.get("escenario.caballo") == "0", "validación: edificio no en el agua, barco solo en el agua, animales sin dueño")
    mira(v.get("escenario.abrir") == "1" and v.get("escenario.civ") == "3" and v.get("escenario.edad") == "2" and v.get("escenario.madera") == "777" and v.get("escenario.comida") == "-1" and v.get("escenario.dueno") == "6", "el escenario v2 guarda civilización, edad, recursos y las 6 entidades con dueño")
    mira(v.get("juego.jugadores") == "2" and v.get("juego.tc0") == "1" and v.get("juego.aldeanos0") == "4", "el jugador sin unidades fijadas empieza con el inicio estándar")
    mira(v.get("juego.tc1") == "0" and v.get("juego.aldeanos1") == "3" and v.get("juego.cuartel") == "1" and v.get("juego.muros") == "1" and v.get("juego.barcos") == "1", "el jugador con unidades fijadas empieza solo con ellas (sin centro urbano estándar)")
    mira(v.get("juego.civ1") == "3" and v.get("juego.civ0") == "1" and v.get("juego.edad1") == "2" and v.get("juego.edad0") == "0", "la partida aplica la civilización y la edad del escenario")
    mira(v.get("juego.madera1") == "777" and v.get("juego.madera0") == "100" and v.get("juego.comida1") == "50", "recursos: los del escenario donde los fija y los de la configuración en el resto")
    mira(v.get("juego.sigue") == "1", "la partida del escenario avanza sin problema")
    mira(v.get("v1.abrir") == "1" and v.get("v1.version") == "1" and v.get("v1.civ") == "-1" and v.get("v1.dueno") == "0", "un mapa de la versión 1 se abre sin escenario")
    mira(v.get("v1.jugadores") == "2" and v.get("v1.centros") == "2" and v.get("v1.aldeanos") == "8" and v.get("v1.civ1") == "1", "un mapa de la versión 1 se juega con inicio estándar")
    if fallos:
        print("H638: %d fallos" % len(fallos))
        return 1
    print("H638: todo bien")
    return 0


if __name__ == "__main__":
    sys.exit(main())
