"""
Делает PS1-текстуры: уменьшает исходники до 128x128 и квантует цвет до 15 бит
(5 бит на канал, как у PlayStation), плюс рисует процедурные T_Needles и T_White.
  blender --background --factory-startup --python ArtSource/Blender/process_textures.py
Вход:  ArtSource/Textures/Source/*.jpg
Выход: ArtSource/Textures/T_*.png
"""
import os
import random

import bpy
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
TEX = os.path.normpath(os.path.join(HERE, "..", "Textures"))
SRC = os.path.join(TEX, "Source")
SIZE = 128


def quantize(px):
    # 5 бит на канал + лёгкий упорядоченный дизеринг 2x2
    h, w = px.shape[:2]
    bayer = np.array([[0.0, 0.5], [0.75, 0.25]]) - 0.375
    d = np.tile(bayer, (h // 2 + 1, w // 2 + 1))[:h, :w][..., None] / 31.0
    rgb = np.clip(np.round((px[..., :3] + d) * 31.0) / 31.0, 0, 1)
    px[..., :3] = rgb
    px[..., 3] = 1.0
    return px


def save(name, px, size):
    img = bpy.data.images.new(name, size, size, alpha=False)
    img.pixels.foreach_set(px.astype(np.float32).ravel())
    img.filepath_raw = os.path.join(TEX, name + ".png")
    img.file_format = 'PNG'
    img.save()
    print("SAVED", name)


def process_source(path):
    slot = os.path.splitext(os.path.basename(path))[0]
    img = bpy.data.images.load(path)
    img.colorspace_settings.name = 'sRGB'
    img.scale(SIZE, SIZE)
    px = np.array(img.pixels[:], dtype=np.float32).reshape(SIZE, SIZE, 4)
    save("T_" + slot, quantize(px), SIZE)


def needles():
    rnd = np.random.default_rng(7)
    n = 64
    base = np.zeros((n, n, 4), dtype=np.float32)
    # косые штрихи иголок на тёмно-зелёном
    base[..., 0], base[..., 1], base[..., 2] = 0.10, 0.20, 0.14
    for _ in range(900):
        x, y = rnd.integers(0, n, 2)
        length = rnd.integers(3, 7)
        shade = rnd.uniform(0.6, 1.5)
        for k in range(length):
            xx, yy = (x + k) % n, (y + k // 2) % n
            base[yy, xx, :3] = np.array([0.10, 0.24, 0.16]) * shade
    save("T_Needles", quantize(base), n)


def white():
    px = np.ones((8, 8, 4), dtype=np.float32)
    save("T_White", px, 8)


bpy.ops.wm.read_factory_settings(use_empty=True)
for f in sorted(os.listdir(SRC)):
    if f.lower().endswith(".jpg"):
        process_source(os.path.join(SRC, f))
needles()
white()
print("HORHOR_TEXTURES_OK")
