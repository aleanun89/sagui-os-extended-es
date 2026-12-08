#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H610 (D613) - frecuencia en el HP EliteBook 745 G3 (AMD familia 15h modelo 60h, Carrizo).

En el anfitrión (las fórmulas y la decisión, compiladas con -DSAGUI_HOST):
  - temperatura del registro del SMU (D0F0xBC_xD820_0CA4): CurTmp en octavos de grado y, con
    CurTmpTjSel = 11b, la escala desde -49 °C; el HTC (0xD8200C64) con su límite;
  - P-states de 15h (FID/DID), estados de boost delante en la tabla (CPB) y su desfase;
  - APERF/MPERF: la frecuencia efectiva con boost, también con los contadores dando la vuelta;
  - límite máximo por modelo: 82 °C en 15h 60h-6Fh, 79 °C en el resto; el usuario solo baja;
  - decisión con y sin temperatura (sin ella, no más que la BIOS; con el límite de 82 °C);
  - política automática (a demanda con batería y sin cargador) y «a demanda» rápida: sube en
    el primer periodo con carga y baja un estado tras 10 periodos tranquilos (1 s a 100 ms).
En QEMU (driver simulado, --smp con cuatro CPU; sin KVM y con KVM, que aquí no cambia nada
porque el simulado no toca el hardware):
  - el log dice el boost, la frecuencia efectiva y el límite; la política de serie es la
    automática y sin batería elige rendimiento;
  - «frecuencia» enseña «automática», la frecuencia efectiva (por CPU, también en «-c») y el límite;
  - la batería que aparece después del driver (como la que encuentra uACPI) hace reevaluar la
    automática y lo dice el log, aunque la política no cambie (con cargador);
  - con la batería simulada de «energia» y sin cargador pasa a «a demanda» cada 100 ms y las
    CPU ociosas bajan; con el cargador, rendimiento otra vez;
  - una política explícita apaga la automática y «frecuencia automatica» la vuelve a poner;
  - el límite de la simulada sigue en 79 °C (82 solo en el Carrizo de verdad).
"""
import os
import re
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, imagem_de_teste, RAIZ, SAIDA  # noqa: E402

N = 4

HARNESS = r"""
#include <stdio.h>
#include "frequencia_pol.h"
#include "sensores_conv.h"
#define V(rot, x) printf("%s=%lld\n", rot, (long long)(x))
static fpol_t p;
static void passo(const char *rot, int ok, int t, unsigned uso) {
    int a = fpol_decidir(&p, ok, t, uso);
    printf("%s=%d,%d\n", rot, a, p.limitada);
}
int main(void) {
    /* Temperatura del SMU del Carrizo. */
    V("t70", sconv_amd_f15m60(560u << 21));                          /* 560 / 8 = 70 °C */
    V("t70_tjsel", sconv_amd_f15m60((560u << 21) | (3u << 16)));     /* -49 °C: 21 °C */
    V("t70_tjsel1", sconv_amd_f15m60((560u << 21) | (1u << 16)));    /* solo 11b desplaza */
    V("t0", sconv_amd_f15m60(0));
    V("htc", sconv_amd_htc_limite(1u | (52u << 16)));                /* 52 + 26 = 78 °C */
    V("htc_off", sconv_amd_htc_limite(52u << 16));
    /* P-states de 15h: 100 MHz * (FID + 16) / 2^DID. */
    V("pb0", sconv_amd_pstate_khz(0x15, (1ull << 63) | 14));         /* 3000 MHz */
    V("p0", sconv_amd_pstate_khz(0x15, (1ull << 63) | 0));           /* 1600 MHz */
    V("p2", sconv_amd_pstate_khz(0x15, (1ull << 63) | 8 | (1u << 6)));/* 2400 / 2 = 1200 MHz */
    /* Boost: el 745 G3 declara 6 estados (3 de boost) con PstateMaxVal = 2. */
    V("boost", sconv_amd_estados_boost(0x15, 1u << 9, 6, 2));
    V("boost_sin_cpb", sconv_amd_estados_boost(0x15, 0, 6, 2));
    V("boost_igual", sconv_amd_estados_boost(0x15, 1u << 9, 3, 2));
    V("boost_zen", sconv_amd_estados_boost(0x17, 1u << 9, 6, 2));
    /* APERF/MPERF con el TSC a 1597 MHz. */
    V("real_boost", sconv_freq_real_khz(1597000, 1878000000ull, 1000000000ull));  /* x1,878 = 2999 MHz */
    V("real_p2", sconv_freq_real_khz(1597000, 751000ull, 1000000ull));            /* 1199 MHz */
    V("real_grande", sconv_freq_real_khz(1597000, 0x30000000000ull, 0x20000000000ull));  /* x1,5 sin desbordar */
    {   /* los contadores dan la vuelta: la resta en 64 bits sigue valiendo */
        unsigned long long a0 = 0xFFFFFFFFFFFFF000ull, a1 = 0x100000ull;            /* dA = 0x101000 */
        unsigned long long m0 = 0xFFFFFFFFFFFFF000ull, m1 = m0 + 0x80000ull;     /* dM = 0x80000 */
        V("real_vuelta", sconv_freq_real_khz(1600000, a1 - a0, m1 - m0));   /* x2,0078 = 3212,5 MHz */
    }
    V("real_dm0", sconv_freq_real_khz(1597000, 5, 0));
    /* Límite máximo por modelo. */
    V("max_carrizo", fpol_limite_maximo_cpu(1, 0x15, 0x60));
    V("max_6f", fpol_limite_maximo_cpu(1, 0x15, 0x6F));
    V("max_stoney", fpol_limite_maximo_cpu(1, 0x15, 0x70));
    V("max_kaveri", fpol_limite_maximo_cpu(1, 0x15, 0x30));
    V("max_zen", fpol_limite_maximo_cpu(1, 0x17, 0x60));
    V("max_intel", fpol_limite_maximo_cpu(0, 0x15, 0x60));
    /* Carrizo: 3 estados, la BIOS en P0 (como el 745 G3). */
    fpol_iniciar(&p, 3, 0);
    V("lim_serie", p.limite_mc);
    fpol_definir_maximo(&p, fpol_limite_maximo_cpu(1, 0x15, 0x60));
    V("lim_carrizo", p.limite_mc);
    V("sube_82001", fpol_mudar_limite(&p, 82001));
    V("baja_75", fpol_mudar_limite(&p, 75000));
    V("vuelve_82", fpol_mudar_limite(&p, 82000));
    V("lim_final", p.limite_mc);
    passo("c81", 1, 81900, 0);
    passo("c82", 1, 82000, 0);
    passo("c76", 1, 76000, 0);
    passo("c75", 1, 74900, 0);
    passo("c_nd", 0, 0, 0);           /* sin lectura: la BIOS (P0) */
    /* Un máximo absurdo se queda en 79 °C. */
    { fpol_t q; fpol_iniciar(&q, 3, 2); fpol_definir_maximo(&q, 90000); V("max_absurdo", q.limite_max_mc);
      V("q_80", fpol_mudar_limite(&q, 80000)); }
    /* Sin temperatura y la BIOS en P2 (otra CPU del dominio en el 745 G3): no pasa de P2. */
    fpol_iniciar(&p, 3, 2);
    passo("nd_bios2", 0, 0, 0);
    p.forcado = 1;
    passo("nd_forzado", 0, 0, 0);
    p.forcado = 0;
    /* Automática. */
    V("auto_bat", fpol_politica_automatica(1, 0));
    V("auto_cargador", fpol_politica_automatica(1, 1));
    V("auto_sin_bat", fpol_politica_automatica(0, 0));
    /* A demanda rápida: 10 periodos tranquilos por escalón. */
    fpol_iniciar(&p, 3, 2);
    p.politica = FPOL_DEMANDA;
    p.desce_periodos = 10;
    passo("d_carga", 1, 50000, 70);   /* sube en el primer periodo */
    for (int i = 0; i < 9; i++) fpol_decidir(&p, 1, 50000, 10);
    passo("d_9", 1, 50000, 10);       /* el décimo: un estado */
    for (int i = 0; i < 9; i++) fpol_decidir(&p, 1, 50000, 10);
    passo("d_19", 1, 50000, 10);
    passo("d_carga2", 1, 50000, 95);  /* con carga, otra vez arriba de golpe */
    /* Sin poner desce_periodos (cero), los 4 de siempre. */
    fpol_iniciar(&p, 3, 2);
    p.politica = FPOL_DEMANDA;
    V("desce_serie", p.desce_periodos);
    return 0;
}
"""

ESPERADO = {
    "t70": "70000", "t70_tjsel": "21000", "t70_tjsel1": "70000", "t0": "0", "htc": "78000", "htc_off": "0",
    "pb0": "3000000", "p0": "1600000", "p2": "1200000",
    "boost": "3", "boost_sin_cpb": "0", "boost_igual": "0", "boost_zen": "0",
    "real_boost": "2999166", "real_p2": "1199347", "real_grande": "2395500", "real_vuelta": "3212500", "real_dm0": "0",
    "max_carrizo": "82000", "max_6f": "82000", "max_stoney": "79000", "max_kaveri": "79000", "max_zen": "79000",
    "max_intel": "79000",
    "lim_serie": "79000", "lim_carrizo": "82000", "sube_82001": "0", "baja_75": "1", "vuelve_82": "1", "lim_final": "82000",
    "c81": "0,0", "c82": "2,1", "c76": "2,1", "c75": "0,0", "c_nd": "0,0",
    "max_absurdo": "79000", "q_80": "0",
    "nd_bios2": "2,0", "nd_forzado": "0,0",
    "auto_bat": "2", "auto_cargador": "0", "auto_sin_bat": "0",
    "d_carga": "0,0", "d_9": "1,0", "d_19": "2,0", "d_carga2": "0,0", "desce_serie": "4",
}


def logica_no_anfitriao():
    d = tempfile.mkdtemp(dir=SAIDA, prefix="h610-")
    c, exe = os.path.join(d, "harness.c"), os.path.join(d, "harness")
    with open(c, "w") as f:
        f.write(HARNESS)
    r = subprocess.run(["gcc", "-O2", "-Wall", "-Wextra", "-DSAGUI_HOST", "-I", os.path.join(RAIZ, "kernel", "inc"), "-o",
                        exe, c, os.path.join(RAIZ, "kernel", "lib", "frequencia_pol.c"),
                        os.path.join(RAIZ, "kernel", "lib", "sensores_conv.c")], capture_output=True, text=True)
    verificar(r.returncode == 0 and "warning" not in r.stderr, f"compila en el anfitrión {r.stderr[:400]}")
    saida = subprocess.run([exe], capture_output=True, text=True, check=True).stdout
    obtido = dict(l.split("=", 1) for l in saida.strip().splitlines())
    erros = [f"{k}: {obtido.get(k)} != {v}" for k, v in ESPERADO.items() if obtido.get(k) != v]
    verificar(not erros, f"SMU, P-states, boost, APERF/MPERF, límite por modelo, automática y a demanda "
                         f"({len(ESPERADO)} valores) {erros}")


def estado(m):
    out = m.comando("frecuencia", 30)
    g = re.search(r"frecuencia: estado (\d+) mec (\d+) pol (\d+) atual (-?\d+)", out)
    h = re.search(r"frecuencia: auto (\d+) bateria (\d+) real (\d+) boost (\d+) cpb (\d+) limite_max (-?\d+) fonte (\d+) "
                  r"periodo (\d+)", out)
    cpus = {int(x.group(1)): int(x.group(2)) for x in re.finditer(r"frecuencia: cpu (\d+) atual (-?\d+)", out)}
    return g, h, cpus, out


def esperar(m, cond, tempo, rotulo):
    fim = time.time() + tempo
    ult = None
    while time.time() < fim:
        ult = estado(m)
        if cond(*ult):
            verificar(True, rotulo)
            return ult
        time.sleep(0.5)
    verificar(False, f"{rotulo}: {ult[3][-900:] if ult else ''}")


def em_qemu():
    img = imagem_de_teste("", ["--vesa", "--console", "--frecuencia-simulada", "--smp"])
    with Maquina("h610", "ide", imagem=img, nucleos=N) as m:
        m.esperar_serial("sagui:/$", 180)
        time.sleep(1)
        s = m.serial()
        verificar("[FREQ] boost: no; frecuencia efectiva: simulada; limite de temperatura 79 C" in s,
                  "el log dice boost, frecuencia efectiva y límite (79 °C en la simulada)")
        verificar("[FREQ] politica automatica: rendimiento (sin bateria)" in s,
                  "de serie, automática: sin batería elige rendimiento")
        g, h, cpus, out = esperar(m, lambda g, h, c, o: g and h and c and all(v == 0 for v in c.values()), 30,
                                  "automática sin batería: las cuatro CPU en P0")
        verificar(h.group(1) == "1" and h.group(2) == "0" and h.group(8) == "250" and h.group(6) == "79000",
                  "INFO_FREQUENCIA: automática, sin batería, periodo 250 ms, máximo 79 °C")
        verificar("política rendimiento (automática: sin batería)" in out, "frecuencia: «automática: sin batería»")
        verificar("Frec. efectiva:    2100 MHz (APERF/MPERF, simulada)" in out, "frecuencia: la frecuencia efectiva")
        verificar(re.search(r"CPU 2 \(núcleo 2\): P0 2100 MHz \(efectiva 2100 MHz\)", out), "frecuencia: la efectiva por CPU")
        verificar(re.search(r"^Límite de temp\.:\s+79 °C \(ahora", out, re.M), "frecuencia: 79 °C sin texto de máximo")

        verificar(re.search(r"frecuencia: cpu 3 real 2100000 rapido 0 difere 0", out), "registro: efectiva por CPU")
        out = m.comando("frecuencia -c -n 1", 20)
        verificar(re.search(r"efectiva 2100 MHz", out) and re.search(r"CPU3 P0 \(2100\)", out),
                  "frecuencia -c: la efectiva total y por CPU")

        # La batería aparece después (uACPI la encuentra tras el driver): con cargador sigue en rendimiento,
        # pero la automática se reevalúa y lo dice.
        out = m.comando("energia bateria 50 enchufada", 30)
        esperar(m, lambda g, h, c, o: h and h.group(2) == "2" and g.group(3) == "0", 20,
                "aparece la batería con cargador: rendimiento, «con cargador»")
        verificar("[FREQ] politica automatica: rendimiento (con cargador)" in m.serial(),
                  "la automática se reevalúa al aparecer la batería y lo dice el log")

        # Batería simulada sin cargador: a demanda cada 100 ms; las ociosas bajan, la cargada sigue.
        for k, u in ((0, 90), (1, 5), (2, 5), (3, 5)):
            m.comando(f"frecuencia --simular-uso-cpu {k} {u}", 20)
        out = m.comando("energia bateria 50", 30)
        verificar("bateria: hecho" in out, f"energia: batería simulada sin cargador {out[-300:]}")
        t0 = time.time()
        g, h, cpus, out = esperar(m, lambda g, h, c, o: h and h.group(2) == "1" and c.get(1) == 2 and c.get(3) == 2
                                  and c.get(0) == 0, 30, "con batería: a demanda, las CPU ociosas bajan a P2 y la 0 sigue en P0")
        verificar(g.group(3) == "2" and h.group(8) == "100", "a demanda cada 100 ms")
        verificar("[FREQ] politica automatica: a demanda (con bateria, sin cargador)" in m.serial(), "el log lo dice")
        verificar("(automática: con batería, sin cargador)" in out, "frecuencia: «automática: con batería»")
        verificar(time.time() - t0 < 20, f"baja en poco tiempo ({time.time() - t0:.1f} s)")
        # Carga en la CPU 1: sube de golpe.
        m.comando("frecuencia --simular-uso-cpu 1 95", 20)
        esperar(m, lambda g, h, c, o: c.get(1) == 0 and c.get(3) == 2, 10, "con carga, la CPU 1 sube a P0 enseguida")

        out = m.comando("energia bateria 50 enchufada", 30)
        esperar(m, lambda g, h, c, o: h and h.group(2) == "2" and g.group(3) == "0" and all(v == 0 for v in c.values()), 30,
                "con cargador: rendimiento, todas en P0")

        # Política explícita y vuelta a la automática.
        m.comando("energia bateria 50", 30)
        m.comando("frecuencia ahorro", 20)
        g, h, cpus, out = esperar(m, lambda g, h, c, o: h and h.group(1) == "0" and g.group(3) == "1"
                                  and all(v == 2 for v in c.values()), 20, "ahorro explícito apaga la automática")
        verificar("política ahorro (AMD" in out or "política ahorro (simulado" in out, "frecuencia: ahorro, sin «automática»")
        m.comando("frecuencia automatica", 20)
        esperar(m, lambda g, h, c, o: h and h.group(1) == "1" and g.group(3) == "2", 20,
                "«frecuencia automatica»: vuelve, y con batería es a demanda")
        out = m.comando("frecuencia --limite 80", 20)
        verificar("no puede pasar de 79" in out, "la simulada no pasa de 79 °C")
        m.comando("energia bateria real", 30)
        esperar(m, lambda g, h, c, o: h and h.group(2) == "0" and g.group(3) == "0", 20, "batería real (ninguna): rendimiento")


if __name__ == "__main__":
    logica_no_anfitriao()
    em_qemu()
    print("H610 OK")
