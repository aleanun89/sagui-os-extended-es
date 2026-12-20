<!-- categoria: Programación/Vim; orden: 10; titulo: Vim -->
# vim: el editor de texto para el terminal

**vim** (`/apps/bin/vim`) es Vim 9.1 de verdad: modos, expresiones regulares, deshacer en árbol, macros, ventanas y
pestañas, plegado, resaltado de sintaxis, ratón y ayuda con `:help`. Se abre en el Terminal del escritorio o por ssh.

    vim fichero            abre (o crea) un fichero
    vi fichero             lo mismo: `vi` ejecuta vim (no activa el modo compatible)
    vim +42 fichero        en la línea 42
    vim -d a b             compara dos ficheros
    vim -R fichero         solo lectura

## Lo imprescindible

    i  o  a                insertar (antes, en línea nueva, después); Esc vuelve al modo normal
    :w  :q  :wq  :q!       guardar, salir, guardar y salir, salir sin guardar
    u   Ctrl+R             deshacer, rehacer
    /texto  n  N           buscar, siguiente, anterior
    :%s/viejo/nuevo/g      sustituir en todo el fichero
    dd  yy  p              borrar línea, copiar línea, pegar
    :!orden                ejecuta una orden de /bin y vuelve
    :help                  la ayuda (Ctrl+] sigue un enlace, Ctrl+T vuelve)

## En SaguiOS

- Colores y sintaxis para C, C++, Python, sh, Markdown, Makefile, Lua y otros; ratón (clic y rueda) con `mouse=a`.
- Codificación: Vim trabaja en **UTF-8** y el Terminal es Latin-1; los acentos se ven y el fichero se guarda en UTF-8.
- Configuración de sistema: `/apps/vim/vimrc`; la tuya, en `~/.vimrc` (se lee después).
- No hay textos de Vim en español, ni `:terminal`, ni truecolor.
- Más: `/apps/vim/leeme.txt`.
