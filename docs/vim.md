# Vim en SaguiOS

**Vim 9.1.2148** en modo terminal: `/apps/bin/vim` (partición de aplicaciones, en el `PATH`), con su runtime en `/apps/vim`
(decisión D627). Es el editor de siempre: sin GUI, sin X, sin Python/Perl/Ruby/Lua, sin `:terminal`.

## Uso

    vim fichero          abre o crea; :w guarda, :q sale, :wq las dos, :q! sin guardar
    :!orden              ejecuta una orden (fork/exec) y vuelve a Vim
    :help                ayuda del runtime reducido (sin los capítulos de otros sistemas)
    vi fichero           lo mismo (es el mismo Vim; el modo compatible con vi solo con vi -C o :set compatible)
    vim -u NONE          sin vimrc (las teclas de función y el ratón no llegan: ver «Terminal»)

## Dónde está

| Qué | Dónde |
|---|---|
| Programa (2,1 MB) | `/apps/bin/vim`; `/apps/bin/vi` es un envoltorio de 29 KB que hace exec de `vim` con los mismos argumentos (mkimagem no admite enlaces simbólicos en /apps) |
| `$VIM`, vimrc de sistema | `/apps/vim`, `/apps/vim/vimrc` |
| `$VIMRUNTIME` (7,4 MB) | `/apps/vim/runtime`: `syntax` (C, C++, Python, sh, Markdown, Makefile, Lua, vim, diff...), `ftplugin`, `indent`, `colors`, `autoload/dist`, `plugin/matchparen`, `doc` |
| Licencia | `/apps/vim/LICENCIA-VIM.txt` |
| Fuentes | no van a git: `tools/vim_fuentes.sh` (SHA-256 fijado); `userland/terceros/vim/` es lo nuestro |

No va en la base (ramdisk): lo grande en la partición de aplicaciones (D194).

## Terminal

Vim usa sus **termcaps incorporados** (no hay terminfo ni curses). El `vimrc` de sistema:

- trata `screen`, `tmux`, `rxvt`... como `xterm-256color`, y a este le añade 256 colores, la pantalla alternativa (`?1049`) y el ratón SGR;
- enciende el **modo xterm del Terminal** (`CSI ? 7700 h`, D320) al empezar y lo apaga al salir, para recibir F-teclas y ratón; no lo
  hace si hay `SSH_CLIENT` (el sshd de SaguiOS ya trabaja a la xterm);
- pone `encoding=utf-8`, `termencoding=latin1`, `fileencodings=ucs-bom,utf-8,latin1`.

Lo que hace posible Vim está en la libc y el kernel y sirve a cualquier programa de pantalla completa (less, nano, mc...):

- **termios** (`libc/termios.c`): `tcsetattr` sin `ICANON` pone la terminal en modo bruto (cada tecla al instante, sin eco); con `ICANON`, modo línea.
- **Tamaño**: `ioctl(TIOCGWINSZ)` da el tamaño real de la terminal virtual (`SIS_TV_TAMANHO`; lo fijan el Terminal y el sshd); al cambiar,
  el kernel manda **SIGWINCH** al primer plano.
- **`write()`** escribe todo lo pedido (la terminal virtual devolvía escrituras parciales).
- `select()` y `poll()` sobre la entrada con plazo (ya existían).

## Codificación y acentos

Vim guarda en UTF-8; el Terminal solo dibuja Latin-1 (D027, D068): lo que no está en Latin-1 se ve como `?` (el fichero lo conserva).
Por ssh, el cliente y el sshd convierten UTF-8 y Latin-1 en el camino y Vim hace lo mismo con `termencoding`.

## Qué falta

Mensajes de Vim en español (haría falta gettext), `:terminal`, servidor de Vim (`--remote`), truecolor, detección del color de fondo del
terminal y cambio de tamaño de la ventana desde Vim.

## Pruebas

`python3 tests/h625_vim.py [pc] [saguios] [ssh]`: el binario y el runtime; en el Terminal de QEMU, `tvtam` (termios, TIOCGWINSZ, SIGWINCH al
arrastrar la esquina de la ventana) y una sesión de Vim (acentos, `:%s`, deshacer, buscar, ratón, `:!orden`, `:help`, `:w`, UTF-8 del fichero,
color); y por ssh con tmux (también el redimensionado). Captura: `docs/capturas/H625-1-vim-sintaxis.png`.
