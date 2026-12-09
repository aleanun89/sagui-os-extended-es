#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H636 (D640) - gpu3d v3 en la APU Carrizo: búferes de vértices residentes y transformación por la GPU.

QEMU no emula ninguna Radeon GCN: se prueba la lógica en el PC (lo de QEMU, que nada cambia sin la
tarjeta, es h634 std).

  fuentes  sin QEMU: los límites de lo que la GPU puede leer (cada array hasta donde la capa comprobó,
           solo los índices del dibujo, las subidas dentro de su hueco), la espera con plazo antes de
           tocar un búfer que un dibujo puede estar leyendo, la caché de instrucciones invalidada al
           montar una variante del VS, la vuelta al rasterizador de v1/v2, v3 solo con la escena del
           arranque superada (y después decide la autoprueba v3 de la capa), las banderas del fichero
           de ajustes y los documentos;
  unidad   en el PC: tests/gcn_3d_unidad.c: las 24 variantes del VS se montan; las escenas v3
           (perspectiva con recorte, índices, tira, abanico, descarte, matriz de textura, las dos
           nieblas, color constante, en bytes y en float) dibujadas por el VS de v3 con la GPU de
           software y por g3d_v3_cpu + vértices v2 dan la misma imagen; los límites de los paquetes.

Uso: h636_gcn_v3.py [fuentes] [unidad]
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import verificar, SAIDA, FalhaTeste  # noqa: E402
import h634_gcn_3d as h634  # noqa: E402

DIR = os.path.join(SAIDA, "h636")


def fuentes():
    drv = h634.sem_comentarios(h634.ler("kernel/dispositivos/gpu3d_gcn.c"))
    l3 = h634.sem_comentarios(h634.ler("kernel/dispositivos/gcn_3d.c"))
    # Lo que llega del programa: subidas dentro del hueco, con la GPU parada si puede estar leyéndolo.
    vb = h634.trecho(drv, "static int gcn_vbuf(", "\n}\n")
    verificar("vaga < 0 || vaga >= GPU3D_VBUFS" in vb and "desloc > vbm.tam[vaga] || n > vbm.tam[vaga] - desloc" in vb,
              "vbuf: el hueco y el trozo subido, dentro de lo reservado")
    verificar(vb.index("if (v3_pend && terminar(GPU3D_PRAZO_MS) != G3D_OK) return G3D_FALHA;") < vb.index("escrever_b("),
              "vbuf: antes de escribir, lo mandado termina (con plazo)")
    verificar("g3d_vbmonte_iniciar(&vbm, t - VBM_GUARDA)" in vb and "g3d_buffer_criar(&arena_g, &b_vbm, G3D_BUF_VERTICES" in vb,
              "vbuf: el montón, en la memoria del 3D y con guarda al final")
    # Lo que la GPU puede leer en un dibujo.
    at = h634.trecho(drv, "static bool atrib3(", "\n}\n")
    verificar("a->vaga >= GPU3D_VBUFS || !vbm.tam[a->vaga] || a->passo < 4 || (a->passo & 3)" in at and "if (des + precisa > vbm.tam[a->vaga]) return false;" in at and
              "(uint32_t)precisa, a->passo" in at, "cada array: dentro de su hueco, y NUM_RECORDS = hasta el último vértice del dibujo")
    d3 = h634.trecho(drv, "static int gcn_desenhar3(", "\n}\n")
    verificar("fim > vbm.tam[g->indices] || fim > d->bytes_indices" in d3 and "gcn3d_desenho3(&lt, at, const3_mc, g->modo, g->n, idx_mc, g->n)" in d3,
              "los índices: dentro de lo subido, y la GPU no lee más que los del dibujo")
    verificar("(t->flags & G3D3_LUZ)" in d3 and "t->neb_modo != G3D_NEB_LINEAR" in d3 and "estado2_de(d->e, &e, &tex, &samp) != G3D_OK" in d3,
              "lo que no sabe (luces, niebla exponencial, estado que no cabe): G3D_NAO, lo hace SaguiGL")
    verificar(d3.index("por_estado(&e, tex, samp, GCN3D_VS_V3 + var)") < d3.index("if (!const3_valido || memcmp(t, &t3_posto, sizeof *t))"),
              "las constantes se miran después del estado (que puede esperar a la GPU y vaciar el búfer de paso)")
    verificar("terminar(GPU3D_PRAZO_MS)" in d3 and "falhou(" in d3, "dibujo v3: esperas con plazo; si el anillo no admite la entrega, se apaga")
    te = h634.trecho(drv, "static int terminar(", "\n}\n")
    verificar("const3_valido = false;" in te and "v3_pend = false;" in te, "al vaciar el búfer de paso, las constantes dejan de valer")
    d3l = h634.trecho(l3, "bool gcn3d_desenho3(", "\n}\n")
    verificar("at[i].bytes < gcn3d_fmt_bytes(at[i].fmt)" in d3l and "(at[i].passo & 3u)" in d3l and "gcn3d_vdesc(d + 12, const_mc, GCN3D_V3_CONST_BYTES, 16, GCN3D_FMT_FLOAT4)" in d3l,
              "gcn3d_desenho3: descriptores con su tope; las constantes, 256 bytes")
    pm = h634.sem_comentarios(h634.ler("kernel/dispositivos/gcn_pm4.c"))
    # D642: la comprobación vive en gcn_pm4_desenhar_idx_t (índices de 16 o 32 bits); la de 16 la llama
    verificar("if (!n || n > max || (mc & (de32 ? 3u : 1u)) || (mc >> 40)" in h634.trecho(pm, "bool gcn_pm4_desenhar_idx_t(", "\n}\n") and
              "return gcn_pm4_desenhar_idx_t(b, mc, max, n, false)" in pm, "DRAW_INDEX_2: nunca más índices que el máximo")
    # La caché de instrucciones: las variantes del VS van por sh_por (que marca sh_sujo).
    pe = h634.trecho(drv, "static int por_estado(", "\n}\n")
    verificar("gcn3d_vs3(w3, GCN3D_SOMBRA_DW, vs - GCN3D_VS_V3)" in pe and "sh_por(vs, w3, n)" in pe and
              pe.index("sh_por(vs, w3, n)") < pe.index("if (sh_sujo) { gcn3d_invalidar_sombras(&lt); sh_sujo = false; }"),
              "una variante nueva del VS: SH_ICACHE invalidada antes de usarla")
    verificar("if (vs < GCN3D_VS_V3 && modo_v3) { gcn3d_v3_sair(&lt, &alvo); modo_v3 = false; }" in pe, "tras v3, v1 y v2 reponen su rasterizador")
    verificar("GCN3D_V3_SAIR_DW" in drv.split("#define RESERVA_DW")[1].split("\n")[0], "la reserva del lote cuenta la vuelta de v3")
    # Se anuncia solo con la escena del arranque; lo demás lo decide la autoprueba v3 de la capa.
    cp = h634.trecho(drv, "static void gcn_capacidades(", "\n}\n")
    verificar(cp.index("if (!cena_bem) return;") < cp.index("c->bits3 =") and "if (!(dep & DEP_SEM_V3))" in cp, "bits3: solo con la escena superada y sin la bandera 1")
    capa = h634.ler("kernel/gui/gpu3d.c")
    verificar("if (bits3_driver && !autoprova3())" in capa and "capas.bits3 = 0;" in capa, "la capa pone v3 a prueba contra la CPU antes de anunciarlo")
    verificar("r == DEP_REG / 4u" in h634.trecho(drv, "static bool aj_proibido(", "\n}\n"), "las banderas (28ffc) no se escriben como registro")
    verificar(re.search(r"gcn_vbuf, gcn_desenhar3,\s*&gcn_v4,\s*\};", drv), "el driver tiene vbuf y desenhar3 (y v4 desde la D642: h638)")
    for f in ("kernel/dispositivos/gpu3d_gcn.c", "kernel/dispositivos/gcn_3d.c"):
        t = h634.sem_comentarios(h634.ler(f))
        verificar(not re.search(r"\b(dormir|cpu_espera|tarefa_dormir|relogio_esperar|hlt)\b", t) and not re.search(r"\b(float|double)\b", t),
                  f"{f}: ni duerme ni usa coma flotante")
    # El recorte y el descarte los hace el hardware.
    ra = h634.trecho(l3, "bool gcn3d_v3_raster(", "\n}\n")
    verificar("gcn_pm4_reg(b, 0xA204u, 1u << 24)" in ra and "gcn_pm4_regs(b, 0xA10Fu, vp, 6)" in ra and "gcn_pm4_reg(b, 0xA205u" in ra,
              "v3: PA_CL_CLIP_CNTL con el recorte en Z, PA_CL_VPORT_* de la TRANSF y PA_SU_SC_MODE_CNTL")
    verificar("gcn_pm4_reg(b, 0xA00Du, br) && gcn_pm4_reg(b, 0xA082u, br) && gcn_pm4_reg(b, 0xA091u, br)" in l3 and "0xA094" not in ra and "0xA00D" not in ra,
              "v3 no toca los recortes: siguen al tamaño del destino")
    dec = h634.ler("docs/decisoes.md")
    verificar("## D640." in dec and "D640" in h634.ler("docs/gpu3d.md") and "D640" in h634.ler("docs/gpus.md"), "docs: D640 en decisoes.md, gpu3d.md y gpus.md")


def unidad():
    codigo, s = h634.correr_unidad(DIR)
    print("   ", "\n    ".join(x for x in s.splitlines() if x.startswith("FALLO ") or x.startswith("v3") or "todo bien" in x))
    verificar(codigo == 0 and "): todo bien (0 fallos)" in s, "la lógica del 3D con la GPU de software")
    lin = [x for x in s.splitlines() if x.startswith("v3 ")]
    verificar(len(lin) >= 12, f"las escenas v3 se dibujan ({len(lin)})")
    peor = max(int(re.search(r"(\d+) distintos", x).group(1)) for x in lin)
    verificar(peor <= 128 * 96 * 3 // 100, f"la GPU de software y la CPU dan la misma imagen en las escenas v3 (la peor: {peor} píxeles distintos)")
    variantes = {re.search(r"variante ([0-9a-f]{2})", x).group(1) for x in lin}
    verificar(len(variantes) >= 6, f"se ejecutan varias variantes del VS ({', '.join(sorted(variantes))})")


def main():
    pasos = sys.argv[1:] or ["fuentes", "unidad"]
    for p in pasos:
        print(f"== H636 {p}")
        {"fuentes": fuentes, "unidad": unidad}[p]()
    print("H636 OK")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except FalhaTeste as e:
        print("FALHOU:", e)
        sys.exit(1)
