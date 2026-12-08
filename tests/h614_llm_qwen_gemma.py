#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""H614 - IA local (D616): las arquitecturas Qwen3.5 (qwen35: Gated DeltaNet y atención completa con
puerta) y Gemma 3 (gemma3: ventana deslizante, normas dobles, GEGLU) en el motor `llm`.

Los modelos reales (Qwen3.5-0.8B, Apache-2.0; gemma-3-270m-it, Gemma Terms of Use) no van a git: la
prueba usa los sintéticos de tools/llm_modelo_prueba.py --arq qwen35|gemma3 (misma forma, en pequeño).

En el PC:
  1. --info describe las dos arquitecturas;
  2. las rutas C, SSE2, SSSE3 y AVX2 (las que tenga la CPU) y 1 o 4 hilos dan los mismos logits;
  3. si está llama.cpp (tools/llm_comparar.py --compilar): la tokenización (SPM con tokens de byte, el
     pretokenizador de Qwen3.5 con marcas) y los logits de los sintéticos son los de llama.cpp; con los
     modelos reales en input_share/modelos, también ellos (la respuesta, hasta el fin de turno);
  4. las plantillas de chat (Qwen3.5 con herramientas, Gemma 3 sin ellas) son las esperadas y, con los
     modelos reales y jinja2, las de su tokenizer.chat_template; las llamadas <tool_call> de Qwen se leen.
En SaguiOS (QEMU, 2 GB), con los sintéticos en un pendrive:
  5. --info y los tokens generados con semilla fija son los del PC, por la mejor ruta, la SSE2 y la C;
  6. la plantilla de Qwen3.5 es la del PC;
  7. `ia descargar` enseña la licencia y no baja un modelo de licencia no libre sin --acepto-licencia;
     Configuración > IA local enseña el aviso con el enlace al elegirlo y pide pulsar «Descargar» otra
     vez (captura H614-ia-local-licencia)."""
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, criar_pendrive, pendrive_qemu, SAIDA, RAIZ, BUILD  # noqa: E402
import conf_arbol as ca  # noqa: E402

sys.path.insert(0, os.path.join(RAIZ, "tools"))
import llm_comparar as LC  # noqa: E402

TRAB = os.path.join(SAIDA, "h614")
LLM_PC = os.path.join(BUILD, "host", "llm-pc")
MODELOS = os.path.join(RAIZ, "input_share", "modelos")
REAIS = {"qwen35": "Qwen3.5-0.8B-Q4_0.gguf", "gemma3": "gemma-3-270m-it-Q8_0.gguf"}
PROMPT = "hola sagui que tal"
OPC = "--contexto 512 --temp 0.8 --semilla 7 -n 40 --mostrar-ids"
TEXTOS = ["¿Hola, sagui qué tal?  El niño 2025 ñandú \U0001F600",
          "<|im_start|>user\nHola sagui<think>x</think> 12345 añé\u0301<|im_end|>\n<|im_start|>assistant\n",
          "<bos><start_of_turn>user\nEscribe\n\n\ncódigo\tcon  tabs<end_of_turn>\n<start_of_turn>model\n",
          "SaguiOS es un sistema operativo libre para equipos antiguos. \u0915\u093f\u0924\u093e\u092c 3.14159"]

HERR = [{"type": "function", "function": {"name": "listar_carpeta", "description": "Lista una carpeta",
                                          "parameters": {"type": "object", "properties": {
                                              "ruta": {"type": "string"}, "max": {"type": "integer"}}, "required": ["ruta"]}}}]
PET_QWEN = {"messages": [
    {"role": "system", "content": "Eres un asistente."},
    {"role": "user", "content": "  Que hay en /home?  "},
    {"role": "assistant", "content": "Voy.", "tool_calls": [{"id": "c1", "type": "function", "function": {
        "name": "listar_carpeta", "arguments": json.dumps({"ruta": "/home", "max": 20, "ocultos": False})}}]},
    {"role": "tool", "tool_call_id": "c1", "content": "a.txt\nb.md"},
    {"role": "assistant", "content": "<think>x</think>\n Hay dos ficheros."},
    {"role": "user", "content": "gracias"}], "tools": HERR}
PET_GEMMA = {"messages": [{"role": "system", "content": "Eres útil."}, {"role": "user", "content": "Hola"},
                          {"role": "assistant", "content": "Buenas."}, {"role": "user", "content": " Y tú?\n"}],
             "tools": HERR}
ESP_QWEN = (
    '<|im_start|>system\n# Tools\n\nYou have access to the following functions:\n\n<tools>\n'
    '{"type": "function", "function": {"name": "listar_carpeta", "description": "Lista una carpeta", "parameters": '
    '{"type": "object", "properties": {"ruta": {"type": "string"}, "max": {"type": "integer"}}, "required": ["ruta"]}}}\n'
    '</tools>\n\nIf you choose to call a function ONLY reply in the following format with NO suffix:\n\n<tool_call>\n'
    '<function=example_function_name>\n<parameter=example_parameter_1>\nvalue_1\n</parameter>\n<parameter=example_parameter_2>\n'
    'This is the value for the second parameter\nthat can span\nmultiple lines\n</parameter>\n</function>\n</tool_call>\n\n'
    '<IMPORTANT>\nReminder:\n- Function calls MUST follow the specified format: an inner <function=...></function> block must be '
    'nested within <tool_call></tool_call> XML tags\n- Required parameters MUST be specified\n- You may provide optional reasoning '
    'for your function call in natural language BEFORE the function call, but NOT after\n- If there is no function call available, '
    'answer the question like normal with your current knowledge and do not tell the user about function calls\n</IMPORTANT>\n\n'
    'Eres un asistente.<|im_end|>\n<|im_start|>user\nQue hay en /home?<|im_end|>\n<|im_start|>assistant\nVoy.\n\n<tool_call>\n'
    '<function=listar_carpeta>\n<parameter=ruta>\n/home\n</parameter>\n<parameter=max>\n20\n</parameter>\n<parameter=ocultos>\n'
    'False\n</parameter>\n</function>\n</tool_call><|im_end|>\n<|im_start|>user\n<tool_response>\na.txt\nb.md\n</tool_response>'
    '<|im_end|>\n<|im_start|>assistant\n Hay dos ficheros.<|im_end|>\n<|im_start|>user\ngracias<|im_end|>\n'
    '<|im_start|>assistant\n<think>\n\n</think>\n\n')
ESP_GEMMA = ('<bos><start_of_turn>user\nEres útil.\n\nHola<end_of_turn>\n<start_of_turn>model\nBuenas.<end_of_turn>\n'
             '<start_of_turn>user\nY tú?<end_of_turn>\n<start_of_turn>model\n')
RESPUESTA = ('Voy a mirar.\n<tool_call>\n<function=listar_carpeta>\n<parameter=ruta>\n/home\n</parameter>\n'
             '<parameter=max>\n20\n</parameter>\n</function>\n</tool_call>')


def ver(cond, msg, detalhe=""):
    """verificar, con el detalle solo si falla."""
    verificar(cond, msg + ("" if cond or not detalhe else "\n" + detalhe))


def gerados(texto):
    g = re.findall(r"GERADOS:([ 0-9]*)", texto)
    return g[-1].split() if g else None


def pc(*args):
    r = subprocess.run([LLM_PC] + list(args), capture_output=True, text=True, errors="replace")
    return r.stdout, r.stderr


def md5(c):
    with open(c, "rb") as f:
        return hashlib.md5(f.read()).hexdigest()


def gguf_texto(caminho, chave):
    import h412_ia_fase2 as h
    return h.gguf_texto(caminho, chave)


def jinja(gguf, pet, bos):
    """La plantilla del GGUF real con jinja2; None si no hay jinja2."""
    try:
        import jinja2
    except ImportError:
        return None
    tpl = gguf_texto(gguf, "tokenizer.chat_template")
    env = jinja2.Environment(trim_blocks=True, lstrip_blocks=True, extensions=["jinja2.ext.loopcontrols"])
    env.filters["tojson"] = lambda x, **k: json.dumps(x, ensure_ascii=False)

    def rex(m):
        raise Exception(m)
    env.globals["raise_exception"] = rex
    msgs = []
    for m in pet["messages"]:
        m = json.loads(json.dumps(m))
        for c in m.get("tool_calls") or []:
            c["function"]["arguments"] = json.loads(c["function"]["arguments"] or "{}")
        msgs.append(m)
    return env.from_string(tpl).render(messages=msgs, tools=pet.get("tools"), bos_token=bos,
                                       add_generation_prompt=True, enable_thinking=False)


def rotas():
    """Las rutas que tiene la CPU del PC (la mejor la elige el motor)."""
    o, _ = pc("--info", "-m", os.path.join(TRAB, "qwen35.gguf"))
    melhor = re.findall(r"ruta de cálculo (\S+)", o)
    orden = ["c", "sse2", "ssse3", "avx2"]
    m = melhor[-1].lower() if melhor else "sse2"
    return orden[:orden.index(m) + 1] if m in orden else ["c", "sse2"]


def parte_pc():
    subprocess.run(["make", "-s", "llm-pc"], cwd=RAIZ, check=True, stdout=subprocess.DEVNULL)
    os.makedirs(TRAB, exist_ok=True)
    gen = os.path.join(RAIZ, "tools", "llm_modelo_prueba.py")
    sint = {}
    for a in ("qwen35", "gemma3"):
        sint[a] = os.path.join(TRAB, a + ".gguf")
        subprocess.run([sys.executable, gen, sint[a], "--arq", a], check=True, stdout=subprocess.DEVNULL)
    # 1. --info
    o, _ = pc("--info", "-m", sint["qwen35"])
    ver("qwen35, 8 bloques (6 de atención lineal Gated DeltaNet, 2 de atención completa; RoPE en 16 de 64)" in o
              and "estado de DeltaNet" in o and "Q4_0" in o, "llm --info describe el Qwen3.5 sintético", o)
    o, _ = pc("--info", "-m", sint["gemma3"])
    ver("gemma3, 7 bloques de atención (1 de atención completa y 6 con ventana de 8)" in o and "Q8_0" in o,
              "llm --info describe el Gemma 3 sintético", o)
    # 2. rutas e hilos
    rs = rotas()
    esperado = {}
    for a in ("qwen35", "gemma3"):
        toks, _ = pc("-m", sint[a], "--contexto", "256", "--tokenizar", TEXTOS[1 if a == "qwen35" else 2], "--especiales")
        ids = ",".join(toks.split("TOKENS:")[1].split())
        sumas = set()
        for r in rs:
            for h in ("1", "4"):
                d = os.path.join(TRAB, "%s-%s-%s.bin" % (a, r, h))
                pc("-m", sint[a], "--tokens", ids, "-n", "12", "--contexto", "512", "--ruta", r, "--hilos", h, "--volcar-logits", d)
                sumas.add(md5(d))
        verificar(len(sumas) == 1, "%s: los mismos logits por las rutas %s con 1 y 4 hilos" % (a, ", ".join(rs)))
        esperado[a] = {}
        for r in ("sse2", "c"):
            o, _ = pc("-m", sint[a], "-p", PROMPT, "--ruta", r, *OPC.split())
            esperado[a][r] = gerados(o)
            verificar(esperado[a][r] and len(esperado[a][r]) >= 10, "%s: el motor del PC genera tokens (ruta %s)" % (a, r))
        verificar(esperado[a]["sse2"] == esperado[a]["c"], "%s: SSE2 y C generan lo mismo" % a)
    # 3. llama.cpp
    tok_ref = os.path.join(LC.LLAMA, "build", "bin", "llama-tokenize")
    if os.path.exists(LC.REF) and os.path.exists(tok_ref):
        for a in ("qwen35", "gemma3"):
            for t in TEXTOS:
                meu = LC.tokenizar(sint[a], t)
                r = subprocess.run([tok_ref, "-m", sint[a], "-p", t, "--ids", "--no-bos", "--log-disable"],
                                   capture_output=True, text=True)
                ref = [int(x) for x in re.findall(r"\d+", r.stdout.strip().splitlines()[-1])] if r.stdout.strip() else None
                ver(meu == ref, "%s: la tokenización de %r es la de llama.cpp" % (a, t[:30]), "%s\n%s" % (meu, ref))
            texto = LC.PLANTILLAS[a] % "hola sagui, ¿qué tal?"
            verificar(LC.comparar(sint[a], texto, 24, False, ctx=512, tol_top1=1.0),
                      "%s sintético: los logits y los tokens son los de llama.cpp" % a)
        for a, f in REAIS.items():
            c = os.path.join(MODELOS, f)
            if not os.path.exists(c):
                print("(no está %s: no se compara el modelo real)" % f)
                continue
            for t in TEXTOS:
                meu = LC.tokenizar(c, t)
                r = subprocess.run([tok_ref, "-m", c, "-p", t, "--ids", "--no-bos", "--log-disable"], capture_output=True, text=True)
                ref = [int(x) for x in re.findall(r"\d+", r.stdout.strip().splitlines()[-1])]
                verificar(meu == ref, "%s real: la tokenización de %r es la de llama.cpp" % (a, t[:30]))
            verificar(LC.comparar(c, LC.PLANTILLAS[a] % LC.PREGUNTA, 24, True),
                      "%s real: la respuesta es la de llama.cpp (caché q8)" % a)
    else:
        print("(sin llama.cpp en %s: no se compara con él; tools/llm_comparar.py --compilar)" % LC.LLAMA)
    # 4. plantillas
    for a, pet, esp, bos in (("qwen35", PET_QWEN, ESP_QWEN, ""), ("gemma3", PET_GEMMA, ESP_GEMMA, "<bos>")):
        p = os.path.join(TRAB, "pet_%s.json" % a)
        with open(p, "w") as f:
            json.dump(pet, f)
        o, e = pc("--familia", a, "--probar-plantilla", p)
        ver(o == esp, "%s: la plantilla es la esperada" % a, repr(o))
        real = os.path.join(MODELOS, REAIS[a])
        if os.path.exists(real):
            ref = jinja(real, pet, bos)
            if ref is not None:
                ver(o == ref, "%s: la plantilla es la de la jinja del GGUF real" % a, "%r\n%r" % (o, ref))
    resp = os.path.join(TRAB, "resp.txt")
    with open(resp, "w") as f:
        f.write(RESPUESTA)
    o, _ = pc("--familia", "qwen35", "--probar-respuesta", os.path.join(TRAB, "pet_qwen35.json"), resp)
    ver('CONTENIDO: "Voy a mirar."' in o and "LLAMADAS: 1" in o and '\\"ruta\\": \\"/home\\"' in o,
              "Qwen3.5: la llamada <tool_call> se lee", o)
    o, _ = pc("--familia", "gemma3", "--probar-respuesta", os.path.join(TRAB, "pet_gemma3.json"), resp)
    verificar("LLAMADAS: 0" in o, "Gemma 3: sin herramientas, el texto se queda como contenido")
    o, _ = pc("--familia", "qwen35", "--probar-plantilla", os.path.join(TRAB, "pet_qwen35.json"))
    return sint, esperado, o


def catalogo():
    url = "https://10.0.2.2:1/no-se-baja"
    sha = "0" * 64
    return "\n".join([
        "# lista de prueba (h614)",
        "|".join(["libre", "Modelo libre", "libre.gguf", "1000", sha, url + "/libre.gguf", "512", "", "uno libre", "Apache-2.0", ""]),
        "|".join(["nolibre", "Modelo de licencia propia", "nolibre.gguf", "1000", sha, url + "/nolibre.gguf", "512", "",
                  "pruebas de la licencia", "Terminos de Prueba", "https://example.org/terminos"]),
    ]) + "\n"


def esperar(m, patron, tempo=60, desde=0):
    fim = time.time() + tempo
    while time.time() < fim:
        g = re.search(patron, m.serial()[desde:])
        if g:
            return g
        time.sleep(0.25)
    raise AssertionError("tiempo agotado esperando /%s/\n%s" % (patron, m.serial()[-2500:]))


def parte_qemu(sint, esperado, plantilla_qwen):
    arq = {"cat.lista": catalogo().encode(), "pet_qwen35.json": open(os.path.join(TRAB, "pet_qwen35.json"), "rb").read()}
    for a in ("qwen35", "gemma3"):
        with open(sint[a], "rb") as f:
            arq[a + ".gguf"] = f.read()
    pen = criar_pendrive("h614-pen", mb=32, rotulo="LLM", arquivos=arq)
    extras = ["-device", "usb-ehci,id=ehci"] + pendrive_qemu(pen)
    with Maquina("h614", "ide", memoria="2G", extras=extras) as m:
        m.esperar_serial("sagui:/$", 180)
        time.sleep(1)
        out = m.comando("montar usb0")
        verificar("/usb" in out, "el pendrive está montado")
        # 5. --info y los tokens
        out = m.comando("llm --info -m /usb/qwen35.gguf", 60)
        verificar("qwen35, 8 bloques" in out and "DeltaNet" in out, "SaguiOS: llm --info describe el Qwen3.5")
        out = m.comando("llm --info -m /usb/gemma3.gguf", 60)
        verificar("gemma3, 7 bloques" in out, "SaguiOS: llm --info describe el Gemma 3")
        for a in ("qwen35", "gemma3"):
            out = m.comando("llm -m /usb/%s.gguf -p '%s' %s" % (a, PROMPT, OPC), 240)
            g = gerados(out)
            rota = re.findall(r"ruta (\S+)", out)
            print("%s PC:      %s" % (a, " ".join(esperado[a]["sse2"])))
            print("%s SaguiOS: %s" % (a, " ".join(g or [])))
            verificar(g == esperado[a]["sse2"], "%s: los tokens en SaguiOS son los del PC (ruta %s)" % (a, rota[-1] if rota else "?"))
            for r in ("sse2", "c"):
                out = m.comando("llm -m /usb/%s.gguf -p '%s' %s --ruta %s" % (a, PROMPT, OPC, r), 240)
                verificar(gerados(out) == esperado[a][r], "%s, ruta %s: los mismos tokens que en el PC" % (a, r))
        # 6. la plantilla
        out = m.comando("llm --familia qwen35 --probar-plantilla /usb/pet_qwen35.json", 30)
        verificar(plantilla_qwen.replace("\n", "")[-300:] in out.replace("\n", ""), "la plantilla de Qwen3.5 en SaguiOS es la del PC")
        # 7. la licencia
        CAT = "--catalogo /usb/cat.lista --carpeta /tmp/mod"
        out = m.comando("ia descargar %s" % CAT, 30)
        verificar("Licencia: Apache-2.0" in out and "Terminos de Prueba (no libre" in out and "https://example.org/terminos" in out,
                  "ia descargar enseña la licencia de cada modelo y los términos del que no es libre")
        out = m.comando("ia descargar nolibre %s" % CAT, 30)
        verificar("no es libre" in out and "--acepto-licencia" in out and "https://example.org/terminos" in out
                  and "Conectando" not in out and "%" not in out,
                  "ia descargar no baja un modelo de licencia no libre sin --acepto-licencia")
        n = len(m.serial())
        m.comando("env IA_CATALOGO=/usb/cat.lista configuracion --ventana ialocal &", 20)
        esperar(m, r'"Configuraci.n"', 40, n)
        g = esperar(m, r"ia local posiciones filas=(\d+) paso=40 x=(\d+) botones=(\d+)", 30, n)
        time.sleep(1.5)
        v = ca.ventana(m, n)
        filas, x, botones = int(g.group(1)), int(g.group(2)), int(g.group(3))
        n1 = len(m.serial())
        m.clique(*ca.panel(v, x + 5, filas + 1 * 40 + 6))
        esperar(m, r"ia local licencia nolibre https://example.org/terminos", 20, n1)
        m.clique(*ca.panel(v, x + 65, botones + 13))
        esperar(m, r"ia local licencia pendiente nolibre", 20, n1)
        time.sleep(1)
        m.captura("H614-ia-local-licencia")
        verificar("ia local descarga" not in m.serial()[n1:], "Configuración no baja el modelo sin pulsar «Descargar» otra vez")
        m.clique(*ca.boton_pie(v, "cancelar"))
        time.sleep(1)
        m.comando("umount /usb")


def main():
    sint, esperado, plantilla = parte_pc()
    if "--solo-pc" in sys.argv[1:]:
        print("H614 OK (solo el PC)")
        return
    parte_qemu(sint, esperado, plantilla)
    print("H614 OK")


if __name__ == "__main__":
    main()
