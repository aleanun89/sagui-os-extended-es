#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H678 - Cipó: el motor CSS con hojas grandes, <details> y <dialog> (D680).

Sin Internet: dos páginas generadas aquí y servidas desde el anfitrión.

  A. Índice de reglas y variables (lo que rompía GitHub, docs/cipo-web-real.md):
     - 6000 clases distintas antes de la regla buena: la tabla de baldes era fija de 4096 entradas, se
       llenaba y las reglas de después no se indexaban (`.objetivo` perdía su position:absolute);
     - clases con escapes de Tailwind (`.md\\:verde`, `.w-1\\/2`, `.\\31 0`);
     - la regla de la clase 18.ª de un elemento con 20 (se miraban 12);
     - reglas de solo atributo (`[data-x=y]`) y `:root`;
     - propiedades personalizadas: gana la de más especificidad, `!important`, y al quitar por JS la
       clase que define una variable, el hijo vuelve a la heredada (antes la lista no se vaciaba y
       quedaba el valor viejo).
  B. <details> cerrado no enseña su texto suelto (rojo) y un clic de verdad en <summary> lo abre (con el
     evento toggle); <dialog>: show/showModal/close, returnValue, evento close, modal fijo y Escape.
"""
import http.server
import os
import re
import sys
import threading
import time

AQUI = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, AQUI)
sys.path.insert(0, os.path.join(AQUI, "web"))
from qemu import Maquina, verificar, imagem_de_teste  # noqa: E402
import comprobar  # noqa: E402

VERDE = "rgb(0, 128, 0)"


def pagina_a():
    reglas = "".join(".k%d{color:#%06x}" % (i, i) for i in range(6000))
    css = (reglas +
           ".objetivo{position:absolute;left:300px;color:rgb(0,128,0)}"
           ".md\\:verde{color:rgb(0,128,0)} .w-1\\/2{width:50%} .\\31 0{color:rgb(0,128,0)}"
           ".cl17{color:rgb(0,128,0)}"
           "[data-x=\"y\"]{color:rgb(0,128,0)}"
           ":root{--raiz:rgb(0,128,0)} .usa-raiz{color:var(--raiz,red)}"
           "#esp{--c:rgb(0,128,0)} .p1{--c:rgb(255,0,0)} .usa-c{color:var(--c)}"
           ".imp{--d:rgb(0,128,0) !important} #imp2{--d:rgb(255,0,0)} .usa-d{color:var(--d)}"
           "body{--t:rgb(0,128,0)} .tema{--t:rgb(255,0,0)} .usa-t{color:var(--t)}")
    clases20 = " ".join("cl%d" % i for i in range(20))
    cuerpo = ('<p class="objetivo" id="obj">objetivo</p><p class="md:verde" id="esc1">a</p><div class="w-1/2" id="esc2">b</div>'
              '<p class="10" id="esc3">c</p><p class="%s" id="muchas">d</p><p data-x="y" id="atr">e</p><p class="usa-raiz" id="raiz">f</p>'
              '<div id="esp" class="p1"><span class="usa-c" id="vc">g</span></div>'
              '<div id="imp2" class="imp"><span class="usa-d" id="vd">h</span></div>'
              '<div class="tema" id="tema"><span class="usa-t" id="vt">i</span></div>') % clases20
    js = ("function c(id){return getComputedStyle(document.getElementById(id)).color}"
          "var o=getComputedStyle(document.getElementById('obj'));"
          "console.log('H678A objetivo='+o.position+','+o.color);"
          "console.log('H678A escapes='+c('esc1')+'|'+getComputedStyle(document.getElementById('esc2')).width+'|'+c('esc3'));"
          "console.log('H678A muchas='+c('muchas')+' atr='+c('atr')+' raiz='+c('raiz'));"
          "console.log('H678A vars esp='+c('vc')+' imp='+c('vd')+' tema='+c('vt'));"
          "document.getElementById('tema').className='';"
          "setTimeout(function(){console.log('H678A sin-tema='+c('vt'));console.log('H678A FIN');},300);")
    return ("<!DOCTYPE html><html><head><meta charset=utf-8><title>H678 indice</title><style>" + css +
            "</style></head><body>" + cuerpo + "<script>" + js + "</script></body></html>").encode()


def pagina_b():
    return ("""<!DOCTYPE html><html><head><meta charset=utf-8><title>H678 details</title><style>
body{margin:0;font:16px sans-serif;background:#fff}
#o{position:absolute;left:0;top:0;width:8px;height:8px;background:#f0f}
#d1{position:absolute;left:20px;top:30px;width:300px;color:#f00;font-size:24px}
#d1 summary{color:#00f}
#g{background:#0c0;color:#000;width:200px;height:80px}
</style></head><body><div id="o"></div>
<details id="d1"><summary id="s1">Abrir detalles</summary>TEXTO SUELTO ROJO ROJO</details>
<dialog id="g">Dialogo</dialog>
<script>
var d=document.getElementById('d1'),g=document.getElementById('g'),s=document.getElementById('s1');
d.addEventListener('toggle',function(){console.log('H678B toggle open='+d.open)});
var r=s.getBoundingClientRect();
console.log('H678B summary x='+Math.round(r.left)+' y='+Math.round(r.top)+' w='+Math.round(r.width)+' h='+Math.round(r.height));
console.log('H678B dialogo display='+getComputedStyle(g).display+' api='+(typeof g.showModal)+','+(typeof HTMLDialogElement));
var cerr=0;g.addEventListener('close',function(){cerr++;console.log('H678B close rv='+g.returnValue+' n='+cerr)});
g.show();console.log('H678B show open='+g.open+' pos='+getComputedStyle(g).position);
g.close('uno');
g.showModal();console.log('H678B modal open='+g.open+' pos='+getComputedStyle(g).position);
console.log('H678B FIN');
</script></body></html>""").encode()


PAGINAS = {"/a.html": pagina_a(), "/b.html": pagina_b()}


class Tratador(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def do_GET(self):
        corpo = PAGINAS.get(self.path)
        self.send_response(200 if corpo else 404)
        self.send_header("Content-Type", "text/html; charset=utf-8")
        self.send_header("Content-Length", str(len(corpo or b"")))
        self.end_headers()
        if corpo:
            self.wfile.write(corpo)


def esperar(m, texto, desde=0, tempo=120):
    fim = time.time() + tempo
    while time.time() < fim:
        if m.serial_bruto().find(texto, desde) >= 0:
            return True
        time.sleep(0.3)
    return False


def linha(s, prefixo):
    r = re.search(re.escape(prefixo) + r"(.*)", s)
    return r.group(1).strip() if r else ""


def rojo(c):
    return c is not None and c[0] > 180 and c[1] < 90 and c[2] < 90


def verde_dlg(c):
    return c is not None and c[1] > 150 and c[0] < 80 and c[2] < 80


def main():
    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Tratador)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    base = "http://10.0.2.2:%d/" % srv.server_address[1]
    try:
        with Maquina("h678", "ide", imagem=imagem_de_teste("/apps/bin/cipo " + base + "a.html", ["--vesa"]), memoria="1G",
                     extras=["-nic", "user,model=e1000"]) as m:
            m.mouse_para(1000, 740)
            verificar(esperar(m, "H678A FIN"), "la página A (6000 reglas) se abre y termina su guion")
            s = m.serial_bruto()
            t = re.search(r"cipo: css leer (\d+) ms, cascada (\d+) ms", s)
            idx = re.search(r"cipo: css total (\d+) regras, (\d+) universales, (\d+) claves", s)
            print("   ", t.group(0) if t else "sin tiempos", "|", idx.group(0) if idx else "sin índice")
            verificar(idx and int(idx.group(3)) > 6000, "el índice guarda más de 4096 claves (%s)" % (idx.group(3) if idx else "?"))
            verificar(linha(s, "H678A objetivo=") == "absolute," + VERDE,
                      "la regla tras 6000 clases distintas vale (antes se perdía): %s" % linha(s, "H678A objetivo="))
            verificar(linha(s, "H678A escapes=") == VERDE + "|" + linha(s, "H678A escapes=").split("|")[1] + "|" + VERDE and
                      linha(s, "H678A escapes=").split("|")[1] not in ("", "auto", "0px"),
                      "clases con escapes: .md\\:verde, .w-1\\/2 y .\\31 0 (%s)" % linha(s, "H678A escapes="))
            verificar(linha(s, "H678A muchas=") == "%s atr=%s raiz=%s" % (VERDE, VERDE, VERDE),
                      "la clase 18.ª de 20, [data-x=y] y :root (%s)" % linha(s, "H678A muchas="))
            verificar(linha(s, "H678A vars ") == "esp=%s imp=%s tema=rgb(255, 0, 0)" % (VERDE, VERDE),
                      "variables: gana la más específica y la !important (%s)" % linha(s, "H678A vars "))
            verificar(linha(s, "H678A sin-tema=") == VERDE,
                      "al quitar la clase que define la variable, vale la heredada (%s)" % linha(s, "H678A sin-tema="))
            m.captura("H678-indice")

            # B: <details> y <dialog>
            desde = len(m.serial_bruto())
            m.tecla("ctrl-l", 0.3)
            m.digitar(base + "b.html", 0.05)
            m.tecla("ret", 0.2)
            verificar(esperar(m, "H678B FIN", desde), "la página B se abre")
            time.sleep(1.5)
            s = m.serial_bruto()[desde:]
            print("   ", " | ".join(l.split("H678B ")[1] for l in s.splitlines() if "H678B " in l))
            verificar(linha(s, "H678B dialogo display=") == "none api=function,function", "<dialog> cerrado no se ve y tiene la API (%s)" % linha(s, "H678B dialogo display="))
            verificar(linha(s, "H678B show open=") == "true pos=absolute", "show() lo abre sin modal (%s)" % linha(s, "H678B show open="))
            verificar("H678B close rv=uno n=1" in s, "close('uno'): evento close y returnValue")
            verificar(linha(s, "H678B modal open=") == "true pos=fixed", "showModal(): abierto y fijo (%s)" % linha(s, "H678B modal open="))
            c = m.captura("H678-details-cerrado")
            pixel, larg, alt = comprobar.leer(c)
            o = comprobar.origen(pixel, larg, alt)
            verificar(o is not None, "la página B se ve (marca de origen)")
            ox, oy = o
            sm = re.search(r"summary x=(\d+) y=(\d+) w=(\d+) h=(\d+)", s)
            sx, sy, sw, sh = (int(v) for v in sm.groups())
            rojos = sum(1 for y in range(oy + sy - 4, oy + sy + 3 * sh) for x in range(ox + 20, ox + 330, 2) if rojo(pixel(x, y)))
            verificar(rojos == 0, "<details> cerrado: el texto suelto (rojo) no se ve (%d píxeles rojos)" % rojos)
            verdes = sum(1 for y in range(0, alt, 4) for x in range(0, larg, 4) if verde_dlg(pixel(x, y)))
            verificar(verdes > 200, "el diálogo modal se pinta (%d muestras verdes)" % verdes)
            # Escape cierra el modal (antes, un clic en un sitio vacío de la página para que el teclado vaya a ella)
            m.clique(ox + 700, oy + 450)
            time.sleep(0.5)
            m.tecla("esc", 0.3)
            verificar(esperar(m, "H678B close rv=uno n=2", desde, 15), "Escape cierra el diálogo modal (evento close)")
            # un clic de verdad en el <summary> abre el <details>
            m.clique(ox + sx + 10, oy + sy + sh // 2)
            verificar(esperar(m, "H678B toggle open=true", desde, 15), "el clic en <summary> abre el <details> (evento toggle)")
            time.sleep(1.5)
            c = m.captura("H678-details-abierto")
            pixel, larg, alt = comprobar.leer(c)
            rojos = sum(1 for y in range(oy + sy - 4, oy + sy + 3 * sh) for x in range(ox + 20, ox + 330, 2) if rojo(pixel(x, y)))
            verificar(rojos > 20, "<details> abierto: el texto suelto se ve (%d píxeles rojos)" % rojos)
    finally:
        srv.shutdown()
    return 0


if __name__ == "__main__":
    sys.exit(main())
