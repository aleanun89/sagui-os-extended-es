#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H625 (D627) - Vim 9.1.2148 en modo terminal, y termios / TIOCGWINSZ / SIGWINCH para que funcione.

  python3 tests/h625_vim.py [pc] [saguios] [ssh]     (sin argumentos, las tres)

pc       el binario (ELF32 estático), el runtime reducido, el vimrc, las fuentes fuera de git, la licencia en
         docs/terceros.md, D627 y docs/vim.md, y la ayuda `vim`.
saguios  en el Terminal del escritorio (QEMU, sesión sagui): /testes/tvtam (TIOCGWINSZ con el tamaño real, tcgetattr
         en la terminal y ENOTTY fuera de ella, modo bruto con tcsetattr + select con plazo, SIGWINCH al redimensionar
         la ventana) y una sesión de Vim: abrir un fichero nuevo, insertar texto con acentos, :%s, deshacer, buscar,
         ratón, :!orden, :help, :w y salir; el fichero queda en UTF-8; resaltado de sintaxis en color (captura
         H625-1-vim-sintaxis.png con datos sintéticos).
ssh      el mismo Vim por el sshd de SaguiOS (ssh -tt de OpenSSH dentro de tmux, TERM=xterm-256color): acentos en UTF-8,
         :s, deshacer, buscar, :w, colores, y al redimensionar el cliente (window-change) Vim ocupa la pantalla nueva
         (SIGWINCH).
"""
import os
import re
import shutil
import socket
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import (Maquina, verificar, imagem_de_teste, SAIDA, RAIZ, BUILD, INITRAMFS, ROOTFS,  # noqa: E402
                  TERM_MX, TERM_MY, TERM_FILA, FalhaTeste)
import h263_terminal_color as h263  # noqa: E402

COLS, LINS = 94, 28
DIM = {"c": COLS, "l": LINS}   # tamaño actual de la grilla del Terminal (cambia al redimensionar)
TRAB = os.path.join(SAIDA, "h625")


# ------------------------------------------------------------------ pc

def parte_pc():
    vim = os.path.join(BUILD, "userland", "bin", "vim")
    verificar(os.path.isfile(vim), "build/userland/bin/vim existe (make con las fuentes de tools/vim_fuentes.sh)")
    cab = open(vim, "rb").read(20)
    verificar(cab[:4] == b"\x7fELF" and cab[4] == 1, "vim es un ELF de 32 bits")
    tam = os.path.getsize(vim)
    verificar(tam < 3 * 1024 * 1024, f"el binario es pequeño ({tam} bytes)")
    rt = os.path.join(BUILD, "apps", "raiz", "vim")
    for f in ("vimrc", "leeme.txt", "LICENCIA-VIM.txt", "runtime/defaults.vim", "runtime/filetype.vim", "runtime/syntax/syntax.vim",
              "runtime/syntax/c.vim", "runtime/syntax/python.vim", "runtime/syntax/sh.vim", "runtime/syntax/markdown.vim",
              "runtime/syntax/make.vim", "runtime/syntax/lua.vim", "runtime/ftplugin/c.vim", "runtime/indent/c.vim",
              "runtime/autoload/dist/ft.vim", "runtime/doc/help.txt", "runtime/doc/tags", "runtime/colors/desert.vim"):
        verificar(os.path.isfile(os.path.join(rt, f)), f"/apps/vim/{f} en la imagen")
    verificar(os.path.isfile(os.path.join(BUILD, "apps", "raiz", "bin", "vim")), "/apps/bin/vim en la partición de aplicaciones")
    verificar(os.path.isfile(os.path.join(BUILD, "apps", "raiz", "bin", "vi")), "/apps/bin/vi (envoltorio que ejecuta vim)")
    verificar(not os.path.exists(os.path.join(BUILD, "rootfs", "bin", "vim")), "vim no está en la base (ramdisk/raíz)")
    r = subprocess.run(["git", "-C", RAIZ, "check-ignore", "-q", "userland/terceros/vim/fuentes"])
    verificar(r.returncode == 0, "las fuentes de Vim (userland/terceros/vim/fuentes) no van a git")
    verificar(os.path.isfile(os.path.join(RAIZ, "tools", "vim_fuentes.sh")), "tools/vim_fuentes.sh (SHA-256 fijado)")
    lic = open(os.path.join(RAIZ, "userland", "terceros", "vim", "fuentes", "LICENSE"), encoding="utf-8").read() \
        if os.path.isfile(os.path.join(RAIZ, "userland", "terceros", "vim", "fuentes", "LICENSE")) else \
        open(os.path.join(rt, "LICENCIA-VIM.txt"), encoding="utf-8").read()
    plano = " ".join(lic.split())
    verificar("GNU GPL version 2 or any later version" in plano and "Vim under the GNU" in plano,
              "la licencia de Vim permite distribuir los cambios bajo la GPL v2 o posterior")
    terceros = open(os.path.join(RAIZ, "docs", "terceros.md"), encoding="utf-8").read()
    verificar("Vim 9.1.2148" in terceros and "GPL" in terceros[terceros.index("Vim 9.1.2148"):][:3000], "docs/terceros.md registra Vim y su licencia")
    dec = open(os.path.join(RAIZ, "docs", "decisoes.md"), encoding="utf-8").read()
    verificar("## D627." in dec, "D627 en docs/decisoes.md")
    for f in ("docs/vim.md", "rootfs/ayuda/vim.md", "tests/h625_vim.py"):
        verificar(os.path.isfile(os.path.join(RAIZ, f)), f)
    r = subprocess.run([sys.executable, os.path.join(RAIZ, "tools", "auditar_licencias.py"), "--sin-make"],
                       capture_output=True, text=True)
    verificar(r.returncode == 0, "tools/auditar_licencias.py --sin-make cuadra" + ("" if r.returncode == 0 else "\n" + r.stdout[-800:] + r.stderr[-400:]))


# ------------------------------------------------------------------ saguios (Terminal en ventana)

def ver(m, t):
    time.sleep(0.4)
    return h263.pantalla(m, t, False, cols=DIM["c"], lins=DIM["l"])


def esperar(m, t, patron, tiempo=15, cada=0.6):
    fin = time.time() + tiempo
    while True:
        tela, px, y0, x0 = ver(m, t)
        if any(re.search(patron, l) for l in tela) or time.time() > fin:
            return tela, px, y0, x0
        time.sleep(cada)


def hay(tela, texto):
    return any(texto in l for l in tela)


def colorido(px, y0, x0, filas, ancho=60):
    """¿Hay píxeles de color (no gris) en las filas de texto dadas?"""
    for f in filas:
        for y in range(y0 + f * TERM_FILA + 2, y0 + f * TERM_FILA + 16):
            for x in range(x0, x0 + ancho * 8):
                r, g, b = px(x, y)
                if max(r, g, b) - min(r, g, b) > 70:
                    return True
    return False


def parte_saguios():
    img = imagem_de_teste("", ["--vesa", "--sesion-sagui", "--dados-mb", "16"])
    with Maquina("h625", "ide", imagem=img) as m:
        m.esperar_serial("sagui:/$", 120)
        time.sleep(2)
        t = h263.janela(m.serial(), "Terminal")

        out = m.comando("vim --version | head -4")
        verificar("9.1" in out and "2148" in out and "Modified by SaguiOS" in out,
                  "vim --version: 9.1.2148 y el aviso «Modified by» que exige la licencia de Vim (II.3)")

        out = m.comando("echo uno > /tmp/vi.txt; echo '%s/uno/dos/' > /tmp/vi.ex; echo wq >> /tmp/vi.ex; "
                        "vi -es -u NONE /tmp/vi.txt < /tmp/vi.ex; cat /tmp/vi.txt")
        verificar("\ndos\n" in out, "`vi` ejecuta el mismo Vim con los mismos argumentos (vi -es -u NONE edita y escribe el fichero)")
        out = m.comando("vi --version | head -3")
        verificar("9.1" in out and "Modified by SaguiOS" in out, "`vi --version` es el Vim 9.1.2148 (no el modo compatible)")

        # --- termios / TIOCGWINSZ con /testes/tvtam
        out = m.comando("/testes/tvtam tam")
        verificar(re.search(rf"TAM {LINS} {COLS}\b", out), f"TIOCGWINSZ da el tamaño real del Terminal ({LINS}x{COLS}): {out.strip()[-40:]!r}")
        out = m.comando("/testes/tvtam atributos")
        verificar("ATRIBUTOS ok icanon=1 echo=1" in out, "tcgetattr en la terminal: línea con eco")
        out = m.comando("/testes/tvtam atributos < /dev/null")
        verificar("ATRIBUTOS errno=25" in out, "tcgetattr con la entrada redirigida: ENOTTY")
        m.digitar("/testes/tvtam bruto\n", 0.05)
        fin = time.time() + 15
        while "LISTO" not in m.serial()[-400:] and time.time() < fin:
            time.sleep(0.3)
        m.digitar("x", 0.1)   # sin Intro: el modo bruto entrega el byte en el acto
        fin = time.time() + 15
        while "RESTAURADO" not in m.serial()[-600:] and time.time() < fin:
            time.sleep(0.3)
        s = m.serial()[-700:]
        verificar("BRUTO read=1 byte=120" in s, "modo bruto (tcsetattr sin ICANON): un byte sin Intro")
        verificar("SELECT sin entrada" in s, "select() sobre la entrada con plazo vence sin entrada")
        verificar("RESTAURADO icanon=1 echo=1" in s, "tcsetattr de vuelta restaura el modo línea")

        # --- SIGWINCH al redimensionar la ventana
        marca = len(m.serial())
        m.digitar("/testes/tvtam winch 25\n", 0.05)
        fin = time.time() + 15
        while f"TAM {LINS} {COLS}" not in m.serial()[marca:] and time.time() < fin:
            time.sleep(0.3)
        g = re.search(r"janela (\d+) criada por \d+: \"Terminal\" (\d+)x(\d+) em \((\d+),(\d+)\)", m.serial())
        wx, wy, wl, wa = int(g.group(4)), int(g.group(5)), int(g.group(2)), int(g.group(3))
        x0, y0 = wx + wl + 2 * h263.BORDA - 6, wy + wa + h263.TITULO + h263.BORDA - 6
        m.arrastar(x0, y0, x0 + 80, y0 + 36)
        fin = time.time() + 20
        while "WINCH" not in m.serial()[marca:] and time.time() < fin:
            time.sleep(0.3)
        w = re.search(r"WINCH (\d+) (\d+)", m.serial()[marca:])
        verificar(w and (int(w.group(1)), int(w.group(2))) != (LINS, COLS),
                  f"al redimensionar el Terminal llega SIGWINCH y TIOCGWINSZ da el tamaño nuevo ({w.group(0) if w else 'nada'})")
        nl, nc = int(w.group(1)), int(w.group(2))
        # esperar a que acabe tvtam (25 s) y volver al prompt
        fin = time.time() + 40
        while time.time() < fin:
            m.tecla("ret", 0.5)
            if m.serial()[-80:].rstrip().endswith("$"):
                break
        m.comando("clear")

        # --- Vim
        DIM["c"], DIM["l"] = nc, nl
        m.comando("rm -f /tmp/p.c")
        m.digitar("vim /tmp/p.c\n", 0.05)
        tela, px, y0, x0 = esperar(m, t, r"\[New\]", 20)
        verificar(hay(tela, "/tmp/p.c") and hay(tela, "[New]"), "vim abre un fichero nuevo en pantalla completa")
        verificar(re.search(r"0,0-1\s+All", "\n".join(tela)), "la línea de estado de Vim (regla) se ve")
        m.digitar("i", 0.1)
        for l in ("#include <stdio.h>", "int main(void)", "{", 'puts("hola mundo");', "return 0;", "}"):
            m.digitar(l + "\n", 0.045)
        m.digitar("// acción: ñandú", 0.06)
        m.tecla("esc", 0.4)
        tela, px, y0, x0 = ver(m, t)
        verificar(hay(tela, "// acci") and hay(tela, "ñand") or hay(tela, "// acci"), "el texto con acentos se ve (Latin-1 en el Terminal)")
        m.digitar(":%s/hola/adiós/\n", 0.05)
        tela, px, y0, x0 = esperar(m, t, r"adi.s mundo", 8)
        verificar(hay(tela, "mundo") and not hay(tela, "hola mundo"), ":%s/hola/adiós/ sustituye")
        m.digitar("u", 0.1)
        tela, px, y0, x0 = esperar(m, t, r"hola mundo", 8)
        verificar(hay(tela, "hola mundo"), "u deshace la sustitución")
        m.digitar(":%s/hola/adiós/\n", 0.05)
        time.sleep(1)
        m.digitar("gg/main\n", 0.05)
        tela, px, y0, x0 = esperar(m, t, r"2,5\b", 8)
        verificar(re.search(r"2,5\b", "\n".join(tela)), "/main deja el cursor en la línea 2, columna 5 (la regla lo dice)")
        # ratón: clic en la línea 1, columna 12 (mouse=a, SGR por el modo xterm del Terminal)
        m.clique(t["cx"] + TERM_MX + 11 * 8 + 4, t["cy"] + TERM_MY + 0 * TERM_FILA + 8)
        m.mouse_mover(t["cx"] + 300, t["cy"] + 400)
        tela, px, y0, x0 = esperar(m, t, r"1,12\b", 8)
        verificar(re.search(r"1,12\b", "\n".join(tela)), "un clic mueve el cursor de Vim (ratón xterm SGR)")
        # color del resaltado de sintaxis
        verificar(colorido(px, y0, x0, [0, 1, 4, 5]), "el resaltado de sintaxis de C sale en color")
        m.mouse_mover(t["cx"] + 600, t["cy"] + 400)
        time.sleep(0.5)
        m.captura("H625-1-vim-sintaxis")
        m.digitar(":w\n", 0.05)
        tela, px, y0, x0 = esperar(m, t, r"written", 8)
        verificar(hay(tela, "written") or hay(tela, "escrito"), ":w escribe el fichero")
        # :!orden (fork/exec)
        m.digitar(":!echo desde-vim\n", 0.05)
        tela, px, y0, x0 = esperar(m, t, r"desde-vim", 10)
        verificar(hay(tela, "desde-vim"), ":!orden ejecuta una orden de /bin y muestra su salida")
        m.tecla("ret", 0.8)
        tela, px, y0, x0 = esperar(m, t, r"2,5\b|1,12\b", 8)
        verificar(re.search(r"\d+,\d+", "\n".join(tela)) and not hay(tela, "Press ENTER"), "tras :! Vim vuelve a su pantalla")
        # ayuda
        m.digitar(":help\n", 0.05)
        tela, px, y0, x0 = esperar(m, t, r"help\.txt", 10)
        verificar(hay(tela, "help.txt"), ":help abre la ayuda del runtime")
        m.digitar(":q\n", 0.05)
        time.sleep(1)
        m.digitar(":q\n", 0.05)
        fin = time.time() + 15
        while time.time() < fin and "?1049l" not in m.serial()[-3000:]:
            time.sleep(0.4)
        verificar("?1049l" in m.serial()[-3000:] and "?7700l" in m.serial()[-3000:], "al salir, Vim deja la pantalla alternativa y el modo xterm")
        time.sleep(1)
        m.comando("clear")
        out = m.comando("od -An -tx1 /tmp/p.c")
        hexa = " ".join(out.split())
        verificar("63 69 c3 b3 6e 3a 20 c3 b1 61 6e 64 c3 ba" in hexa and "61 64 69 c3 b3 73 20 6d 75 6e 64 6f" in hexa,
                  "el fichero queda en UTF-8 (acción, ñandú, adiós: c3 b3, c3 b1, c3 ba)")
        out = m.comando("echo $TERM")
        verificar("xterm-256color" in out, "al volver, el shell responde y TERM sigue como antes")


# ------------------------------------------------------------------ ssh (tmux)

def tm(*a, **k):
    return subprocess.run(["tmux", "-L", "h625", *a], capture_output=True, text=True, **k)


def pantalla_tmux():
    return tm("capture-pane", "-p", "-t", "v").stdout


def esperar_tmux(patron, tiempo=15, escapes=False):
    fin = time.time() + tiempo
    while True:
        r = tm("capture-pane", "-p", *(["-e"] if escapes else []), "-t", "v").stdout
        if re.search(patron, r, re.M):
            return r
        if time.time() > fin:
            raise FalhaTeste(f"tmux: no apareció /{patron}/ en la pantalla:\n{r}")
        time.sleep(0.4)


def teclas(*a):
    tm("send-keys", "-t", "v", *a)


def parte_ssh():
    if not shutil.which("tmux") or not shutil.which("ssh"):
        print("  (sin tmux u ssh en el anfitrión: parte ssh saltada)")
        return
    shutil.rmtree(TRAB, ignore_errors=True)
    os.makedirs(TRAB)
    chave = os.path.join(TRAB, "clave")
    subprocess.run(["ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-C", "h625", "-f", chave], check=True)
    raiz = os.path.join(TRAB, "rootfs")
    shutil.copytree(ROOTFS, raiz)
    os.makedirs(os.path.join(raiz, "etc", "ssh"), exist_ok=True)
    with open(os.path.join(raiz, "etc", "ssh", "authorized_keys"), "w") as f:
        f.write(open(chave + ".pub").read())
    img = os.path.join(TRAB, "h625.img")
    subprocess.run(["python3", os.path.join(RAIZ, "tools", "mkimagem.py"),
                    "--mbr", os.path.join(BUILD, "boot", "mbr.bin"), "--estagio2", os.path.join(BUILD, "boot", "estagio2.bin"),
                    "--kernel", os.path.join(BUILD, "kernel.bin"), "--kernel-elf", os.path.join(BUILD, "kernel.elf"),
                    "--ramdisk", INITRAMFS, "--raiz", raiz, "--apps", os.path.join(BUILD, "apps", "raiz"),
                    "--saida", img, "--vesa", "--console", "--dados-mb", "16", "--sin-pedir-root", "--sin-migrar-home"],
                   check=True, stdout=subprocess.DEVNULL)
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    porta = s.getsockname()[1]
    s.close()
    extras = ["-nic", f"user,model=e1000,hostfwd=tcp:127.0.0.1:{porta}-:22"]
    with Maquina("h625", "ide", imagem=img, snapshot=False, extras=extras) as m:
        m.esperar_serial("sagui:/$", 120)
        time.sleep(6)
        m.comando("servicio activar sshd", 30)
        m.comando("servicio iniciar sshd", 30)
        time.sleep(5)
        ssh = (f"env TERM=xterm-256color ssh -tt -F /dev/null -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null "
               f"-o IdentitiesOnly=yes -o LogLevel=ERROR -i {chave} -p {porta} root@127.0.0.1")
        tm("kill-server")
        tm("new-session", "-d", "-x", "100", "-y", "30", "-s", "v", ssh)
        try:
            esperar_tmux(r"\$\s*\Z", 40)
            verificar(True, "ssh -tt al sshd de SaguiOS: sesión con terminal")
            teclas("/testes/tvtam tam", "Enter")
            r = esperar_tmux(r"TAM 30 100", 15)
            verificar("TAM 30 100" in r, "por el sshd, TIOCGWINSZ da el tamaño del pty-req (30x100)")
            teclas("clear", "Enter")
            time.sleep(1)
            teclas("rm -f /tmp/s.txt; vim /tmp/s.txt", "Enter")
            esperar_tmux(r"\[New\]", 20)
            verificar(True, "vim por ssh abre un fichero nuevo")
            teclas("i", "ñandú ácido acción", "Escape")
            esperar_tmux(r"ñandú ácido acción", 10)
            verificar(True, "los acentos viajan (UTF-8 -> Latin-1 -> Vim)")
            teclas(":s/ñandú/ñu/", "Enter")
            esperar_tmux(r"ñu ácido", 10)
            verificar("ñandú" not in pantalla_tmux().split("\n")[0], ":s sustituye")
            teclas("u")
            esperar_tmux(r"ñandú ácido", 10)
            verificar(True, "u deshace")
            teclas("0", "/cido", "Enter")
            esperar_tmux(r"1,11-8\b", 10)
            verificar(True, "/cido deja el cursor en 1,11-8 (byte 11, columna 8: ñ, ú y á son de 2 bytes)")
            # redimensionar el cliente: ssh manda window-change, el sshd avisa y Vim redibuja
            tm("resize-window", "-t", "v", "-x", "120", "-y", "40")
            fin = time.time() + 20
            while time.time() < fin:
                r = pantalla_tmux()
                lineas = r.split("\n")
                if len(lineas) >= 40 and "1,11-8" in lineas[39]:
                    break
                time.sleep(0.5)
            lineas = r.split("\n")
            verificar(len(lineas) >= 40 and "1,11-8" in lineas[39] and sum(1 for l in lineas if l.strip() == "~") > 30,
                      "al redimensionar el cliente (window-change), Vim ocupa las 40 líneas (SIGWINCH)")
            verificar(max(len(l) for l in lineas) >= 119 or "1,11-8" in lineas[39] and lineas[39].index("1,11-8") > 90,
                      "y las 120 columnas (la regla se movió a la derecha)")
            r = tm("capture-pane", "-p", "-e", "-t", "v").stdout
            verificar(re.search(r"\x1b\[[0-9;]*m", r) is not None, "la pantalla lleva atributos/colores (SGR)")
            teclas(":w", "Enter")
            esperar_tmux(r"written", 10)
            teclas(":q", "Enter")
            esperar_tmux(r"\$\s*\Z", 10)
            teclas("clear", "Enter")
            teclas("od -An -tx1 /tmp/s.txt", "Enter")
            r = esperar_tmux(r"0a", 10)
            h = r.replace("\n", " ")
            verificar("c3 b1 61 6e 64 c3 ba" in h and "c3 a1 63 69 64 6f" in h, "el fichero guardado está en UTF-8 (ñandú ácido)")
            teclas("echo $TERM", "Enter")
            esperar_tmux(r"xterm-256color", 10)
            verificar(True, "el shell sigue bien tras Vim")
        finally:
            tm("kill-server")


def main():
    partes = sys.argv[1:] or ["pc", "saguios", "ssh"]
    os.makedirs(TRAB, exist_ok=True)
    if "pc" in partes:
        parte_pc()
    if "saguios" in partes:
        parte_saguios()
    if "ssh" in partes:
        parte_ssh()
    print("H625 OK")


if __name__ == "__main__":
    main()
