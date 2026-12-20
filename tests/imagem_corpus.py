# SPDX-License-Identifier: GPL-2.0-or-later
"""Corpus de imágenes de prueba para medir y comparar los decodificadores (D684).

Las genera con ffmpeg (si no hay, devuelve None): una foto sintética de Mandelbrot con ruido en JPEG
(4:2:0, 4:4:4, gris), PNG con cada filtro (Sub, Up, Avg, Paeth, mixto) y con alfa, y WebP con
pérdida y sin ella. Son datos propios, sin derechos de nadie.
"""
import os
import shutil
import subprocess

# nombre -> opciones de ffmpeg tras «-i base.png»
CORPUS = {
    "foto420.jpg":  ["-q:v", "3", "-pix_fmt", "yuvj420p"],
    "foto444.jpg":  ["-q:v", "3", "-pix_fmt", "yuvj444p"],
    "fotogris.jpg": ["-q:v", "3", "-pix_fmt", "gray"],
    "pngsub.png":   ["-pred", "1", "-pix_fmt", "rgb24"],
    "pngup.png":    ["-pred", "2", "-pix_fmt", "rgb24"],
    "pngavg.png":   ["-pred", "3", "-pix_fmt", "rgb24"],
    "pngpaeth.png": ["-pred", "4", "-pix_fmt", "rgb24"],
    "pngmixto.png": ["-pred", "5", "-pix_fmt", "rgb24"],
    "pngrgba.png":  ["-pred", "5", "-pix_fmt", "rgba"],
    "fotoq80.webp": ["-quality", "80"],
    "fotoll.webp":  ["-lossless", "1"],
}


def generar(destino, lado=(1280, 960), nombres=None):
    """Crea los archivos en destino y devuelve la lista de rutas (o None si no hay ffmpeg)."""
    if not shutil.which("ffmpeg"):
        return None
    os.makedirs(destino, exist_ok=True)
    base = os.path.join(destino, "base.png")

    def ff(*args):
        subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-y"] + list(args), check=True)
    ff("-f", "lavfi", "-i", "mandelbrot=s=%dx%d:end_pts=10:maxiter=400,noise=alls=12:allf=t" % lado,
       "-frames:v", "1", base)
    rutas = []
    for nome, opc in CORPUS.items():
        if nombres and nome not in nombres:
            continue
        r = os.path.join(destino, nome)
        ff("-i", base, *opc, r)
        rutas.append(r)
    os.remove(base)
    return rutas
