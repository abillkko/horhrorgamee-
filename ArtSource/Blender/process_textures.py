"""Run with Python 3 + Pillow and numpy after download_textures.ps1."""
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

root = Path(__file__).resolve().parents[1] / "Textures"
source = root / "Source"


def pack(name, color, rough, normal):
    color = color.convert("RGB")
    color.putalpha(rough.convert("L"))
    color.save(root / f"T_{name}.png")
    normal.convert("RGB").save(root / f"T_{name}_N.png")


for slot in ("Snow", "Rock", "Road", "Bark", "Planks", "Roof", "Door", "Brick"):
    pack(slot, *(Image.open(source / f"{slot}{suffix}.jpg") for suffix in ("", "_R", "_N")))

# Seamless woven jacket fabric and DirectX normal map.
y, x = np.indices((512, 512))
wave = np.pi / 4
h = (np.sin(x * wave) * np.cos(y * wave) + .28 * np.sin((x + y) * wave * 2))
gray = (226 + 14 * h).astype("uint8")
normal = np.stack([128 + 19 * (np.roll(h, 1, axis) - np.roll(h, -1, axis))
                   for axis in (1, 0)] + [np.full_like(h, 252)], axis=-1)
pack("Canvas", Image.fromarray(gray), Image.new("L", gray.shape, 202), Image.fromarray(normal.astype("uint8")))

# Draw a spruce bough in UV space. Alpha cuts out the gaps between sprays.
rng = np.random.default_rng(87)
leaf = Image.new("RGBA", (1024, 1024), (38, 74, 64, 0))
draw = ImageDraw.Draw(leaf)


def spray(x, y, dx, dy, snow):
    draw.line((x, y, x+dx, y+dy), (55, 64, 45), 7)
    for t in np.linspace(.02, 1, 58):
        px, py = x + dx*t, y + dy*t
        length = rng.uniform(14, 46) * (1 - .45*t)
        angle = np.arctan2(dy, dx) + rng.uniform(-1.31, 1.31)
        v = int(rng.uniform(27, 88))
        color = (v//2, v, int(.84*v))
        if snow and rng.random() < .67:
            v = int(rng.uniform(137, 228))
            color = (v-16, v-4, v)
        draw.line((px, py, px + np.cos(angle)*length, py + np.sin(angle)*length), color, 4)


draw.line((512, 0, 512, 980), (63, 60, 42), 14)
for side in (-1, 1):
    for y in range(0, 860, 48):
        dx = side * rng.uniform(330, 450) * (1 - (y/920)**1.6)
        dy = rng.uniform(130, 204) * (1 - y/2200)
        draw.line((512, y, 512+dx, y+dy), (38, 60, 48), 8)
        for t in np.linspace(0, .92, 11):
            spray(512+t*dx, y+t*dy, dx*rng.uniform(.05, .27), rng.uniform(32, 105),
                  rng.random() < .52)
for y in range(0, 935, 20):
    spray(512, y, rng.uniform(-40, 40), 68, True)
leaf.save(root / "T_Needles.png")

# Automotive enamel with subdued oxidation and variation in roughness.
patina = np.asarray(Image.open(source / "Metal.jpg").convert("L"), dtype=float)
paint = np.clip(178 + .18*patina + rng.normal(0, 4, patina.shape), 0, 255).astype("uint8")
pack("Metal", Image.fromarray(paint), Image.fromarray((124 - .26*patina).astype("uint8")),
     Image.new("RGB", (1024, 1024), (128, 128, 255)))
Image.new("RGBA", (8, 8), (255, 255, 255, 170)).save(root / "T_White.png")
Image.new("RGB", (8, 8), (128, 128, 255)).save(root / "T_Flat_N.png")
