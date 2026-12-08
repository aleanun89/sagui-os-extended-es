#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Un servidor de la API REST de GitHub de mentira (D575) para probar Lince. Solo lo que el programa usa, con datos
sintéticos (nada de repositorios reales), ganchos para cambiar el CI y la cuota, y un registro de cada petición
(para comprobar, por ejemplo, que Lince deshabilitado no abre ninguna conexión).

  /repos/{o}/{r}, /pulls, /issues (que incluye los PR, como GitHub), /actions/runs, /releases, /commits,
  /stats/commit_activity; cabeceras X-RateLimit-*; los repositorios privados piden el token (404 sin él).
"""
import http.server
import json
import re
import threading
import urllib.parse

TOKEN = "ghp_PruebaLince575_SoloLectura_0123456789"


def repos_de_prueba():
    def iss(n, titulo, user="beto", pr=False):
        d = {"number": n, "title": titulo, "user": {"login": user}, "created_at": "2026-11-2%dT10:20:30Z" % (n % 9),
             "html_url": f"https://github.test/x/{n}"}
        if pr:
            d["pull_request"] = {}
        return d
    sagui = {
        "privado": False, "ci": ("completed", "success"),
        "issues": [iss(12, "El widget no se pinta en 640x480"), iss(15, "Soporte para otro teclado", "carla"), iss(21, "Error al guardar con ñ y acentos áéí")],
        "prs": [iss(30, "Arreglo del reloj", "ana", True)],
        "releases": [("v1.2", "Versión 1.2 (otoño)", False), ("v1.1-rc1", "", True)],
        "commits": [("Arregla el reloj\n\ncuerpo largo", "Ana"), ("Añade pruebas", "Beto"), ("Primer commit", "Ana")],
        "act": [0, 1, 2, 5, 0, 3, 8, 4, 2, 9, 12, 6, 3, 0, 1, 4, 7, 2, 3, 5, 6, 8, 3, 2, 10, 4, 7, 1],
    }
    return {
        "ana/sagui": sagui,
        "ana/rana": {"privado": False, "ci": ("in_progress", None), "issues": [], "prs": [iss(2, "Idea de ranas", "ana", True)],
                     "releases": [], "commits": [("Una rana", "Ana")], "act": [1] * 26},
        "beto/herramientas": {"privado": False, "ci": ("completed", "failure"), "issues": [iss(7, "Falla la prueba 3", "beto")], "prs": [],
                              "releases": [("v0.1", "Primera", False)], "commits": [("Rompe la prueba 3", "Beto")], "act": [0] * 25 + [3]},
        "ana/privado": {"privado": True, "ci": ("completed", "success"), "issues": [], "prs": [], "releases": [], "commits": [("Secreto", "Ana")], "act": [2] * 26},
    }


class GitHub:
    def __init__(self):
        self.repos = repos_de_prueba()
        self.pedidos = []          # (ruta, ¿con token?)
        self.restante = 4990
        self.limite = 5000
        self.reinicia = 4102444800  # año 2100
        self.lock = threading.Lock()

    def n(self):
        return len(self.pedidos)

    def ruta_a_json(self, ruta, q, con_token):
        """(codigo, objeto)."""
        g = re.match(r"^/repos/([^/]+/[^/]+)(/.*)?$", ruta)
        if not g:
            return 404, {"message": "Not Found"}
        nombre, resto = g.group(1), g.group(2) or ""
        r = self.repos.get(nombre)
        if r is None or (r["privado"] and not con_token):
            return 404, {"message": "Not Found"}
        if resto == "":
            return 200, {"full_name": nombre, "default_branch": "main", "html_url": f"https://github.test/{nombre}", "stargazers_count": 7,
                         "open_issues_count": len(r["issues"]) + len(r["prs"]), "pushed_at": "2026-11-28T09:00:00Z"}
        if resto == "/pulls":
            return 200, r["prs"]
        if resto == "/issues":
            return 200, r["issues"] + r["prs"]
        if resto == "/actions/runs":
            st, co = r["ci"]
            return 200, {"total_count": 1, "workflow_runs": [{"run_number": 41, "name": "Compilar y probar", "status": st, "conclusion": co,
                         "head_branch": q.get("branch", ["main"])[0], "created_at": "2026-11-28T10:00:00Z", "html_url": f"https://github.test/{nombre}/actions/41"}]}
        if resto == "/releases":
            return 200, [{"tag_name": t, "name": n, "prerelease": p, "published_at": "2026-11-20T08:00:00Z", "html_url": f"https://github.test/{nombre}/releases/{t}"} for t, n, p in r["releases"]]
        if resto == "/commits":
            return 200, [{"sha": "%07xabcdef0123456789" % (i + 1), "html_url": f"https://github.test/{nombre}/commit/{i}",
                          "commit": {"message": m, "author": {"name": a, "date": "2026-11-27T12:30:00Z"}}} for i, (m, a) in enumerate(r["commits"])]
        if resto == "/stats/commit_activity":
            return 200, [{"total": t, "week": 1700000000 + 604800 * i, "days": [0] * 7} for i, t in enumerate(r["act"])]
        return 404, {"message": "Not Found"}


def crear_manejador(G):
    class H(http.server.BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"

        def log_message(self, *a):
            pass

        def do_GET(self):
            u = urllib.parse.urlparse(self.path)
            ruta = urllib.parse.unquote(u.path)
            q = urllib.parse.parse_qs(u.query)
            if ruta == "/ca.pem":
                d = G.ca_pem
                self.send_response(200)
                self.send_header("Content-Length", str(len(d)))
                self.send_header("Connection", "close")
                self.end_headers()
                self.wfile.write(d)
                self.close_connection = True
                return
            a = self.headers.get("Authorization", "")
            con_token = a == "Bearer " + TOKEN
            malo = a.startswith("Bearer ") and not con_token
            with G.lock:
                G.pedidos.append((ruta, con_token, a))
                if G.restante > 0:
                    G.restante -= 1
                rest = G.restante
            if malo:
                cod, obj = 401, {"message": "Bad credentials"}
            elif rest <= 0:
                cod, obj = 403, {"message": "API rate limit exceeded"}
            else:
                cod, obj = G.ruta_a_json(ruta, q, con_token)
            d = json.dumps(obj).encode()
            self.send_response(cod)
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Content-Length", str(len(d)))
            self.send_header("X-RateLimit-Limit", str(G.limite))
            self.send_header("X-RateLimit-Remaining", str(rest))
            self.send_header("X-RateLimit-Reset", str(G.reinicia))
            self.send_header("Connection", "close")
            self.end_headers()
            self.wfile.write(d)
            self.close_connection = True
    return H


class Servidor:
    def __init__(self, G, puerto, ctx=None):
        self.G, self.puerto, self.ctx, self.srv = G, puerto, ctx, None

    def ligar(self):
        http.server.ThreadingHTTPServer.allow_reuse_address = True
        http.server.ThreadingHTTPServer.daemon_threads = True
        self.srv = http.server.ThreadingHTTPServer(("0.0.0.0", self.puerto), crear_manejador(self.G))
        if self.ctx:
            self.srv.socket = self.ctx.wrap_socket(self.srv.socket, server_side=True)
        threading.Thread(target=self.srv.serve_forever, daemon=True).start()

    def desligar(self):
        if self.srv:
            self.srv.shutdown()
            self.srv.server_close()
            self.srv = None
