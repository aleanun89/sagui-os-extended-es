<!-- categoria: Juegos y aplicaciones; orden: 59; titulo: Navegadores -->
# Navegadores: Cipó y NetSurf

SaguiOS trae dos navegadores de páginas web. El principal es **Cipó**, y **NetSurf** es un segundo navegador.

## Cipó

**Inicio > Internet > Cipó**, o `cipo [dirección]` en el Terminal. Es el navegador propio de SaguiOS.

```sh
cipo https://ejemplo.org          # abre una dirección
cipo --hilos 4                    # hasta 4 descargas a la vez, solo esta vez
```

- Tiene paneles para **Marcadores**, **Historial**, **Descargas** y **General** (la página de inicio y las opciones).
- La página de inicio se elige en **General**: la página propia de Cipó, una página en blanco u otra dirección.
- En el Terminal, **Ctrl+clic** sobre un enlace `http://` lo abre en Cipó.
- Ejecuta JavaScript con QuickJS: lo que hace y lo que no hace está en la guía [Cipó y JavaScript](cipo-javascript.md).

## NetSurf

**Inicio > Internet > NetSurf (navegador)**. Es el navegador NetSurf, un programa aparte con su propio motor de páginas.

- Aparece en el menú solo en la versión de SaguiOS con software libre GPL: en las variantes sin GPL no está.
- Se abre también con `netsurf` en el Terminal.

## Otras guías

- [Correo](correo.md)
- [Escritorio remoto y VPN](remoto.md)
