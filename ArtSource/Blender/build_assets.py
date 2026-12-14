"""
HORHORGAME — генератор low-poly ассетов в стиле PS1 для Blender.

Запуск (без окна):
  blender --background --factory-startup --python ArtSource/Blender/build_assets.py

Что делает:
  * строит рельеф горной долины, дорогу, ели, камни, домики городка и машину;
  * у граней — материалы-слоты (имена совпадают с MI_* в Unreal) и UV-развёртка;
  * вершинный цвет:  RGB = оттенок (0.5 — без изменений, текстура x RGB x 2),
                     A   = 1 - снег (0 — грань полностью под снегом);
  * экспортирует каждую модель в ArtSource/Export/<Имя>.fbx;
  * пишет ArtSource/Export/layout.json — где что стоит на карте (в метрах Blender).

Все размеры — в метрах. Ось X — вдоль дороги (от машины к городку).
"""

import json
import math
import os
import random

import bmesh
import bpy
from mathutils import Matrix, Vector, noise

SEED = 1337
HALF = 200.0          # карта 400 x 400 м
GRID = 128            # клеток рельефа по стороне
TOWN_X = 140.0        # центр городка вдоль дороги
CAR_X = -145.0        # где стоит машина
BLOCK_X = (-163.0, 172.0)  # завалы на дороге с двух концов

HERE = os.path.dirname(os.path.abspath(__file__))
EXPORT_DIR = os.path.normpath(os.path.join(HERE, "..", "Export"))
TEX_DIR = os.path.normpath(os.path.join(HERE, "..", "Textures"))

rnd = random.Random(SEED)
noise.seed_set(SEED)

# материал -> (текстура, метров на один повтор текстуры)
MATERIALS = {
    "MI_Terrain": ("T_Rock", 6.0),
    "MI_Road": ("T_Road", 7.0),
    "MI_Bark": ("T_Bark", 1.0),
    "MI_Needles": ("T_Needles", 1.5),
    "MI_Rock": ("T_Rock", 2.0),
    "MI_Planks": ("T_Planks", 2.5),
    "MI_Roof": ("T_Roof", 2.5),
    "MI_Door": ("T_Door", 1.2),
    "MI_Brick": ("T_Brick", 1.0),
    "MI_CarPaint": ("T_Metal", 1.5),
    "MI_Plain": ("T_White", 1.0),
    "MI_Glow": ("T_White", 1.0),
    "MI_Parka": ("T_White", 1.0),   # цвет куртки задаёт игра (параметр Tint)
    "MI_Skin": ("T_Bark", 0.8),     # шкура скинволкера
    "MI_Bone": ("T_Rock", 0.6),     # череп и когти
}


# ------------------------------------------------------------------ рельеф

def smoothstep(a, b, x):
    t = max(0.0, min(1.0, (x - a) / (b - a)))
    return t * t * (3.0 - 2.0 * t)


def lerp(a, b, t):
    return a + (b - a) * t


def road_y(x):
    return 35.0 * math.sin(x / 70.0) + 15.0 * math.sin(x / 23.0 + 1.3)


def road_dy(x):
    return 35.0 / 70.0 * math.cos(x / 70.0) + 15.0 / 23.0 * math.cos(x / 23.0 + 1.3)


def road_z(x):
    return 6.0 * math.sin(x / 90.0) + x * 0.04


def fbm(x, y):
    value, amp, freq = 0.0, 1.0, 1.0 / 90.0
    for _ in range(4):
        value += amp * noise.noise(Vector((x * freq + 11.3, y * freq - 7.1, 0.37)))
        amp *= 0.45
        freq *= 2.2
    return value


TOWN_Y = road_y(TOWN_X)


def height(x, y):
    d = abs(y - road_y(x))
    base = road_z(x)
    walls = max(0.0, d - 15.0) ** 1.6 * 0.023
    mountains = fbm(x, y) * 25.0 * smoothstep(8.0, 40.0, d)
    h = base + walls + mountains
    dt = math.hypot(x - TOWN_X, y - TOWN_Y)
    h = lerp(base, h, smoothstep(30.0, 50.0, dt))   # ровное место под городок
    h = lerp(base, h, smoothstep(5.0, 10.0, d))     # ровная дорога
    # горная стена по краю карты — края мира не видно
    edge = max(abs(x), abs(y))
    h += smoothstep(168.0, 198.0, edge) * 70.0
    return h


def slope(x, y):
    e = 1.0
    dx = (height(x + e, y) - height(x - e, y)) / (2 * e)
    dy = (height(x, y + e) - height(x, y - e)) / (2 * e)
    return math.hypot(dx, dy)


# ------------------------------------------------------------------ построитель мешей

NEUTRAL = (0.5, 0.5, 0.5)


class Builder:
    def __init__(self, name):
        self.name = name
        self.bm = bmesh.new()
        self.col = self.bm.loops.layers.color.new("Col")
        self.uv = self.bm.loops.layers.uv.new("UVMap")
        self.mats = []

    def _mat_index(self, mat):
        if mat not in self.mats:
            self.mats.append(mat)
        return self.mats.index(mat)

    def track(self, fn):
        before = set(self.bm.faces)
        fn()
        return [f for f in self.bm.faces if f not in before]

    def assign(self, faces, mat, tint=NEUTRAL, snow=None, jitter=0.0, uv_fn=None):
        """snow: None | число 0..1 | функция(loop) -> 0..1"""
        idx = self._mat_index(mat)
        scale = MATERIALS[mat][1]
        for f in faces:
            f.material_index = idx
            f.normal_update()
            n = f.normal
            j = 1.0 + rnd.uniform(-jitter, jitter)
            for loop in f.loops:
                s = snow(loop) if callable(snow) else (snow or 0.0)
                loop[self.col] = (tint[0] * j, tint[1] * j, tint[2] * j, 1.0 - s)
                if uv_fn is not None:
                    loop[self.uv].uv = uv_fn(loop)
                else:
                    co = loop.vert.co
                    if abs(n.z) >= abs(n.x) and abs(n.z) >= abs(n.y):
                        u, v = co.x, co.y
                    elif abs(n.x) >= abs(n.y):
                        u, v = co.y, co.z
                    else:
                        u, v = co.x, co.z
                    loop[self.uv].uv = (u / scale, v / scale)

    def box(self, center, size, mat, **kw):
        m = Matrix.Translation(Vector(center)) @ Matrix.Diagonal(Vector((size[0], size[1], size[2], 1.0)))
        faces = self.track(lambda: bmesh.ops.create_cube(self.bm, size=1.0, matrix=m))
        self.assign(faces, mat, **kw)
        return faces

    def obox(self, pivot, rot_deg, offset, size, mat, **kw):
        """Повёрнутый брусок: поворот (pitch, roll вокруг Y и X) вокруг точки pivot,
        offset — центр бруска относительно pivot до поворота."""
        pitch, roll = rot_deg
        r = Matrix.Rotation(math.radians(pitch), 4, 'Y') @ Matrix.Rotation(math.radians(roll), 4, 'X')
        m = (Matrix.Translation(Vector(pivot)) @ r @ Matrix.Translation(Vector(offset))
             @ Matrix.Diagonal(Vector((size[0], size[1], size[2], 1.0))))
        faces = self.track(lambda: bmesh.ops.create_cube(self.bm, size=1.0, matrix=m))
        self.assign(faces, mat, **kw)
        return faces

    def cone(self, center, r1, r2, depth, segments, mat, rot=None, **kw):
        m = Matrix.Translation(Vector(center))
        if rot is not None:
            m = m @ rot
        faces = self.track(lambda: bmesh.ops.create_cone(
            self.bm, cap_ends=True, cap_tris=False, segments=segments,
            radius1=r1, radius2=r2, depth=depth, matrix=m))
        self.assign(faces, mat, **kw)
        return faces

    def quad(self, pts, mat, **kw):
        f = self.bm.faces.new([self.bm.verts.new(p) for p in pts])
        self.assign([f], mat, **kw)
        return f

    def finish(self):
        bm = self.bm
        bm.normal_update()
        me = bpy.data.meshes.new(self.name)
        bm.to_mesh(me)
        bm.free()
        for poly in me.polygons:
            poly.use_smooth = False  # плоские грани — PS1
        me.color_attributes.active_color_index = 0
        me.color_attributes.render_color_index = 0
        for mat in self.mats:
            me.materials.append(get_material(mat))
        obj = bpy.data.objects.new(self.name, me)
        bpy.context.scene.collection.objects.link(obj)
        return obj


_materials = {}


def get_material(name):
    """Материал Blender с той же текстурой — для превью; в FBX уходит только имя слота."""
    if name in _materials:
        return _materials[name]
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nodes = mat.node_tree.nodes
    bsdf = nodes.get("Principled BSDF")
    tex_path = os.path.join(TEX_DIR, MATERIALS[name][0] + ".png")
    if bsdf is not None and os.path.exists(tex_path):
        tex = nodes.new("ShaderNodeTexImage")
        tex.image = bpy.data.images.load(tex_path, check_existing=True)
        tex.interpolation = 'Closest'
        mat.node_tree.links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])
    _materials[name] = mat
    return mat


def snow_above(z0, z1):
    return lambda loop: smoothstep(z0, z1, loop.vert.co.z)


# ------------------------------------------------------------------ модели

def build_terrain():
    b = Builder("SM_Terrain")
    bm = b.bm
    step = 2 * HALF / GRID
    verts, probes = [], []
    for j in range(GRID + 1):
        row = []
        for i in range(GRID + 1):
            x, y = -HALF + i * step, -HALF + j * step
            z = height(x, y)
            row.append(bm.verts.new((x, y, z)))
            if i % 32 == 7 and j % 32 == 3:
                probes.append([x, y, z])
        verts.append(row)
    faces = []
    for j in range(GRID):
        for i in range(GRID):
            faces.append(bm.faces.new((verts[j][i], verts[j][i + 1], verts[j + 1][i + 1], verts[j + 1][i])))
    bm.normal_update()

    def snow(loop):
        # снег лежит на пологих местах; скалы — голые
        return smoothstep(0.62, 0.8, loop.vert.normal.z)

    b.assign(faces, "MI_Terrain", tint=(0.40, 0.43, 0.50), snow=snow, jitter=0.06)
    return b.finish(), probes


def build_road():
    b = Builder("SM_Road")
    lanes = [-3.8, -2.4, 0.0, 2.4, 3.8]
    lane_snow = [1.0, 0.0, 0.0, 0.0, 1.0]
    rows, dist = [], []
    x, travelled = -HALF + 2.0, 0.0
    while x <= HALF - 2.0:
        t = Vector((1.0, road_dy(x), 0.0)).normalized()
        n = Vector((-t.y, t.x, 0.0))
        row = []
        for off in lanes:
            px, py = x + n.x * off, road_y(x) + n.y * off
            row.append(b.bm.verts.new((px, py, road_z(px) + 0.12)))
        rows.append(row)
        dist.append(travelled)
        travelled += 2.0 * math.hypot(1.0, road_dy(x))
        x += 2.0
    lookup = {}
    for r, row in enumerate(rows):
        for k, v in enumerate(row):
            lookup[v] = (r, k)
    faces = []
    for r in range(len(rows) - 1):
        for k in range(len(lanes) - 1):
            faces.append(b.bm.faces.new((rows[r][k], rows[r + 1][k], rows[r + 1][k + 1], rows[r][k + 1])))

    def uv(loop):
        r, k = lookup[loop.vert]
        return ((lanes[k] + 3.8) / 7.6, dist[r] / 7.0)

    b.assign(faces, "MI_Road", snow=lambda loop: lane_snow[lookup[loop.vert][1]], uv_fn=uv)
    return b.finish()


def build_pine(name, tiers, height_scale):
    b = Builder(name)
    b.cone((0, 0, 0.6), 0.28, 0.22, 1.2, 6, "MI_Bark")
    z = 1.0
    for r in tiers:
        depth = 2.4 * height_scale
        b.cone((0, 0, z + depth / 2), r, 0.0, depth, 7, "MI_Needles",
               snow=snow_above(z + depth * 0.4, z + depth * 0.95))
        z += depth * 0.55
    return b.finish()


def build_rock():
    b = Builder("SM_Rock")
    faces = b.track(lambda: bmesh.ops.create_icosphere(b.bm, subdivisions=1, radius=1.0))
    for v in b.bm.verts:
        v.co *= 1.0 + rnd.uniform(-0.25, 0.25)
        v.co.z *= 0.65
    b.assign(faces, "MI_Rock", tint=(0.40, 0.43, 0.50), snow=snow_above(0.15, 0.6))
    return b.finish()


def build_house(name, wall_tint, lit_windows):
    """Фасад смотрит в +Y. Начало координат — центр у земли."""
    b = Builder(name)
    w, d, h = 8.0, 6.0, 3.2
    b.box((0, 0, h / 2 - 0.3), (w, d, h + 0.6), "MI_Planks", tint=wall_tint, jitter=0.05,
          snow=lambda loop: 0.0)

    o, rh = 0.5, 2.2
    x0, x1, y0, y1, zt = -w / 2 - o, w / 2 + o, -d / 2 - o, d / 2 + o, h
    v = [b.bm.verts.new(p) for p in [(x0, y0, zt), (x1, y0, zt), (x1, y1, zt), (x0, y1, zt),
                                     (x0, 0, zt + rh), (x1, 0, zt + rh)]]
    slopes = [b.bm.faces.new((v[0], v[1], v[5], v[4])), b.bm.faces.new((v[2], v[3], v[4], v[5]))]
    gables = [b.bm.faces.new((v[0], v[4], v[3])), b.bm.faces.new((v[1], v[2], v[5])),
              b.bm.faces.new((v[0], v[3], v[2], v[1]))]

    def roof_uv(loop):
        co = loop.vert.co
        return (co.x / 2.5, abs(co.y) / 2.5)

    b.assign(slopes, "MI_Roof", snow=snow_above(zt + 0.3, zt + rh * 0.7), uv_fn=roof_uv)
    b.assign(gables, "MI_Planks", tint=wall_tint)

    b.box((w * 0.25, -d * 0.15, zt + rh * 0.8), (0.7, 0.7, 1.6), "MI_Brick",
          snow=snow_above(zt + rh * 0.8 + 0.7, zt + rh * 0.8 + 0.8))

    fy = d / 2 + 0.03
    b.quad([(-0.6, fy, 0.0), (0.6, fy, 0.0), (0.6, fy, 2.1), (-0.6, fy, 2.1)], "MI_Door",
           uv_fn=lambda loop: ((loop.vert.co.x + 0.6) / 1.2, loop.vert.co.z / 2.1))
    for cx in (-2.4, 2.4):
        pts = [(cx - 0.7, fy, 1.1), (cx + 0.7, fy, 1.1), (cx + 0.7, fy, 2.2), (cx - 0.7, fy, 2.2)]
        if lit_windows:
            b.quad(pts, "MI_Glow", tint=(1.0, 0.7, 0.32))
        else:
            b.quad(pts, "MI_Plain", tint=(0.03, 0.035, 0.05))
    return b.finish()


def build_car():
    """Нос машины смотрит в +X. Начало координат — центр у земли."""
    b = Builder("SM_Car")
    paint = (0.75, 0.22, 0.18)
    b.box((0, 0, 0.72), (4.4, 1.8, 0.7), "MI_CarPaint", tint=paint, snow=snow_above(1.0, 1.08))
    cabin = b.track(lambda: bmesh.ops.create_cube(
        b.bm, size=1.0, matrix=Matrix.Translation((-0.35, 0, 1.37)) @ Matrix.Diagonal((2.4, 1.6, 0.6, 1.0))))
    for f in cabin:
        for vtx in f.verts:
            if vtx.co.z > 1.5:
                vtx.co.x *= 0.8
                vtx.co.y *= 0.85
    b.assign(cabin, "MI_Plain", tint=(0.05, 0.06, 0.08), snow=snow_above(1.55, 1.67))

    wheel_rot = Matrix.Rotation(math.radians(90), 4, 'X')
    for wx in (-1.4, 1.4):
        for wy in (-0.85, 0.85):
            b.cone((wx, wy, 0.36), 0.36, 0.36, 0.26, 8, "MI_Plain", rot=wheel_rot, tint=(0.03, 0.03, 0.03))

    fx = 2.2 + 0.03
    for cy in (-0.6, 0.6):
        b.quad([(fx, cy - 0.22, 0.75), (fx, cy + 0.22, 0.75), (fx, cy + 0.22, 0.95), (fx, cy - 0.22, 0.95)],
               "MI_Glow", tint=(1.0, 0.95, 0.8))
        b.quad([(-fx, cy + 0.22, 0.75), (-fx, cy - 0.22, 0.75), (-fx, cy - 0.22, 0.95), (-fx, cy + 0.22, 0.95)],
               "MI_Glow", tint=(0.45, 0.01, 0.005))
    return b.finish()


SKIN_TONE = (0.42, 0.31, 0.25)
NO_SNOW = 0.0


def build_player():
    """Игрок в парке с капюшоном и рюкзаком. Рост ~1.86 м, ноги в начале координат, лицом в +X."""
    b = Builder("SM_Player")
    pants, boots = (0.10, 0.10, 0.12), (0.05, 0.04, 0.035)
    for y in (-0.12, 0.12):
        b.box((0.0, y, 0.48), (0.2, 0.18, 0.8), "MI_Plain", tint=pants)
        b.box((0.04, y, 0.07), (0.3, 0.2, 0.14), "MI_Plain", tint=boots)
    # парка: корпус чуть расширяется книзу
    b.box((0.0, 0.0, 1.17), (0.34, 0.5, 0.66), "MI_Parka", jitter=0.04)
    b.box((0.0, 0.0, 0.9), (0.38, 0.54, 0.16), "MI_Parka", jitter=0.04)
    # руки слегка разведены
    for side in (-1, 1):
        b.obox((0.0, side * 0.31, 1.46), (0, side * -8), (0, 0, -0.3), (0.16, 0.15, 0.6), "MI_Parka")
        b.obox((0.0, side * 0.31, 1.46), (0, side * -8), (0.01, 0, -0.66), (0.1, 0.1, 0.12), "MI_Plain",
               tint=SKIN_TONE)
    # голова и капюшон (лицо открыто спереди)
    b.box((0.03, 0.0, 1.66), (0.22, 0.2, 0.25), "MI_Plain", tint=SKIN_TONE)
    b.box((-0.05, 0.0, 1.7), (0.22, 0.29, 0.33), "MI_Parka")
    b.box((0.0, 0.0, 1.85), (0.3, 0.29, 0.06), "MI_Parka")
    fx = 0.03 + 0.111
    for y in (-0.05, 0.05):
        b.quad([(fx, y - 0.02, 1.67), (fx, y + 0.02, 1.67), (fx, y + 0.02, 1.7), (fx, y - 0.02, 1.7)],
               "MI_Plain", tint=(0.01, 0.01, 0.01))
    # рюкзак
    b.box((-0.25, 0.0, 1.2), (0.16, 0.36, 0.46), "MI_Plain", tint=(0.16, 0.14, 0.09))
    return b.finish()


def build_skinwalker():
    """Скинволкер: ~2.5 м, тощий, сгорбленный, длинные руки, звериный череп со светящимися глазами.
    Ноги в начале координат, лицом в +X."""
    b = Builder("SM_Skinwalker")
    skin, bone = (0.2, 0.17, 0.15), (0.62, 0.58, 0.5)
    for side in (-1, 1):
        y = side * 0.16
        # бедро назад, голень вперёд — «звериные» колени
        b.obox((0.0, y, 1.18), (-25, 0), (0, 0, -0.32), (0.13, 0.12, 0.66), "MI_Skin", tint=skin, jitter=0.05)
        b.obox((0.28, y, 0.6), (20, 0), (0, 0, -0.3), (0.1, 0.1, 0.62), "MI_Skin", tint=skin)
        b.box((0.24, y, 0.04), (0.36, 0.11, 0.08), "MI_Skin", tint=skin)
        for k in (-1, 0, 1):
            b.cone((0.45, y + k * 0.035, 0.03), 0.02, 0.0, 0.12, 4, "MI_Bone", tint=bone,
                   rot=Matrix.Rotation(math.radians(90), 4, 'Y'))
    b.box((0.0, 0.0, 1.2), (0.24, 0.38, 0.2), "MI_Skin", tint=skin)
    # торс наклонён вперёд, видны рёбра
    b.obox((0.0, 0.0, 1.25), (35, 0), (0, 0, 0.42), (0.22, 0.42, 0.85), "MI_Skin", tint=skin, jitter=0.08)
    for k in range(4):
        b.obox((0.0, 0.0, 1.25), (35, 0), (0.115, 0, 0.3 + k * 0.14), (0.02, 0.36, 0.035), "MI_Bone",
               tint=(0.45, 0.42, 0.37))
    shoulder_x, shoulder_z = 0.0 + math.sin(math.radians(35)) * 0.8, 1.25 + math.cos(math.radians(35)) * 0.8
    # длинные руки до колен с когтями
    for side in (-1, 1):
        sy = side * 0.27
        b.obox((shoulder_x, sy, shoulder_z), (-12, side * -6), (0, 0, -0.42), (0.09, 0.09, 0.84), "MI_Skin",
               tint=skin)
        ex = shoulder_x + math.sin(math.radians(12)) * 0.84
        ez = shoulder_z - math.cos(math.radians(12)) * 0.84
        b.obox((ex, sy + side * 0.03, ez), (-30, 0), (0, 0, -0.4), (0.075, 0.075, 0.8), "MI_Skin", tint=skin)
        hx = ex - math.sin(math.radians(-30)) * 0.8
        hz = ez - math.cos(math.radians(-30)) * 0.8
        b.box((hx, sy + side * 0.03, hz), (0.12, 0.1, 0.1), "MI_Skin", tint=skin)
        for k in (-1, 0, 1):
            b.cone((hx + 0.03, sy + side * 0.03 + k * 0.035, hz - 0.14), 0.018, 0.0, 0.22, 4, "MI_Bone",
                   tint=bone, rot=Matrix.Rotation(math.radians(180), 4, 'Y'))
    # шея и звериный череп
    nx, nz = shoulder_x + 0.12, shoulder_z + 0.08
    b.obox((nx, 0.0, nz), (55, 0), (0, 0, 0.12), (0.1, 0.12, 0.26), "MI_Skin", tint=skin)
    hx, hz = nx + 0.3, nz + 0.14
    b.box((hx, 0.0, hz), (0.34, 0.24, 0.24), "MI_Bone", tint=bone, jitter=0.04)
    b.box((hx + 0.27, 0.0, hz - 0.05), (0.26, 0.15, 0.12), "MI_Bone", tint=bone)
    b.box((hx + 0.24, 0.0, hz - 0.13), (0.2, 0.13, 0.05), "MI_Bone", tint=(0.4, 0.37, 0.32))
    for side in (-1, 1):
        # глазницы светятся
        ey = side * 0.121
        b.quad([(hx + 0.06, ey, hz + 0.01), (hx + 0.13, ey, hz + 0.01), (hx + 0.13, ey, hz + 0.06),
                (hx + 0.06, ey, hz + 0.06)][::-side], "MI_Glow", tint=(0.95, 0.85, 0.55))
        # уши-рога
        b.cone((hx - 0.08, side * 0.1, hz + 0.25), 0.05, 0.0, 0.32, 4, "MI_Bone", tint=bone,
               rot=Matrix.Rotation(math.radians(-25), 4, 'Y') @ Matrix.Rotation(math.radians(side * 15), 4, 'X'))
    # рваная шкура на спине
    for k in range(5):
        b.obox((0.0, (k - 2) * 0.1, 1.25), (35, rnd.uniform(-8, 8)), (-0.14, 0, 0.5 - rnd.uniform(0, 0.25)),
               (0.04, 0.12, 0.7 + rnd.uniform(0, 0.3)), "MI_Skin", tint=(0.14, 0.12, 0.1), jitter=0.1)
    return b.finish()


# ------------------------------------------------------------------ раскладка

def rotate2(x, y, yaw_deg):
    a = math.radians(yaw_deg)
    return x * math.cos(a) - y * math.sin(a), x * math.sin(a) + y * math.cos(a)


def make_layout(probes):
    layout = {"units": "blender_meters", "probes": probes, "props": {}, "actors": [],
              "lights": [], "player_starts": []}

    car_yaw = math.degrees(math.atan2(road_dy(CAR_X), 1.0))
    cx, cy = CAR_X, road_y(CAR_X) + 1.8
    layout["actors"].append({"mesh": "SM_Car", "x": cx, "y": cy, "z": road_z(cx) + 0.12, "yaw": car_yaw})
    for side in (-0.6, 0.6):
        lx, ly = rotate2(2.35, side, car_yaw)
        layout["lights"].append({"type": "spot", "x": cx + lx, "y": cy + ly, "z": road_z(cx) + 0.95,
                                 "yaw": car_yaw, "pitch": -6.0, "color": [1.0, 0.92, 0.75],
                                 "intensity": 600.0, "radius": 4500.0})
    for ox, oy in [(-4.0, -1.6), (-4.0, 1.6), (-6.5, -1.6), (-6.5, 1.6)]:
        px, py = rotate2(ox, oy, car_yaw)
        layout["player_starts"].append({"x": cx + px, "y": cy + py, "z": height(cx + px, cy + py) + 1.0,
                                        "yaw": car_yaw})

    for k in range(10):
        hx = TOWN_X - 32.0 + k * 7.5 + rnd.uniform(-1.5, 1.5)
        side = 1 if k % 2 == 0 else -1
        hy = road_y(hx) + side * rnd.uniform(14.0, 20.0)
        yaw = (180.0 if side > 0 else 0.0) + rnd.uniform(-8.0, 8.0)
        mesh = "SM_HouseA" if rnd.random() < 0.4 else "SM_HouseB"
        hz = min(height(hx + ox, hy + oy) for ox in (-4, 4) for oy in (-3, 3)) - 0.2
        layout["actors"].append({"mesh": mesh, "x": hx, "y": hy, "z": hz, "yaw": yaw})
        if mesh == "SM_HouseA":
            lx, ly = rotate2(0.0, 4.2, yaw)
            layout["lights"].append({"type": "point", "x": hx + lx, "y": hy + ly, "z": hz + 2.8,
                                     "color": [1.0, 0.65, 0.3], "intensity": 60.0, "radius": 1500.0})

    def free_spot(x, y, road_clear, town_clear):
        if abs(y - road_y(x)) < road_clear:
            return False
        if math.hypot(x - TOWN_X, y - TOWN_Y) < town_clear:
            return False
        if math.hypot(x - cx, y - cy) < 12.0:
            return False
        return slope(x, y) < 0.9

    pines = {"SM_PineA": [], "SM_PineB": []}
    tries = 0
    while sum(len(v) for v in pines.values()) < 1800 and tries < 20000:
        tries += 1
        x, y = rnd.uniform(-HALF + 3, HALF - 3), rnd.uniform(-HALF + 3, HALF - 3)
        if not free_spot(x, y, 9.0, 48.0):
            continue
        key = "SM_PineA" if rnd.random() < 0.55 else "SM_PineB"
        pines[key].append([x, y, height(x, y) - 0.2, rnd.uniform(0, 360), rnd.uniform(0.8, 1.5)])
    layout["props"].update(pines)

    rocks = []
    # завалы поперёк дороги на обоих концах
    for bx in BLOCK_X:
        t = Vector((1.0, road_dy(bx), 0.0)).normalized()
        n = Vector((-t.y, t.x, 0.0))
        for k in range(9):
            off = -8.0 + k * 2.0 + rnd.uniform(-0.6, 0.6)
            along = rnd.uniform(-2.0, 2.0)
            x = bx + n.x * off + t.x * along
            y = road_y(bx) + n.y * off + t.y * along
            rocks.append([x, y, height(x, y) - 0.4, rnd.uniform(0, 360), rnd.uniform(2.2, 3.4)])
    while len(rocks) < 160 + 18:
        x, y = rnd.uniform(-HALF + 3, HALF - 3), rnd.uniform(-HALF + 3, HALF - 3)
        if free_spot(x, y, 7.0, 30.0):
            rocks.append([x, y, height(x, y) - 0.3, rnd.uniform(0, 360), rnd.uniform(0.6, 2.2)])
    layout["props"]["SM_Rock"] = rocks
    return layout


# ------------------------------------------------------------------ экспорт

def export(obj):
    bpy.ops.object.select_all(action='DESELECT')
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.export_scene.fbx(
        filepath=os.path.join(EXPORT_DIR, obj.name + ".fbx"),
        use_selection=True,
        object_types={'MESH'},
        mesh_smooth_type='FACE',
        use_triangles=True,
        apply_unit_scale=True,
        add_leaf_bones=False,
        colors_type='SRGB',
        path_mode='STRIP',
        embed_textures=False,
        bake_anim=False,
    )


def main():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    os.makedirs(EXPORT_DIR, exist_ok=True)

    terrain, probes = build_terrain()
    objects = [
        terrain,
        build_road(),
        build_pine("SM_PineA", [2.4, 1.9, 1.4, 0.9], 1.0),
        build_pine("SM_PineB", [1.8, 1.4, 1.0], 1.25),
        build_rock(),
        build_house("SM_HouseA", (0.55, 0.42, 0.36), True),
        build_house("SM_HouseB", (0.42, 0.42, 0.46), False),
        build_car(),
    ]
    # раскладка до персонажей — их случайные числа не сдвигают ёлки и дома
    layout = make_layout(probes)
    objects += [build_player(), build_skinwalker()]
    for obj in objects:
        export(obj)

    layout["materials"] = {name: tex for name, (tex, _) in MATERIALS.items()}
    layout["mesh_materials"] = {o.name: [m.name for m in o.data.materials] for o in objects}
    with open(os.path.join(EXPORT_DIR, "layout.json"), "w", encoding="utf-8") as fh:
        json.dump(layout, fh, indent=1)

    counts = {k: len(v) for k, v in layout["props"].items()}
    print("HORHOR_ASSETS_OK", [o.name for o in objects], counts)


if __name__ == "__main__":
    main()
