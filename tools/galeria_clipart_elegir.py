#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""galeria_clipart_elegir.py - elige las ilustraciones de Openclipart (CC0) de la galería (D538). Se usa UNA vez para
fijar la lista; tools/galeria_datos.sh baja después exactamente esas con su SHA-256 (tools/galeria_clipart_lista.txt).

  python3 tools/galeria_clipart_elegir.py tools/galeria_clipart_lista.txt

Busca en openclipart.org por palabras en inglés (una por tema), se queda con las dos primeras ilustraciones sencillas
(sin degradados, filtros, imágenes ni texto; pocos trazados) de cada búsqueda y descarta títulos dudosos. Openclipart
declara todo su contenido en el dominio público (CC0): https://openclipart.org/faq
"""
import hashlib
import os
import re
import sys
import time
import urllib.request

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import galeria_svg as G  # noqa: E402

UA = {'User-Agent': 'SaguiOS-galeria/1.0 (seleccion de ilustraciones CC0)'}
VETADO = re.compile(r'(?i)(pin.?up|nude|naked|sexy|bikini|lingerie|erotic|porn|adult|gun|rifle|pistol|weapon|nazi|swastika|'
                    r'bomb|skull|blood|logo|trademark|flag of|animated|remix|beer|wine|cigar|smok|drug|marijuana|cannabis|devil|satan|'
                    r'hitler|isis|terror|war |dead|corpse|violence|kill)')

# categoría: [(consulta en inglés, nombre en español, palabras clave en español)]
TEMAS = {
    'Oficina': [('pencil', 'Lápiz', 'lapiz escribir'), ('stapler', 'Grapadora', 'oficina'), ('paperclip', 'Clip', 'sujetapapeles'),
                ('calculator', 'Calculadora', 'cuentas'), ('desk lamp', 'Lámpara de escritorio', 'flexo luz'), ('folder', 'Carpeta', 'archivo documentos'),
                ('envelope', 'Sobre', 'carta correo'), ('printer', 'Impresora', 'imprimir'), ('scissors', 'Tijeras', 'cortar'),
                ('notebook', 'Cuaderno', 'libreta apuntes'), ('clipboard', 'Portapapeles', 'tabla notas'), ('briefcase', 'Maletín', 'trabajo negocios'),
                ('rubber stamp', 'Sello', 'estampar'), ('office chair', 'Silla de oficina', 'asiento'), ('calendar', 'Calendario', 'fecha agenda'),
                ('pen', 'Bolígrafo', 'pluma escribir')],
    'Educación': [('book', 'Libro', 'leer lectura'), ('school', 'Escuela', 'colegio'), ('graduation cap', 'Birrete', 'graduacion universidad'),
                  ('backpack', 'Mochila', 'escolar'), ('blackboard', 'Pizarra', 'clase'), ('globe', 'Globo terráqueo', 'mundo geografia'),
                  ('microscope', 'Microscopio', 'ciencia laboratorio'), ('ruler', 'Regla', 'medir'), ('abacus', 'Ábaco', 'contar matematicas'),
                  ('school bus', 'Autobús escolar', 'transporte'), ('trophy', 'Trofeo', 'premio campeon'), ('chemistry flask', 'Matraz', 'quimica laboratorio')],
    'Naturaleza': [('tree', 'Árbol', 'bosque'), ('flower', 'Flor', 'planta jardin'), ('leaf', 'Hoja', 'planta'), ('mountain', 'Montaña', 'monte paisaje'),
                   ('sun', 'Sol', 'dia luz'), ('cloud', 'Nube', 'cielo'), ('rain', 'Lluvia', 'tiempo'), ('mushroom', 'Seta', 'hongo bosque'),
                   ('cactus', 'Cactus', 'desierto'), ('butterfly', 'Mariposa', 'insecto'), ('bird', 'Pájaro', 'ave'), ('palm tree', 'Palmera', 'playa'),
                   ('snowflake', 'Copo de nieve', 'invierno'), ('rainbow', 'Arcoíris', 'cielo'), ('moon', 'Luna', 'noche')],
    'Transporte': [('car', 'Coche', 'automovil'), ('bus', 'Autobús', 'transporte publico'), ('train', 'Tren', 'ferrocarril'), ('airplane', 'Avión', 'volar aeropuerto'),
                   ('bicycle', 'Bicicleta', 'bici'), ('ship', 'Barco', 'mar navegar'), ('truck', 'Camión', 'carga'), ('helicopter', 'Helicóptero', 'volar'),
                   ('motorcycle', 'Moto', 'motocicleta'), ('rocket', 'Cohete', 'espacio'), ('sailboat', 'Velero', 'barco vela'), ('taxi', 'Taxi', 'coche')],
    'Personas': [('teacher', 'Maestro', 'profesor docente'), ('doctor', 'Médico', 'doctor salud'), ('student', 'Estudiante', 'alumno'),
                 ('worker', 'Obrero', 'trabajador construccion'), ('chef', 'Cocinero', 'chef cocina'), ('firefighter', 'Bombero', 'fuego'),
                 ('astronaut', 'Astronauta', 'espacio'), ('child', 'Niño', 'infancia'), ('family', 'Familia', 'padres hijos'),
                 ('farmer', 'Granjero', 'agricultor campo'), ('nurse', 'Enfermera', 'salud hospital'), ('police', 'Policía', 'agente'),
                 ('musician', 'Músico', 'musica'), ('scientist', 'Científico', 'ciencia laboratorio')],
    'Celebraciones': [('balloon', 'Globo', 'fiesta cumpleanos'), ('gift', 'Regalo', 'presente paquete'), ('birthday cake', 'Tarta de cumpleaños', 'pastel fiesta'),
                      ('party hat', 'Gorro de fiesta', 'cumpleanos'), ('fireworks', 'Fuegos artificiales', 'celebracion'), ('christmas tree', 'Árbol de Navidad', 'navidad'),
                      ('confetti', 'Confeti', 'fiesta'), ('easter egg', 'Huevo de Pascua', 'pascua'), ('heart', 'Corazón', 'amor san valentin'),
                      ('pumpkin', 'Calabaza', 'halloween otoño'), ('star', 'Estrella', 'brillo'), ('candle', 'Vela', 'cumpleanos')],
    'Animales': [('cat', 'Gato', 'felino mascota'), ('dog', 'Perro', 'mascota'), ('fish', 'Pez', 'mar acuario'), ('horse', 'Caballo', 'granja'),
                 ('cow', 'Vaca', 'granja'), ('elephant', 'Elefante', 'selva safari'), ('rabbit', 'Conejo', 'mascota'), ('owl', 'Búho', 'ave noche'),
                 ('penguin', 'Pingüino', 'polo'), ('turtle', 'Tortuga', 'reptil'), ('lion', 'León', 'felino safari'), ('bee', 'Abeja', 'insecto miel')],
    'Comida': [('apple', 'Manzana', 'fruta'), ('banana', 'Plátano', 'fruta'), ('pizza', 'Pizza', 'comida'), ('coffee cup', 'Taza de café', 'bebida'),
               ('bread', 'Pan', 'panaderia'), ('carrot', 'Zanahoria', 'verdura'), ('cheese', 'Queso', 'lacteo'), ('ice cream', 'Helado', 'postre'),
               ('hamburger', 'Hamburguesa', 'comida rapida'), ('orange', 'Naranja', 'fruta'), ('egg', 'Huevo', 'desayuno'), ('strawberry', 'Fresa', 'fruta')],
    'Casa': [('house', 'Casa', 'hogar vivienda'), ('sofa', 'Sofá', 'salon'), ('key', 'Llave', 'abrir'), ('table lamp', 'Lámpara', 'luz'),
             ('window', 'Ventana', 'casa'), ('door', 'Puerta', 'entrada'), ('bed', 'Cama', 'dormir'), ('bathtub', 'Bañera', 'baño'),
             ('refrigerator', 'Nevera', 'cocina'), ('clock', 'Reloj', 'hora'), ('broom', 'Escoba', 'limpieza'), ('teapot', 'Tetera', 'cocina té')],
    'Tecnología': [('computer', 'Ordenador', 'pc'), ('laptop', 'Portátil', 'ordenador'), ('smartphone', 'Teléfono inteligente', 'movil'), ('camera', 'Cámara', 'foto'),
                   ('headphones', 'Auriculares', 'musica'), ('robot', 'Robot', 'maquina'), ('satellite', 'Satélite', 'espacio'), ('usb', 'Memoria USB', 'pendrive'),
                   ('television', 'Televisor', 'pantalla'), ('light bulb', 'Bombilla', 'idea luz'), ('battery', 'Batería', 'energia'), ('keyboard', 'Teclado', 'escribir')],
    'Música y deportes': [('guitar', 'Guitarra', 'musica instrumento'), ('piano', 'Piano', 'musica teclado'), ('drum', 'Tambor', 'percusion'),
                          ('violin', 'Violín', 'cuerda'), ('soccer ball', 'Balón de fútbol', 'deporte'), ('basketball', 'Baloncesto', 'deporte'),
                          ('tennis racket', 'Raqueta', 'deporte'), ('medal', 'Medalla', 'premio'), ('trumpet', 'Trompeta', 'musica'), ('dumbbell', 'Pesa', 'gimnasio')],
    'Salud y ciencia': [('stethoscope', 'Estetoscopio', 'medico'), ('pill', 'Pastilla', 'medicina'), ('syringe', 'Jeringuilla', 'vacuna'),
                        ('dna', 'ADN', 'genetica'), ('atom', 'Átomo', 'fisica'), ('telescope', 'Telescopio', 'astronomia'), ('first aid', 'Botiquín', 'primeros auxilios'),
                        ('tooth', 'Diente', 'dentista'), ('planet', 'Planeta', 'espacio'), ('magnet', 'Imán', 'fisica')],
}


def pedir(url, binario=False):
    for intento in range(3):
        try:
            with urllib.request.urlopen(urllib.request.Request(url, headers=UA), timeout=30) as r:
                d = r.read()
                return d if binario else d.decode('utf-8', 'replace')
        except Exception:
            time.sleep(1 + intento)
    return None


def main():
    salida = sys.argv[1]
    lineas = []
    visto = set()
    conv = G.Conversor(escala=4000, rel_defecto='000000', actual='000000')
    for cat, lista in TEMAS.items():
        for consulta, nombre, claves in lista:
            html = pedir('https://openclipart.org/search/?query=' + urllib.parse.quote(consulta))
            time.sleep(0.4)
            if not html:
                continue
            cands = re.findall(r'href="/detail/(\d+)/([a-z0-9-]+)"', html)
            tomados = 0
            for ident, slug in cands:
                if tomados >= 2 or ident in visto or VETADO.search(slug):
                    continue
                svg = pedir('https://openclipart.org/download/%s/%s.svg' % (ident, slug), True)
                time.sleep(0.3)
                if not svg or len(svg) > 70000:
                    continue
                try:
                    W, H, rutas = conv.leer(svg)
                except Exception as e:  # noqa: BLE001
                    continue
                if not rutas or len(rutas) > 120 or conv.n_pts > 4000:
                    continue
                visto.add(ident)
                tomados += 1
                lineas.append('%s|%s|%s|%s|%s|%s|%s' % (ident, slug, cat, nombre, claves + ' ' + consulta + ' ' + slug.replace('-', ' '), hashlib.sha256(svg).hexdigest(), len(rutas)))
                print(cat, consulta, ident, slug, len(svg), len(rutas), flush=True)
    with open(salida, 'w', encoding='utf-8') as f:
        f.write('# id|slug|categoria|nombre|palabras clave|sha256 del SVG|trazados   (D538; Openclipart, CC0; lo escribe tools/galeria_clipart_elegir.py)\n')
        f.write('\n'.join(lineas) + '\n')
    print(len(lineas), 'ilustraciones')


if __name__ == '__main__':
    import urllib.parse  # noqa: E402
    main()
