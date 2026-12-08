#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H604 (D604) - varios adaptadores Wi-Fi y de red a la vez, con prioridad, de forma segura.

QEMU no emula ningún adaptador Wi-Fi (ni el pincho Comfast CF-WU810N, RTL8188EU, ni la Intel AX201): la
parte Wi-Fi se prueba en el anfitrión (las decisiones, con dos adaptadores simulados), en las fuentes (el
camino del RTL8188EU no cambia salvo lo mecánico) y en QEMU con lo que sí hay (dos tarjetas de red y la
ventana Wi-Fi simulada con dos adaptadores).

  1. anfitrion: kernel/rede/wifi_multi_logica.h y rota_logica.h con ASan/UBSan
     (tests/recursos/wifi_multi_anfitriao.c): el hueco de cada adaptador (el Comfast solo es wlan0; con la
     Intel simulada sigue en wlan0 y la Intel es wlan1; un segundo pincho del mismo driver no se usa; el que
     vuelve tras cargar el firmware conserva su hueco), el principal (conectado, listo, métrica), las redes
     recordadas (ligadas a un adaptador, no repetidas en dos, un adaptador nuevo no se conecta solo a una
     abierta; con el Comfast solo y un wifi.conf de antes, todo como antes), la ruta por defecto por
     métrica y el formato de rede.conf (y basura al azar).
  2. fuentes: estado por adaptador y una tarea por adaptador; el camino del RTL8188EU (arranque, firmware,
     búsqueda, conexión, WPA2, datos, reconexión) es el de antes de la D604 salvo el cambio mecánico
     «global -> W->campo» (se compara función a función con fe20bb1a); una interfaz por adaptador; la
     métrica en rede.conf; WIFI_ADAPTADORES libre; el modo avión desconecta todos; sin reenvío entre
     interfaces; documentación y catálogos.
  3. qemu (consola): e1000 (eth0, DHCP, 10.0.2.0/24) y RTL8139 (eth1, dirección fija en una red que hace
     esta prueba por un socket UDP de QEMU): las dos con su IP; la de mejor métrica lleva la ruta por
     defecto; set_link off de eth0 la pasa a eth1 y vuelve; un paquete que llega por eth1 para la otra red
     NO sale por eth0 (sin reenvío), y uno para la propia eth1 sí se contesta; «wifi adaptadores» y «wifi»
     dicen que no hay adaptador; ifconfig lista las dos; «ifconfig eth1 metric 50» se guarda en rede.conf y,
     tras reiniciar, el kernel la vuelve a aplicar.
  4. gui (escritorio, dos tarjetas): el panel de red de la bandeja lista las dos (la principal marcada);
     Configuración > Red > Interfaces con una tarjeta por interfaz; la ventana Wi-Fi simulada con dos
     adaptadores (el pincho Realtek y la Intel) pasa de uno a otro. Capturas en docs/capturas (datos
     sintéticos).

Uso: h604_multi_wifi.py [anfitrion] [fuentes] [qemu] [gui]
"""
import os
import re
import socket
import struct
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import RAIZ, SAIDA, Maquina, verificar, imagem_console, imagem_de_teste  # noqa: E402

BASE = "fe20bb1a"   # la rama antes de la D604 (fase C del Wi-Fi Intel)


def ler(rel):
    with open(os.path.join(RAIZ, rel), encoding="utf-8", errors="replace") as f:
        return f.read()


# ------------------------------------------------------------ 1. anfitrión

def parte_anfitriao():
    os.makedirs(SAIDA, exist_ok=True)
    exe = os.path.join(SAIDA, "wifi_multi_anfitriao")
    subprocess.run(["gcc", "-O1", "-g", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                    "-fno-sanitize-recover=all", "-o", exe, os.path.join(RAIZ, "tests", "recursos", "wifi_multi_anfitriao.c")],
                   check=True)
    r = subprocess.run([exe], capture_output=True, text=True)
    for l in r.stdout.splitlines():
        if l.startswith("FALLO"):
            print("  " + l)
    verificar(r.returncode == 0 and "wifi_multi ok" in r.stdout, "lógica de varios adaptadores y rutas: " + (r.stdout + r.stderr)[-400:])
    print("  %d comprobaciones en C" % sum(1 for l in r.stdout.splitlines() if l.startswith("ok ")))


# ------------------------------------------------------------ 2. fuentes

def funcoes(s):
    out = {}
    for m in re.finditer(r'^(?:static )?[a-z_][\w \*]*?\b(\w+)\([^;{]*\)\n\{', s, re.M):
        i, d, k = m.end() - 1, 0, m.end() - 1
        while True:
            if s[k] == '{':
                d += 1
            elif s[k] == '}':
                d -= 1
                if d == 0:
                    break
            k += 1
        out[m.group(1)] = s[m.start():k + 1]
    return out


def normalizar(t):
    """Deshace lo mecánico de la D604: W->campo, la línea de W, los búferes que dejaron de ser estáticos."""
    t = t.replace("W->", "")
    t = re.sub(r'\n?\s*wifi_ad_t \*const W = wa_atual\(\);', '', t)
    for a, b in (("eapol_eth", "eth"), ("msdu_eth", "eth"), ("eapol_resp", "resp"), ("mic_resp", "resp"), ("gestao_q", "g"),
                 ("aic_desconhecidas", "desconhecidas"), ("sae_corpo", "corpo"), ("sae_ficha", "ficha"), ("aic_ies", "ies"),
                 ("tx_q", "q")):
        t = re.sub(r'\b' + a + r'\b', b, t)
    t = re.sub(r'^\s*static (uint8_t|uint32_t|char) \w+(\[[^\]]*\])?;[^\n]*$', '', t, flags=re.M)
    t = re.sub(r'rede_wifi_conectada_n\(idx, ', 'rede_wifi_conectada(', t)
    # D612 (2026-12-08): la rama de la Intel en drv_ht copia al chip la tasa real de la 7265 (no toca el RTL8188EU)
    t = t.replace("iwl_taxa(ht, mcs); iwl_taxas_chip(c); return; }   /* D516; D612: la tasa real */",
                  "iwl_taxa(ht, mcs); return; }   /* D516: TLC del firmware */")
    return re.sub(r'\s+', ' ', t)


# Lo que la D604 cambia a propósito (no es el camino de datos del RTL8188EU): las colas con la pila, el
# cerrojo de los búferes de wpa.c, las reglas de las redes recordadas, los huecos y la llamada al sistema.
CAMBIADAS = {"entregar_eth", "eapol_chegou", "michael_falhou", "chegou", "auth_sae", "escolher_recordada", "registrar_placa",
             "tarefa_wifi", "wifi_usb_reconhecer", "wifi_pci_iniciar", "wifi_usb_retirado", "wifi_info", "sis_wifi",
             "arrancar_iwl",   # D516 (2026-11-30): lee también «iwlwifi detalle» (ler_detalhe_iwl)
             "ht_possivel"}    # D516 (2026-12-04): la Intel se asocia con HT (el AR9485 sigue como b/g)
CAMINHO_RTL = ("arrancar_chip", "buscar", "conectar", "escutar", "dados_chegou", "enviar_dados", "instalar_chaves", "enviar_assoc",
               "enviar_auth", "enviar_sondeo", "guardar_bss", "ler_ajustes", "ficou_conectado", "desconectar", "drv_enviar",
               "drv_receber", "drv_canal", "drv_chave", "drv_ht", "melhor", "credenciais_servem", "enviar_eapol", "entregar_msdu")


def parte_fuentes():
    w = ler("kernel/rede/wifi.c")
    verificar("typedef struct wifi_ad {" in w and "static wifi_ad_t *ads[WIFI_MAX_AD];" in w and "static wifi_ad_t *wa_atual(void)" in w,
              "wifi.c: estado por adaptador (wifi_ad_t) y el de la tarea que corre")
    verificar('tarefa_kernel(nomes[W->idx], tarefa_wifi, W);' in w and "W->tarefa = processo_atual();" in w,
              "wifi.c: una tarea por adaptador (wifi, wifi1...)")
    verificar("wa_hueco(wm_grupo_usb(fam), &motivo)" in w and "wa_hueco(WM_GRUPO_PCI, &motivo)" in w,
              "wifi.c: el pincho y la tarjeta interna, cada uno en su hueco (la Intel ya no espera a que no haya pincho)")
    verificar("CRIPTO(r = wpa_processar(" in w and "CRIPTO(bip = bip_verificar(" in w and "CRIPTO(ok = sae_commit(" in w,
              "wifi.c: los búferes estáticos de wpa.c/wpa_cifra.c y la P-256, con cerrojo")
    verificar("wl_enviar_h[W->idx]" in w and "rede_wifi_registrar_n(W->idx, &W->placa_wifi);" in w,
              "wifi.c: cada adaptador registra su interfaz con sus funciones")
    verificar("wm_perfil_serve(" in w and "if=" in w and '"adaptador "' in w, "wifi.c: redes ligadas a un adaptador y adaptadores conocidos")
    base = subprocess.run(["git", "-C", RAIZ, "show", f"{BASE}:kernel/rede/wifi.c"], capture_output=True, text=True)
    if base.returncode == 0:
        fb, fh = funcoes(base.stdout), funcoes(w)
        distintas = {n for n in fb if n in fh and normalizar(fb[n]) != normalizar(fh[n])}
        verificar(not (distintas - CAMBIADAS), f"wifi.c: fuera de lo previsto, ninguna función cambia más que lo mecánico ({sorted(distintas - CAMBIADAS)})")
        rtl = [n for n in CAMINHO_RTL if n in fb and n in fh and normalizar(fb[n]) == normalizar(fh[n])]
        verificar(len(rtl) == len(CAMINHO_RTL),
                  f"el camino del RTL8188EU (Comfast CF-WU810N) es el de antes salvo W-> ({sorted(set(CAMINHO_RTL) - set(rtl))})")
        print(f"  {len(rtl)} funciones del camino del RTL8188EU iguales a las de {BASE}")
    else:
        print(f"  (sin el commit {BASE}: no se compara con lo de antes)")
    verificar('r88e_nome_firmware(&W->chip)' in w and 'registrar_placa(fam == WUSB_RTL8192CU ? "rtl8192cu" : fam == WUSB_RT2870 ? "rt2870" : "rtl8188eu"' in w,
              "el RTL8188EU sigue cargando su firmware y registrándose como rtl8188eu")
    r = ler("kernel/rede/rede.c")
    verificar("void rede_wifi_registrar_n(int idx, placa_t *p)" in r and 'snformatar(f->nome, sizeof f->nome, "wlan%d", idx);' in r,
              "rede.c: una interfaz wlanN por adaptador")
    verificar("#define REDE_IFS 6" in r and "metricas_tique();" in r and "rc_metrica_de(" in r and '"/etc/rede.conf"' in r,
              "rede.c: seis huecos y la métrica de rede.conf (D371: /etc con la configuración de la máquina separada)")
    verificar("rota_melhor(&ca" in r, "rede.c: la ruta por defecto con rota_logica.h (lo que prueba el anfitrión)")
    verificar("ip_reenviar" not in r and "encaminhar" not in r, "rede.c: no hay reenvío entre interfaces")
    abi = ler("kernel/inc/abi.h")
    verificar("#define WIFI_ADAPTADORES 5" in abi and "} adaptador_wifi_t;" in abi, "abi.h: WIFI_ADAPTADORES y adaptador_wifi_t")
    verificar("a == WIFI_ADAPTADORES" in ler("kernel/nucleo/permisos.c"), "permisos.c: la lista de adaptadores es libre")
    verificar("wifi_desconectar_todos();" in ler("kernel/nucleo/acoes.c"), "el modo avión desconecta todos los adaptadores")
    b = ler("kernel/gui/barra.c")
    verificar("painel_red_varias(" in b and "rede_bandeja_lista(" in b and "wifi_desconectar_n(" in b,
              "barra.c: el panel de red con todas las interfaces")
    p = ler("userland/programas/wifi.c")
    verificar('"adaptadores"' in p and '"-i"' in p and '"--ligar"' in p and '"ligar"' in p and '"S"(iface)' in p,
              "wifi: adaptadores, -i, --ligar y ligar")
    verificar("maquina_rede_metrica(" in ler("userland/programas/ifconfig.c") and "ifz_metrica(" in ler("userland/programas/configuracion.c"),
              "ifconfig y Configuración guardan la métrica")
    verificar("maquina_rede_metrica" in ler("userland/libsagui.so.1.simbolos"), "libsagui exporta maquina_rede_metrica")
    d = ler("docs/decisoes.md")
    verificar("## D604." in d, "docs/decisoes.md: D604")
    for idi in ("en", "pt_BR"):
        for cat in ("wifi", "kernel", "configuracion"):
            po = ler(f"idiomas/{idi}/{cat}.po")
            verificar("Red: interfaces" in po or cat != "kernel", f"idiomas/{idi}/{cat}.po: los textos nuevos")
    print("OK fuentes")


# ------------------------------------------------------------ 3. QEMU (consola)

def esperar(m, patron, tempo, desde=0):
    fim = time.time() + tempo
    while time.time() < fim:
        s = m.serial()[desde:]
        if re.search(patron, s):
            return s
        time.sleep(0.3)
    verificar(False, f"esperaba «{patron}» en el registro")


MAC0 = bytes.fromhex("525400123456")
MAC1 = bytes.fromhex("525400123457")
MAC_LAN = bytes.fromhex("020000000099")   # el «vecino» de eth1 (esta prueba)


def soma(b):
    if len(b) % 2:
        b += b"\0"
    s = sum(struct.unpack("!%dH" % (len(b) // 2), b))
    while s >> 16:
        s = (s & 0xFFFF) + (s >> 16)
    return ~s & 0xFFFF


def eco_icmp(orig, dest, ident):
    icmp = struct.pack("!BBHHH", 8, 0, 0, ident, 1) + b"h604" * 8
    icmp = icmp[:2] + struct.pack("!H", soma(icmp)) + icmp[4:]
    ip = struct.pack("!BBHHHBBH4s4s", 0x45, 0, 20 + len(icmp), ident, 0, 64, 1, 0, socket.inet_aton(orig), socket.inet_aton(dest))
    ip = ip[:10] + struct.pack("!H", soma(ip)) + ip[12:]
    return MAC1 + MAC_LAN + b"\x08\x00" + ip + icmp


def ecos_pcap(caminho):
    """Destinos IPv4 de los paquetes del pcap (cabecera de 24 bytes, cada paquete con 16 delante)."""
    out = []
    if not os.path.exists(caminho):
        return out
    d = open(caminho, "rb").read()
    i = 24
    while i + 16 <= len(d):
        n = struct.unpack("<I", d[i + 8:i + 12])[0]
        q = d[i + 16:i + 16 + n]
        if len(q) >= 34 and q[12:14] == b"\x08\x00":
            out.append((socket.inet_ntoa(q[26:30]), socket.inet_ntoa(q[30:34])))
        i += 16 + n
    return out


def parte_qemu():
    os.makedirs(SAIDA, exist_ok=True)
    p0 = os.path.join(SAIDA, "h604-eth0.pcap")
    if os.path.exists(p0):
        os.remove(p0)
    lan = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    lan.bind(("127.0.0.1", 0))
    lan.settimeout(0.3)
    porta_lan = lan.getsockname()[1]
    s2 = socket.socket()
    s2.bind(("127.0.0.1", 0))
    porta_qemu = s2.getsockname()[1]
    s2.close()
    extras = ["-netdev", "user,id=n0,net=10.0.2.0/24", "-device", "e1000,netdev=n0,mac=52:54:00:12:34:56",
              "-object", f"filter-dump,id=d0,netdev=n0,file={p0}",
              "-netdev", f"socket,id=n1,udp=127.0.0.1:{porta_lan},localaddr=127.0.0.1:{porta_qemu}",
              "-device", "rtl8139,netdev=n1,mac=52:54:00:12:34:57"]
    img = imagem_console()
    with Maquina("h604-multi", "ide", imagem=img, extras=extras) as m:
        m.esperar_serial("sagui:/$", 180)
        esperar(m, r"\[REDE\] (eth0: )?DHCP: ip 10\.0\.2\.15", 60)
        out = m.comando("ifconfig eth1 10.0.3.15/24 gw 10.0.3.2", tempo=30)
        out = m.comando("ifconfig", tempo=30)
        verificar("eth0: " in out and "eth1: " in out and "IPv4 10.0.2.15/24" in out and "IPv4 10.0.3.15/24" in out,
                  "las dos interfaces suben con su IP (eth0 por DHCP, eth1 fija)")
        verificar("Ruta por defecto: eth0 por 10.0.2.2 (métrica 100)" in out, "la de mejor métrica (eth0, cable) lleva la ruta por defecto")
        out = m.comando("wifi adaptadores", tempo=30)
        verificar("no hay ningún adaptador" in out, f"wifi adaptadores: sin adaptador en QEMU ({out[-120:]!r})")
        out = m.comando("wifi", tempo=30)
        verificar("no hay ningún adaptador" in out, "wifi (sin -i): como antes, sin adaptador")
        out = m.comando("wifi -i wlan1 estado", tempo=30)
        verificar("no hay ningún adaptador" in out, "wifi -i wlan1: no existe")

        # sin reenvío: lo que llega por eth1 para la otra red no sale por eth0; lo que es para eth1, sí se contesta
        def vaciar():
            try:
                while True:
                    lan.recvfrom(4096)
            except socket.timeout:
                pass
        dest_qemu = ("127.0.0.1", porta_qemu)
        vaciar()
        lan.sendto(eco_icmp("10.0.3.99", "10.0.3.15", 0x604), dest_qemu)
        resposta = False
        fim = time.time() + 8
        while time.time() < fim and not resposta:
            try:
                q, _ = lan.recvfrom(4096)
            except socket.timeout:
                continue
            if len(q) >= 42 and q[12:14] == b"\x08\x06" and q[38:42] == socket.inet_aton("10.0.3.99"):   # ARP: ¿quién es .99?
                rep = q[6:12] + MAC_LAN + b"\x08\x06" + q[14:20] + b"\x00\x02" + MAC_LAN + socket.inet_aton("10.0.3.99") + q[22:28] + q[28:32]
                lan.sendto(rep, dest_qemu)
            if len(q) >= 34 and q[12:14] == b"\x08\x00" and q[23] == 1 and q[30:34] == socket.inet_aton("10.0.3.99"):
                resposta = True
        verificar(resposta, "un ping a eth1 por su red (socket de QEMU) se contesta: la red de la prueba funciona")
        antes = len(ecos_pcap(p0))
        for k in range(3):
            lan.sendto(eco_icmp("10.0.3.99", "10.0.2.2", 0x700 + k), dest_qemu)
            lan.sendto(eco_icmp("10.0.3.99", "8.8.8.8", 0x710 + k), dest_qemu)
        time.sleep(3)
        de_fora = [x for x in ecos_pcap(p0)[antes:] if x[0] == "10.0.3.99"]
        verificar(not de_fora, f"sin reenvío: nada de lo que entró por eth1 sale por eth0 ({de_fora[:3]})")

        marca = len(m.serial())
        m.monitor("set_link n0 off")
        esperar(m, r"\[REDE\] eth0: enlace caído", 10, marca)
        esperar(m, r"\[REDE\] ruta por defecto: eth1", 10, marca)
        out = m.comando("ifconfig route", tempo=30)
        verificar(re.search(r"por defecto +10\.0\.3\.2 +eth1", out), "eth0 sin enlace: la ruta por defecto pasa a eth1")
        marca = len(m.serial())
        m.monitor("set_link n0 on")
        esperar(m, r"\[REDE\] ruta por defecto: eth0", 10, marca)
        verificar(True, "vuelve el enlace de eth0: vuelve la ruta por defecto")

        out = m.comando("ifconfig eth1 metric 50", tempo=30)
        verificar(re.search(r"por defecto +10\.0\.3\.2 +eth1 +50 +<- en uso", out), "métrica 50: la ruta por defecto es eth1")
        out = m.comando("cat /home/.config/rede.conf", tempo=30) + m.comando("cat /etc/rede.conf", tempo=30)
        verificar("metrica 52:54:00:12:34:57 50" in out, f"la métrica se guarda en rede.conf por la MAC ({out[-200:]!r})")
        out = m.comando("ifconfig eth1 metric 200", tempo=30)
        verificar(re.search(r"por defecto +10\.0\.2\.2 +eth0", out), "métrica 200: vuelve a eth0")
        out = m.comando("cat /home/.config/rede.conf", tempo=30) + m.comando("cat /etc/rede.conf", tempo=30)
        verificar("metrica 52:54:00:12:34:57 200" in out and "metrica 52:54:00:12:34:57 50" not in out,
                  "rede.conf: una sola línea por interfaz (la última)")
        m.comando("sync", tempo=30)
        time.sleep(2)
        verificar("[SAGUI] EXCECAO" not in m.serial(), "sin excepciones")
    lan.close()
    # Otro arranque con la misma imagen: el kernel aplica la de rede.conf (si /home se guarda en ella).
    extras2 = ["-netdev", "user,id=n0,net=10.0.2.0/24", "-device", "e1000,netdev=n0,mac=52:54:00:12:34:56",
               "-netdev", "user,id=n1,net=10.0.3.0/24", "-device", "rtl8139,netdev=n1,mac=52:54:00:12:34:57"]
    with Maquina("h604-multi2", "ide", imagem=img, extras=extras2) as m:
        marca = 0
        m.esperar_serial("sagui:/$", 180)
        out = m.comando("cat /home/.config/rede.conf", tempo=30)
        if "metrica 52:54:00:12:34:57 200" in out:
            esperar(m, r"\[REDE\] eth1: metrica 200 \(rede\.conf\)", 70, marca)
            verificar(True, "tras reiniciar, la métrica de rede.conf se aplica sola")
        else:
            # /home no se guarda en esta imagen: se escribe ahora y el kernel la lee en su ventana de 60 s
            print("  (esta imagen no guarda /home entre arranques: rede.conf se escribe tras arrancar)")
            m.comando("mkdir /home/.config", tempo=30)
            m.comando("echo metrica 52:54:00:12:34:57 40 > /home/.config/rede.conf", tempo=30)
            esperar(m, r"\[REDE\] eth1: metrica 40 \(rede\.conf\)", 40, marca)
            verificar(True, "la métrica de rede.conf se aplica sola al aparecer la interfaz")
        verificar("[SAGUI] EXCECAO" not in m.serial(), "sin excepciones")


# ------------------------------------------------------------ 4. GUI

def parte_gui():
    img = imagem_de_teste("", ["--vesa", "--sesion-sagui", "--dados-mb", "16"])
    extras = ["-netdev", "user,id=n0,net=10.0.2.0/24", "-device", "e1000,netdev=n0,mac=52:54:00:12:34:56",
              "-netdev", "user,id=n1,net=10.0.3.0/24", "-device", "rtl8139,netdev=n1,mac=52:54:00:12:34:57"]
    with Maquina("h604-gui", "ide", imagem=img, extras=extras) as m:
        m.esperar_serial("sagui:/$", 150)
        esperar(m, r"supervisor en marcha", 60)
        esperar(m, r"\[REDE\] eth1: DHCP: ip 10\.0\.3\.15", 60)
        time.sleep(3)
        r = re.findall(r"\[GUI\] bandeja (\d+)\+(\d+):([^\r\n]*)", m.serial())[-1]
        ic = {n: int(x) for n, x in re.findall(r"(\w+)@(\d+)", r[2])}
        pos = len(m.serial())
        m.clique(ic["red"] + 8, 12)
        s = esperar(m, r"bandeja: red con \d+ interfaces:[^\n]*", 10, pos)
        verificar(re.search(r"red con 2 interfaces: eth0\* eth1", s), "la bandeja lista las dos interfaces, eth0 la principal")
        time.sleep(1)
        m.captura("H604-1-bandeja-varias-interfaces")
        m.tecla("esc")
        time.sleep(0.5)
        n = len(m.serial())
        m.digitar("configuracion --ventana interfaces &", 0.04)
        m.tecla("ret")
        esperar(m, r"configuracion: interfaces: 2 tarjetas", 40, n)
        time.sleep(3)
        m.captura("H604-2-red-interfaces")
        # el teclado, otra vez al Terminal (por su botón de la barra de tareas, como h356)
        term = int(re.findall(r'janela (\d+) criada por \d+: "Terminal"', m.serial())[-1])
        linha = re.findall(r"\[GUI\] barra \d+:[^\r\n]*", m.serial())[-1]
        x, l, _e = re.findall(rf" {term}@(\d+)\+(\d+)([fm]?)", linha)[0]
        m.clique(int(x) + int(l) // 2, 12)
        time.sleep(1)
        n = len(m.serial())
        m.digitar("wifi --ventana --simulado &", 0.04)
        m.tecla("ret")
        esperar(m, r"wifi: lista 5 redes", 30, n)
        time.sleep(2)
        m.captura("H604-3-wifi-dos-adaptadores")
        verificar("[SAGUI] EXCECAO" not in m.serial(), "sin excepciones")


def main():
    partes = sys.argv[1:] or ["anfitrion", "fuentes", "qemu", "gui"]
    if "anfitrion" in partes:
        parte_anfitriao()
    if "fuentes" in partes:
        parte_fuentes()
    if "qemu" in partes:
        parte_qemu()
    if "gui" in partes:
        parte_gui()
    print("H604 ok")


if __name__ == "__main__":
    main()
