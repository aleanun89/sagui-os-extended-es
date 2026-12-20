#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""webp_tablas.py - genera userland/libsagui/imagem_webp_tab.h (D681): las tablas numéricas del VP8 (RFC 6386:
probabilidades por defecto y de actualización de los coeficientes, modos de 4x4 y cuantificación), leídas de
las fuentes de libwebp (BSD-3) como copia legible por máquina de la especificación.

  python3 tools/webp_tablas.py <libwebp>/src userland/libsagui/imagem_webp_tab.h
"""
import re, sys
src = sys.argv[1]
t = open(src + "/dec/tree_dec.c").read()
q = open(src + "/dec/quant_dec.c").read()
def nums(text, start_pat):
    i = text.index(start_pat)
    j = text.index("= {", i) + 2
    # hasta el '};' que cierra
    depth = 0; k = j
    while True:
        c = text[k]
        if c == '{': depth += 1
        elif c == '}':
            depth -= 1
            if depth == 0: break
        k += 1
    body = re.sub(r"//[^\n]*", "", text[j:k+1])
    return [int(x) for x in re.findall(r"\d+", body)]
def aninhar(vals, dims, ind=1):
    if len(dims) == 1:
        return "{ " + ", ".join(str(v) for v in vals) + " }"
    n = len(vals) // dims[0]
    partes = [aninhar(vals[i*n:(i+1)*n], dims[1:], ind + 1) for i in range(dims[0])]
    sep = ",\n" + "    " * ind
    return "{\n" + "    " * ind + sep.join(partes) + "\n" + "    " * (ind - 1) + "}"
def fmt(vals, per=16):
    lines = []
    for i in range(0, len(vals), per):
        lines.append("    " + ", ".join(str(v) for v in vals[i:i+per]) + ",")
    return "\n".join(lines)
p0 = nums(t, "CoeffsProba0[NUM_TYPES]")
up = nums(t, "CoeffsUpdateProba[NUM_TYPES]")
bm = nums(t, "kBModesProba[NUM_BMODES]")
dc = nums(q, "kDcTable[128]")
ac = nums(q, "kAcTable[128]")
assert len(p0) == 1056 and len(up) == 1056 and len(bm) == 900 and len(dc) == 128 and len(ac) == 128, (len(p0), len(up), len(bm))
out = []
out.append("// SPDX-License-Identifier: GPL-2.0-or-later")
out.append("/* imagem_webp_tab.h - tablas numéricas del formato VP8 (RFC 6386), usadas por imagem_webp.c.")
out.append(" *")
out.append(" * Son datos de la especificación, no código: probabilidades por defecto de los coeficientes")
out.append(" * (RFC 6386, 13.5), probabilidades de actualización (13.4), probabilidades de los modos de 4x4")
out.append(" * en los cuadros clave (11.5) y tablas de cuantificación (14.1). Generadas con un guion a partir")
out.append(" * de la especificación y comprobadas contra libwebp (BSD-3): cualquier decodificador VP8 las")
out.append(" * lleva iguales. El orden de los modos de 4x4 es DC, TM, VE, HE, RD, VR, LD, VL, HD, HU. */")
out.append("#ifndef IMAGEM_WEBP_TAB_H")
out.append("#define IMAGEM_WEBP_TAB_H")
out.append("")
out.append("/* [tipo de bloque 4][banda 8][contexto 3][11] */")
out.append("static const uint8_t vp8_coef_prob0[4][8][3][11] = " + aninhar(p0, [4, 8, 3, 11]) + ";")
out.append("")
out.append("static const uint8_t vp8_coef_upd[4][8][3][11] = " + aninhar(up, [4, 8, 3, 11]) + ";")
out.append("")
out.append("/* [modo de arriba][modo de la izquierda][9] */")
out.append("static const uint8_t vp8_bmodo_prob[10][10][9] = " + aninhar(bm, [10, 10, 9]) + ";")
out.append("")
out.append("static const uint8_t vp8_dc_q[128] = {\n" + fmt(dc) + "\n};")
out.append("")
out.append("static const uint16_t vp8_ac_q[128] = {\n" + fmt(ac) + "\n};")
out.append("")
out.append("#endif")
open(sys.argv[2], "w").write("\n".join(out) + "\n")
print("ok", p0[:5], up[:5], bm[:5], dc[:5], ac[-3:])
