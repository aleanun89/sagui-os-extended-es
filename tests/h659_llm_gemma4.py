#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""H659 - IA local (D659): la arquitectura Gemma 4 (gemma4: E2B, embeddings por capa, K/V compartidas,
cabezas de 512 y 256, GEGLU con FFN por capa) en el motor `llm`, con matrices leídas del disco.

El modelo real (gemma-4-E2B-it-Q4_K_S.gguf, 3 GB, Apache-2.0) no va a git ni a input_share: la prueba usa
el sintético de tools/llm_modelo_prueba.py --arq gemma4 (misma forma, en pequeño) y, si está el real en
LLM_GEMMA4 (o ~/SO/modelos), lo compara además con llama.cpp.

En el PC:
  1. --info describe la arquitectura (bloques, ventana, K/V propias, embeddings por capa);
  2. las rutas C, SSE2, SSSE3 y AVX2 (las que tenga la CPU) y 1 o 4 hilos dan los mismos logits;
  3. con poco espacio de proceso (LLM_ESPACO_KB), el plan lleva matrices al disco y los logits no cambian;
  4. si está llama.cpp con gemma4 (LLM_LLAMACPP; tools/llm_comparar.py --compilar): la tokenización
     (BPE de Gemma 4 con tokens de byte) y los logits del sintético son los de llama.cpp; con el real,
     también (la respuesta, hasta el fin de turno);
  5. la plantilla de chat (sistema en su turno, sin herramientas, sin el pensamiento de las respuestas,
     dos respuestas seguidas en el mismo turno) es la esperada y, con el real y jinja2, la de su GGUF.
En SaguiOS (QEMU, 2 GB), con el sintético en un pendrive:
  6. --info y los tokens generados con semilla fija son los del PC, por la mejor ruta y la C."""
import hashlib
import json
import os
import re
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, criar_pendrive, pendrive_qemu, SAIDA, RAIZ, BUILD  # noqa: E402

sys.path.insert(0, os.path.join(RAIZ, "tools"))
import llm_comparar as LC  # noqa: E402

TRAB = os.path.join(SAIDA, "h659")
LLM_PC = os.path.join(BUILD, "host", "llm-pc")
REAL = os.environ.get("LLM_GEMMA4") or os.path.expanduser("~/SO/modelos/gemma-4-E2B-it-Q4_K_S.gguf")
PROMPT = "hola sagui que tal"
OPC = "--contexto 512 --temp 0.8 --semilla 7 -n 40 --mostrar-ids"
TEXTOS = ["¿Hola, sagui qué tal?  El niño 2025 ñandú \U0001F600",
          "<bos><|turn>user\nEscribe\n\n\ncódigo\tcon  tabs<turn|>\n<|turn>model\n",
          "SaguiOS es un sistema operativo libre para equipos antiguos. किताब 3.14159",
          "  espacios   al principio\n\n y\r\n al final  "]
PET = {"messages": [{"role": "system", "content": " Eres útil. "}, {"role": "user", "content": "Hola"},
                    {"role": "assistant", "content": "<|channel>thought\npienso<channel|>Buenas."},
                    {"role": "assistant", "content": "¿Qué tal?"},
                    {"role": "user", "content": " Y tú?\n"}]}
ESP = ("<bos><|turn>system\nEres útil.<turn|>\n<|turn>user\nHola<turn|>\n<|turn>model\nBuenas.¿Qué tal?<turn|>\n"
       "<|turn>user\nY tú?<turn|>\n<|turn>model\n")


def ver(cond, msg, detalhe=""):
    verificar(cond, msg + ("" if cond or not detalhe else "\n" + detalhe))


def gerados(texto):
    g = re.findall(r"GERADOS:([ 0-9]*)", texto)
    return g[-1].split() if g else None


def pc(*args, env=None):
    r = subprocess.run([LLM_PC] + list(args), capture_output=True, text=True, errors="replace",
                       env=dict(os.environ, **(env or {})))
    return r.stdout, r.stderr


def md5(c):
    with open(c, "rb") as f:
        return hashlib.md5(f.read()).hexdigest()


def jinja(gguf, pet):
    try:
        import jinja2
    except ImportError:
        return None
    import h412_ia_fase2 as h
    tpl = h.gguf_texto(gguf, "tokenizer.chat_template")
    env = jinja2.Environment(trim_blocks=True, lstrip_blocks=True, extensions=["jinja2.ext.loopcontrols"])
    env.filters["tojson"] = lambda x, **k: json.dumps(x, ensure_ascii=False)
    return env.from_string(tpl).render(messages=pet["messages"], bos_token="<bos>", add_generation_prompt=True)


def rotas(modelo):
    o, _ = pc("--info", "-m", modelo)
    melhor = re.findall(r"ruta de cálculo (\S+)", o)
    orden = ["c", "sse2", "ssse3", "avx2"]
    m = melhor[-1].lower() if melhor else "sse2"
    return orden[:orden.index(m) + 1] if m in orden else ["c", "sse2"]


def parte_pc():
    subprocess.run(["make", "-s", "llm-pc"], cwd=RAIZ, check=True, stdout=subprocess.DEVNULL)
    os.makedirs(TRAB, exist_ok=True)
    sint = os.path.join(TRAB, "gemma4.gguf")
    subprocess.run([sys.executable, os.path.join(RAIZ, "tools", "llm_modelo_prueba.py"), sint, "--arq", "gemma4"],
                   check=True, stdout=subprocess.DEVNULL)
    # 1. --info
    o, _ = pc("--info", "-m", sint)
    ver("gemma4, 8 bloques de atención (3 de atención completa con cabezas de 64 y 5 con ventana de 8 y cabezas de 32; "
        "6 con K/V propias); embeddings por capa de 32" in o and "Q5_K" in o and "BF16" in o and "fila a fila" in o,
        "llm --info describe el Gemma 4 sintético", o)
    # 2. rutas e hilos
    toks, _ = pc("-m", sint, "--contexto", "256", "--tokenizar", TEXTOS[1], "--especiales")
    ids = ",".join(toks.split("TOKENS:")[1].split())
    sumas = set()
    for r in rotas(sint):
        for h in ("1", "4"):
            d = os.path.join(TRAB, "g4-%s-%s.bin" % (r, h))
            pc("-m", sint, "--tokens", ids, "-n", "12", "--contexto", "512", "--ruta", r, "--hilos", h, "--volcar-logits", d)
            sumas.add(md5(d))
    ver(len(sumas) == 1, "gemma4: los mismos logits por todas las rutas con 1 y 4 hilos")
    # 3. matrices del disco
    d = os.path.join(TRAB, "g4-disco.bin")
    o, e = pc("-m", sint, "--tokens", ids, "-n", "12", "--contexto", "512", "--ruta", "c", "--volcar-logits", d,
              env={"LLM_ESPACO_KB": "7300"})
    oi, _ = pc("--info", "-m", sint, "--contexto", "512", env={"LLM_ESPACO_KB": "7300"})
    ver("y 6 matrices" in oi and "cabe;" in oi, "con poco espacio, el plan lee matrices del disco", oi)
    ver(os.path.exists(d) and md5(d) in sumas, "con matrices del disco, los mismos logits", o + e)
    esperado = {}
    for r in ("sse2", "c"):
        o, _ = pc("-m", sint, "-p", PROMPT, "--ruta", r, *OPC.split())
        esperado[r] = gerados(o)
        ver(esperado[r] and len(esperado[r]) >= 10, "gemma4: el motor del PC genera tokens (ruta %s)" % r, o)
    ver(esperado["sse2"] == esperado["c"], "gemma4: SSE2 y C generan lo mismo")
    # 4. llama.cpp
    tok_ref = os.path.join(LC.LLAMA, "build", "bin", "llama-tokenize")
    if os.path.exists(LC.REF) and os.path.exists(tok_ref):
        modelos = [sint] + ([REAL] if os.path.exists(REAL) else [])
        for c in modelos:
            for t in TEXTOS:
                meu = LC.tokenizar(c, t)
                r = subprocess.run([tok_ref, "-m", c, "-p", t, "--ids", "--no-bos", "--log-disable"],
                                   capture_output=True, text=True)
                ref = [int(x) for x in re.findall(r"\d+", r.stdout.strip().splitlines()[-1])] if r.stdout.strip() else None
                ver(meu == ref, "%s: la tokenización de %r es la de llama.cpp" % (os.path.basename(c), t[:30]),
                    "%s\n%s" % (meu, ref))
        verificar(LC.comparar(sint, LC.PLANTILLAS["gemma4"] % "hola sagui, ¿qué tal?", 24, False, ctx=512, tol_top1=1.0),
                  "gemma4 sintético: los logits y los tokens son los de llama.cpp")
        if os.path.exists(REAL):
            verificar(LC.comparar(REAL, LC.PLANTILLAS["gemma4"] % LC.PREGUNTA, 24, True),
                      "gemma4 real: la respuesta es la de llama.cpp (caché q8)")
        else:
            print("(no está %s: no se compara el modelo real)" % REAL)
    else:
        print("(sin llama.cpp en %s: no se compara con él; LLM_LLAMACPP=... tools/llm_comparar.py --compilar)" % LC.LLAMA)
    # 5. la plantilla
    p = os.path.join(TRAB, "pet_gemma4.json")
    with open(p, "w") as f:
        json.dump(PET, f)
    o, _ = pc("--familia", "gemma4", "--probar-plantilla", p)
    ver(o == ESP, "gemma4: la plantilla es la esperada", repr(o))
    if os.path.exists(REAL):
        ref = jinja(REAL, PET)
        if ref is not None:
            ver(o == ref, "gemma4: la plantilla es la de la jinja del GGUF real", "%r\n%r" % (o, ref))
    return sint, esperado


def parte_qemu(sint, esperado):
    with open(sint, "rb") as f:
        pen = criar_pendrive("h659-pen", mb=32, rotulo="LLM", arquivos={"gemma4.gguf": f.read()})
    extras = ["-device", "usb-ehci,id=ehci"] + pendrive_qemu(pen)
    with Maquina("h659", "ide", memoria="2G", extras=extras) as m:
        m.esperar_serial("sagui:/$", 180)
        time.sleep(1)
        out = m.comando("montar usb0")
        verificar("/usb" in out, "el pendrive está montado")
        out = m.comando("llm --info -m /usb/gemma4.gguf", 60)
        ver("gemma4, 8 bloques de atención" in out and "fila a fila" in out, "SaguiOS: llm --info describe el Gemma 4", out)
        out = m.comando("llm -m /usb/gemma4.gguf -p '%s' %s" % (PROMPT, OPC), 240)
        g = gerados(out)
        rota = re.findall(r"ruta (\S+)", out)
        print("PC:      %s" % " ".join(esperado["sse2"]))
        print("SaguiOS: %s" % " ".join(g or []))
        verificar(g == esperado["sse2"], "gemma4: los tokens en SaguiOS son los del PC (ruta %s)" % (rota[-1] if rota else "?"))
        out = m.comando("llm -m /usb/gemma4.gguf -p '%s' %s --ruta c" % (PROMPT, OPC), 240)
        verificar(gerados(out) == esperado["c"], "gemma4, ruta c: los mismos tokens que en el PC")
        m.comando("umount /usb")


def main():
    sint, esperado = parte_pc()
    if "--solo-pc" in sys.argv[1:]:
        print("H659 OK (solo el PC)")
        return
    parte_qemu(sint, esperado)
    print("H659 OK")


if __name__ == "__main__":
    main()
