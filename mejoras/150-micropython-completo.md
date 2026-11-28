# 150 - Completar el MicroPython de SaguiOS (lo que falta respecto a CPython)

- **Estado:** idea (a futuro)
- **Prioridad:** media
- **Alta:** 2026-11-28

## Problema / motivación

El MicroPython 1.24.1 de SaguiOS ya tiene mucho añadido:

- **Módulos en C propios:** `socket` completo, `ssl` sobre la libtls, `os`, `signal`, `hashlib`, `sqlite3`, `sagui` (ventanas, D083), ulab (D479), y los compiladores native y viper.
- **Biblioteca en Python (`rootfs/lib/python`):** `requests`, `urllib`, `subprocess`, `threading`, `selectors`, `asyncio`, Microdot y `bottle.py` (D478), `tkinter`, `collections`, `valkey`, `tablas`…
- **Decisiones:** D068, D069, D419, D477, D478 y D479.

Aun así, muchos scripts de CPython «puros» no arrancan. El caso que lo destapó (2026-11-28): **speedtest-cli** no funciona tal cual. Necesita `xml.dom.minidom`, `urllib.request`/`http.client` completos, `threading`, `datetime`, `argparse`, `gzip`… Por eso se portó a C. El mantenedor pidió anotar lo que falta.

## Propuesta (por tandas; de lo que más scripts desbloquea a lo que menos)

1. **Lenguaje y núcleo:**
   - `__setattr__`/`__delattr__` (`MICROPY_PY_DELATTR_SETATTR`; hoy se esquiva, ver D466);
   - `time.localtime`/`gmtime`/`mktime` (hoy desactivados);
   - `struct` completo, `enum`, `dataclasses` y `typing` (aunque sean de adorno), `functools`/`itertools` completos y `abc`.
2. **Texto y formatos:**
   - `datetime`, `calendar`, `string`, `textwrap`, `csv`;
   - `base64` y `uuid` sobre `binascii`, `configparser`, `html.parser`;
   - **`xml.etree.ElementTree`** y `xml.dom.minidom` (pequeños, en Python o con un analizador en C).
3. **Ficheros y sistema:**
   - `pathlib`, `shutil`, `glob`/`fnmatch`, `tempfile`;
   - **`zlib`/`gzip`** (`MICROPY_PY_DEFLATE` o la zlib del sistema, D521), `tarfile` y `zipfile`;
   - `logging`, **`argparse`**, `getopt`;
   - `platform` y `os.path` completos.
4. **Red:**
   - `http.client` y `urllib.request` compatibles con CPython (cabeceras, gzip, redirecciones, proxy);
   - `email` básico, `hmac`, `secrets`;
   - en `socket`, lo que falta según D419: IPv6, `AF_UNIX`, `socketpair`, `MSG_PEEK` y `gethostbyaddr`.
5. **Números:** `decimal`, `fractions`, `statistics`.
6. **Herramientas:**
   - `unittest` mínimo (para probar la propia biblioteca);
   - `pip`-like: instalar módulos de Python puro desde un `.whl`/`.tar.gz` sin compilar;
   - `pydoc`/`help()` con las docstrings.

Criterio de cada tanda: preferir **Python puro** en `rootfs/lib/python` (no toca el MicroPython, D034) y C en `*_sagui.c` solo
si hace falta velocidad o el sistema. Cada módulo, con una prueba en el anfitrión y dentro de SaguiOS.

## Historias de usuario

- **HU-150.1** Como usuario, quiero ejecutar scripts de Python de Internet (como speedtest-cli) sin reescribirlos.
- **HU-150.2** Como quien escribe herramientas, quiero `argparse`, `logging`, `pathlib`, `datetime` y `csv`, como en cualquier
  Python.
- **HU-150.3** Como quien trabaja con datos de la red, quiero XML, gzip y un `urllib.request` completo.
- **HU-150.4** Como mantenedor, quiero una lista de compatibilidad (qué módulos hay y qué falta) en `docs/`.

## Criterios de aceptación

- [ ] `speedtest-cli` original (Python) arranca y mide dentro de SaguiOS (prueba con el servidor falso de la prueba del `speedtest` en C).
- [ ] Una lista de 10-20 scripts populares de Python puro, con cuántos funcionan antes y después.
- [ ] Tabla de módulos (hay / parcial / falta) en `docs/`, y decisión en `docs/decisoes.md`.
- [ ] La memoria y el arranque del intérprete no empeoran (los módulos en Python se cargan solo al importarlos).

## Notas

- No tocar el árbol del MicroPython (D034): solo `mpconfigport.h`, los `*_sagui.c` y `rootfs/lib/python`.
- Reutilizar lo que ya existe en C (zlib de D521, analizadores de libsagui, libtls) en vez de duplicar.
- Relacionada: 146 (C++ más completo), D419 (módulos al estilo CPython).
