#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""galeria_datos.py - convierte los iconos e ilustraciones libres descargados al formato de la galería (D538).

Lo llama tools/galeria_datos.sh (que baja y comprueba los paquetes); no suele ejecutarse a mano.

  galeria_datos.py DESTINO --tabler DIR --lucide DIR --material DIR --clipart DIR_SVG --lista tools/galeria_clipart_lista.txt

  Tabler Icons (MIT)            DIR = package/ del paquete npm @tabler/icons (se salta la categoría «Brand»: logotipos de marcas)
  Lucide (ISC)                  DIR = package/ de lucide-static
  Material Symbols (Apache-2.0) DIR = package/ de @material-symbols/svg-400 (estilo «outlined», sin las variantes rellenas)
  Openclipart (CC0)             DIR_SVG = los SVG ya bajados (id.svg) y la lista fija con sus sumas
"""
import argparse
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import galeria_svg as G  # noqa: E402

# palabras de iconos en inglés -> español (varias separadas por «/»; la primera sirve para el nombre)
DIC = """
home=casa/inicio/hogar;house=casa/vivienda;user=usuario/persona;users=usuarios/grupo;person=persona;people=gente/personas;group=grupo;
settings=ajustes/configuración;setting=ajuste;search=buscar/búsqueda;zoom=zoom/ampliar;in=dentro/acercar;out=fuera/alejar;menu=menú;
close=cerrar;x=aspa/cerrar;check=comprobar/correcto/marca;plus=más/añadir/sumar;minus=menos/quitar/restar;add=añadir;remove=quitar;delete=borrar/eliminar;
trash=papelera/basura;edit=editar;pencil=lápiz;pen=bolígrafo/pluma;copy=copiar;paste=pegar;cut=cortar;save=guardar;download=descargar;upload=subir/cargar;
share=compartir;link=enlace/vínculo;unlink=desenlazar;lock=candado/bloquear;unlock=desbloquear;key=llave;eye=ojo/ver;hidden=oculto;
arrow=flecha;left=izquierda;right=derecha;up=arriba;down=abajo;back=atrás/volver;forward=adelante;next=siguiente;previous=anterior;chevron=chevrón;
caret=triángulo;refresh=actualizar/recargar;reload=recargar;rotate=girar/rotar;sync=sincronizar;undo=deshacer;redo=rehacer;repeat=repetir;
play=reproducir;pause=pausa;stop=detener/parar;record=grabar;skip=saltar;rewind=rebobinar;fast=rápido;volume=volumen;mute=silencio;music=música;
video=vídeo;camera=cámara;image=imagen;photo=foto;picture=imagen/foto;gallery=galería;film=película;movie=película/cine;
file=archivo/fichero;files=archivos;folder=carpeta;document=documento;text=texto;note=nota;notes=notas;book=libro;books=libros;bookmark=marcador;
calendar=calendario/fecha;clock=reloj/hora;time=hora/tiempo;timer=temporizador;alarm=alarma;bell=campana/notificación;notification=notificación;
mail=correo/email;email=correo/email;message=mensaje;chat=charla/chat;comment=comentario;phone=teléfono;call=llamada;mobile=móvil;smartphone=móvil;
tablet=tableta;laptop=portátil;computer=ordenador;desktop=escritorio/sobremesa;monitor=monitor/pantalla;screen=pantalla;keyboard=teclado;mouse=ratón;
printer=impresora;scanner=escáner;server=servidor;database=base de datos;cloud=nube;wifi=wifi/inalámbrico;network=red;bluetooth=bluetooth;usb=usb;
battery=batería/pila;power=energía/encender;plug=enchufe;bolt=rayo;lightning=rayo;flash=destello/flash;bulb=bombilla;lamp=lámpara;light=luz;sun=sol;moon=luna;
star=estrella;heart=corazón;like=me gusta;thumb=pulgar;flag=bandera;pin=chincheta/ubicación;map=mapa;location=ubicación;compass=brújula;navigation=navegación;
globe=globo/mundo;world=mundo;earth=tierra;planet=planeta;rocket=cohete;satellite=satélite;
car=coche/automóvil;bus=autobús;train=tren;plane=avión;airplane=avión;bike=bicicleta;bicycle=bicicleta;motorcycle=moto;truck=camión;ship=barco;boat=barco;
shopping=compras;cart=carrito;bag=bolsa;basket=cesta;store=tienda;shop=tienda;credit=crédito;card=tarjeta;wallet=cartera;money=dinero;coin=moneda;
dollar=dólar;euro=euro;pound=libra;yen=yen;currency=moneda;percent=porcentaje;tag=etiqueta;price=precio;gift=regalo;
chart=gráfico;graph=gráfico;bar=barras;pie=circular/tarta;line=línea;trending=tendencia;analytics=analítica;presentation=presentación;
tool=herramienta;tools=herramientas;wrench=llave inglesa;hammer=martillo;screwdriver=destornillador;gear=engranaje;cog=engranaje;
filter=filtro;sort=ordenar;list=lista;grid=cuadrícula/rejilla;layout=diseño/maquetación;table=tabla;column=columna;row=fila;
layers=capas;layer=capa;stack=pila;box=caja;package=paquete;archive=archivo comprimido;inbox=bandeja;
info=información;help=ayuda;question=pregunta;alert=alerta/aviso;warning=advertencia/aviso;error=error;danger=peligro;shield=escudo;security=seguridad;
bug=error/bicho;code=código;terminal=terminal/consola;command=comando;brackets=corchetes;braces=llaves;
bold=negrita;italic=cursiva;underline=subrayado;strikethrough=tachado;align=alinear;center=centro/centrar;justify=justificar;indent=sangría;heading=título/encabezado;
paragraph=párrafo;quote=cita;font=fuente/tipografía;type=tipo/texto;
square=cuadrado;circle=círculo;triangle=triángulo;rectangle=rectángulo;hexagon=hexágono;octagon=octágono;diamond=rombo;shape=forma;shapes=formas;
paint=pintura/pintar;brush=pincel;palette=paleta;color=color;droplet=gota;drop=gota;fill=relleno;eraser=goma;ruler=regla;crop=recortar;scissors=tijeras;
wand=varita;magic=magia;sparkles=destellos;
tree=árbol;leaf=hoja;flower=flor;plant=planta;seed=semilla;mountain=montaña;wave=ola/onda;water=agua;fire=fuego;flame=llama;snowflake=copo de nieve;
rain=lluvia;wind=viento;umbrella=paraguas;thermometer=termómetro;
food=comida;coffee=café;cup=taza;beer=cerveza;wine=vino;pizza=pizza;apple=manzana;cake=tarta/pastel;utensils=cubiertos;
animal=animal;cat=gato;dog=perro;bird=pájaro/ave;fish=pez;bug=insecto;paw=pata;
medical=médico/medicina;health=salud;pill=pastilla;heartbeat=latido;stethoscope=estetoscopio;hospital=hospital;
school=escuela;education=educación;graduation=graduación;building=edificio;buildings=edificios;city=ciudad;bank=banco;factory=fábrica;
gamepad=mando;game=juego;dice=dado;puzzle=puzle/rompecabezas;trophy=trofeo/premio;medal=medalla;award=premio;
accessibility=accesibilidad;adjustments=ajustes;apps=aplicaciones;app=aplicación;window=ventana;door=puerta;
hand=mano;fingerprint=huella;face=cara;smile=sonrisa;mood=ánimo;happy=feliz;sad=triste;
open=abrir;new=nuevo;full=completo/lleno;empty=vacío;off=apagado/desactivado;on=encendido/activado;all=todo;
horizontal=horizontal;vertical=vertical;side=lado;top=superior;bottom=inferior;
cross=cruz;dot=punto;dots=puntos;more=más;less=menos;split=dividir;merge=unir/fusionar;join=unir;
send=enviar;receive=recibir;reply=responder;forward=reenviar;attach=adjuntar;attachment=adjunto;paperclip=clip;
calculator=calculadora;math=matemáticas;function=función;sigma=sigma;infinity=infinito;
microphone=micrófono;speaker=altavoz;headphones=auriculares;radio=radio;antenna=antena;signal=señal;
lab=laboratorio;flask=matraz;microscope=microscopio;atom=átomo;dna=ADN;
robot=robot;ai=IA;brain=cerebro;
"""
ES = {}
for ent in DIC.replace('\n', '').split(';'):
    if '=' in ent:
        k, v = ent.split('=', 1)
        ES[k.strip()] = [x.strip() for x in v.split('/') if x.strip()]

CAT_TABLER = {'System': 'Sistema', 'Devices': 'Dispositivos', 'Design': 'Diseño', 'Arrows': 'Flechas', 'Map': 'Mapas', 'Document': 'Documentos',
              'E-commerce': 'Comercio', 'Letters': 'Letras', 'Text': 'Texto', 'Numbers': 'Números', 'Shapes': 'Formas', 'Media': 'Multimedia',
              'Communication': 'Comunicación', 'Buildings': 'Edificios', 'Food': 'Comida', 'Vehicles': 'Vehículos', 'Math': 'Matemáticas',
              'Health': 'Salud', 'Sport': 'Deporte', 'Currencies': 'Monedas', 'Development': 'Desarrollo', 'Database': 'Bases de datos',
              'Weather': 'Tiempo', 'Photography': 'Fotografía', 'Mood': 'Ánimo', 'Nature': 'Naturaleza', 'Games': 'Juegos', 'Computers': 'Ordenadores',
              'Laundry': 'Lavandería', 'Charts': 'Gráficos', 'Symbols': 'Símbolos', 'Badges': 'Insignias', 'Version control': 'Control de versiones',
              'Animals': 'Animales', 'Electrical': 'Eléctrico', 'Gender': 'Género', 'Gestures': 'Gestos', 'Extensions': 'Extensiones',
              'Zodiac': 'Zodíaco', 'Logic': 'Lógica'}

# logotipos de marcas (marcas registradas): fuera de la galería aunque la licencia del dibujo lo permita
MARCAS = set('''facebook twitter instagram linkedin github gitlab chrome figma framer trello slack youtube twitch dribbble codepen codesandbox pocket
android apple windows ios linux ubuntu paypal visa mastercard amex whatsapp telegram discord skype spotify netflix amazon google microsoft
tiktok pinterest reddit snapchat tumblr vimeo wechat line behance flickr medium npm docker kubernetes react vue angular svelte rust python java
atlassian jira confluence bitbucket cloudflare aws azure gcp stripe shopify wordpress'''.split())


def es_de(nombre_en, extra=()):
    """Nombre en español (si todas las palabras se conocen) y palabras clave en inglés y español."""
    toks = [t for t in re.split(r'[-_ ]+', nombre_en.lower()) if t]
    claves = []
    todo = True
    nombre = []
    for t in toks:
        if t in ES:
            nombre.append(ES[t][0])
            claves += ES[t]
        elif t.isdigit() or len(t) <= 1:
            nombre.append(t)
        else:
            todo = False
            nombre.append(t)
    for e in extra:
        for t in re.split(r'[-_ ]+', e.lower()):
            if t in ES:
                claves += ES[t]
    return (' '.join(nombre) if todo and nombre else ' '.join(toks)), toks, claves


def unico(seq):
    v = []
    for x in seq:
        if x and x not in v:
            v.append(x)
    return v


def tabler(dest, base):
    meta = json.load(open(os.path.join(base, 'icons.json'), encoding='utf-8'))
    b = G.Biblioteca('tabler', 'Iconos Tabler', 'MIT', 'Tabler Icons, Pawel Kuna y colaboradores (tabler.io/icons), licencia MIT', 30)
    conv = G.Conversor(escala=1000)
    n = mal = 0
    for estilo, sub, sufijo in (('outline', 'outline', ''), ('filled', 'filled', '-filled')):
        d = os.path.join(base, 'icons', sub)
        for f in sorted(os.listdir(d)):
            if not f.endswith('.svg'):
                continue
            nom = f[:-4]
            m = meta.get(nom, {})
            cat = m.get('category', 'Sistema')
            if cat == 'Brand' or nom.split('-')[0] in MARCAS:
                continue
            try:
                W, H, rutas = conv.leer(open(os.path.join(d, f), 'rb').read())
            except G.NoSoportado:
                mal += 1
                continue
            nombre, toks, claves = es_de(nom, [str(x) for x in m.get('tags', [])[:6]])
            tags = [str(t).lower() for t in m.get('tags', [])[:10]]
            b.añadir(nom + sufijo, CAT_TABLER.get(cat, cat) + (' (rellenos)' if sufijo else ''), nombre + (' (relleno)' if sufijo else ''),
                     ' '.join(unico(toks + tags + claves)), W, H, rutas, (160, 160, 840, 840))
            n += 1
    r = b.guardar(dest)
    print('tabler: %d iconos, %d sin convertir, %d bytes de trazados' % (r[0], mal, r[1]))


def lucide(dest, base):
    tags = json.load(open(os.path.join(base, 'tags.json'), encoding='utf-8'))
    b = G.Biblioteca('lucide', 'Iconos Lucide', 'ISC', 'Lucide Icons and Contributors (lucide.dev), licencia ISC (con parte de Feather, MIT)', 31)
    conv = G.Conversor(escala=1000)
    d = os.path.join(base, 'icons')
    n = mal = 0
    for f in sorted(os.listdir(d)):
        if not f.endswith('.svg'):
            continue
        nom = f[:-4]
        if nom.split('-')[0] in MARCAS:
            continue
        try:
            W, H, rutas = conv.leer(open(os.path.join(d, f), 'rb').read())
        except G.NoSoportado:
            mal += 1
            continue
        t = [str(x).lower() for x in tags.get(nom, [])[:10]]
        nombre, toks, claves = es_de(nom, t[:6])
        b.añadir(nom, 'Iconos', nombre, ' '.join(unico(toks + t + claves)), W, H, rutas, (160, 160, 840, 840))
        n += 1
    r = b.guardar(dest)
    print('lucide: %d iconos, %d sin convertir, %d bytes de trazados' % (r[0], mal, r[1]))


def material(dest, base):
    b = G.Biblioteca('material', 'Iconos Material Symbols', 'Apache-2.0', 'Material Symbols de Google (fonts.google.com/icons), licencia Apache 2.0', 32)
    conv = G.Conversor(escala=1000, rel_defecto='l', trazo_defecto='-')
    d = os.path.join(base, 'outlined')
    n = mal = 0
    for f in sorted(os.listdir(d)):
        if not f.endswith('.svg') or f.endswith('-fill.svg'):
            continue
        nom = f[:-4]
        if nom.split('-')[0] in MARCAS:
            continue
        try:
            W, H, rutas = conv.leer(open(os.path.join(d, f), 'rb').read())
        except G.NoSoportado:
            mal += 1
            continue
        nombre, toks, claves = es_de(nom)
        b.añadir(nom, 'Iconos', nombre, ' '.join(unico(toks + claves)), W, H, rutas, (160, 160, 840, 840))
        n += 1
    r = b.guardar(dest)
    print('material: %d iconos, %d sin convertir, %d bytes de trazados' % (r[0], mal, r[1]))


def clipart(dest, base, lista):
    b = G.Biblioteca('clipart', 'Ilustraciones Openclipart', 'CC0 1.0', 'Openclipart (openclipart.org), dominio publico CC0; autores en cada ficha de su pagina', 40)
    conv = G.Conversor(escala=4000, rel_defecto='000000', actual='000000')
    n = mal = 0
    for ln in open(lista, encoding='utf-8'):
        if ln.startswith('#') or not ln.strip():
            continue
        ident, slug, cat, nombre, claves = ln.rstrip('\n').split('|')[:5]
        ruta = os.path.join(base, ident + '.svg')
        try:
            W, H, rutas = conv.leer(open(ruta, 'rb').read())
        except (G.NoSoportado, OSError, Exception):  # noqa: BLE001
            mal += 1
            continue
        b.añadir('oc%s' % ident, cat, nombre, claves, W, H, rutas, (100, 100, 900, 900))
        n += 1
    r = b.guardar(dest)
    print('clipart: %d ilustraciones, %d sin convertir, %d bytes de trazados' % (r[0], mal, r[1]))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('destino')
    ap.add_argument('--tabler')
    ap.add_argument('--lucide')
    ap.add_argument('--material')
    ap.add_argument('--clipart')
    ap.add_argument('--lista')
    a = ap.parse_args()
    os.makedirs(a.destino, exist_ok=True)
    if a.tabler:
        tabler(a.destino, a.tabler)
    if a.lucide:
        lucide(a.destino, a.lucide)
    if a.material:
        material(a.destino, a.material)
    if a.clipart and a.lista:
        clipart(a.destino, a.clipart, a.lista)


if __name__ == '__main__':
    main()
