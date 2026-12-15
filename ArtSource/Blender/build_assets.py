"""
HORHORGAME — генератор окружения для Blender.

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
HALF = 640.0          # карта 1.28 x 1.28 км: долина с дорогой и большой лес вокруг
GRID = 320            # клеток рельефа по стороне (4 м)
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
    "MI_Parka": ("T_Canvas", 0.55),   # цвет куртки задаёт игра (параметр Tint)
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


def fbm_big(x, y):
    value, amp, freq = 0.0, 1.0, 1.0 / 260.0
    for _ in range(3):
        value += amp * noise.noise(Vector((x * freq - 31.7, y * freq + 5.3, 1.91)))
        amp *= 0.5
        freq *= 2.1
    return value


def meadow(x, y):
    """>0 — поляна без деревьев (места для засад и охоты)."""
    return noise.noise(Vector((x / 120.0 + 3.1, y / 120.0 - 8.4, 4.2)))


def height(x, y):
    d = abs(y - road_y(x))
    base = road_z(x)
    # склоны долины до ~40 м, дальше — холмы, гребни и распадки большого леса
    walls = min(max(0.0, d - 15.0), 110.0) ** 1.6 * 0.023
    hills = fbm_big(x, y) * 38.0 * smoothstep(60.0, 220.0, d)
    mountains = fbm(x, y) * 25.0 * smoothstep(8.0, 40.0, d)
    h = base + walls + hills + mountains
    dt = math.hypot(x - TOWN_X, y - TOWN_Y)
    h = lerp(base, h, smoothstep(30.0, 50.0, dt))   # ровное место под городок
    h = lerp(base, h, smoothstep(5.0, 10.0, d))     # ровная дорога
    # горная стена по краю карты — края мира не видно
    edge = max(abs(x), abs(y))
    h += smoothstep(HALF - 42.0, HALF - 4.0, edge) * 95.0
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
            j = 1.0 + 0.12 * rnd.uniform(-jitter, jitter)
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
        # Keep architectural corners and cylinder caps crisp.
        for face in bm.faces:
            face.smooth = True
        for edge in bm.edges:
            if edge.is_manifold and edge.calc_face_angle() > math.radians(54):
                edge.smooth = False
        me = bpy.data.meshes.new(self.name)
        bm.to_mesh(me)
        bm.free()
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
    lanes = [-3.8, -2.8, -2.35, -1.94, -1.48, -.92, -.56, 0, .56, .92, 1.48, 1.94, 2.35, 2.8, 3.8]
    lane_snow = [1, .68, .04, .08, .46, .07, .03, .68, .03, .07, .46, .08, .04, .68, 1]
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
    rng = random.Random(name)
    h = 1 + height_scale * (2.4 + 1.32 * (len(tiers) - 1))
    b.cone((0, 0, h * .48), .24, .018, h * 1.04, 14, "MI_Bark")
    # Ridged branches, drooping tips, snow caught on the upper surfaces.
    for layer in range(13):
        t = layer / 12
        count = 10 - int(t * 5)
        for k in range(count):
            a = layer * 2.4 + math.tau * (k + rng.uniform(-.16, .16)) / count
            axis = Vector((math.cos(a), math.sin(a), 0))
            side = Vector((-axis.y, axis.x, 0))
            base = Vector((0, 0, 1.76 + t * (h - 2) + rng.uniform(-.16, .16)))
            length = tiers[0] * (1 - .9*t) * rng.uniform(.78, 1.08)
            rows, faces, uv = [], [], {}
            for r, lift in [(0, .04), (.43, -.08), (.78, -.26), (1, -.23)]:
                center = base + length * (axis*r + Vector((0, 0, lift + .72*t*r)))
                row = []
                for j in (-1, 0, 1):
                    point = center + length * (side * (.35*j) + Vector((0, 0, -.15*abs(j))))
                    v = b.bm.verts.new(point)
                    uv[v] = (.5 + .496*j, .996 - .992*r)
                    row.append(v)
                if rows:
                    old = rows[-1]
                    for j in range(2):
                        faces.append(b.bm.faces.new((old[j], row[j], row[j+1], old[j+1])))
                rows.append(row)
            b.assign(faces, "MI_Needles", uv_fn=lambda loop: uv[loop.vert])
    return b.finish()


def build_rock():
    b = Builder("SM_Rock")
    faces = b.track(lambda: bmesh.ops.create_icosphere(b.bm, subdivisions=3, radius=1.0))
    for v in b.bm.verts:
        v.co *= 1 + .26 * noise.noise(v.co * 1.8) + .09 * noise.noise(v.co * 5)
        v.co.z *= .69
    b.bm.normal_update()
    b.assign(faces, "MI_Rock", tint=(.42, .44, .48),
             snow=lambda l: smoothstep(.35, .8, l.vert.normal.z) * smoothstep(.03, .38, l.vert.co.z))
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
    b.quad([(-0.6, fy, 0.0), (0.6, fy, 0.0), (0.6, fy, 2.1), (-0.6, fy, 2.1)][::-1], "MI_Door",
           uv_fn=lambda loop: ((loop.vert.co.x + 0.6) / 1.2, loop.vert.co.z / 2.1))
    for cx in (-2.4, 2.4):
        pts = [(cx - 0.7, fy, 1.1), (cx + 0.7, fy, 1.1), (cx + 0.7, fy, 2.2), (cx - 0.7, fy, 2.2)]
        if lit_windows:
            b.quad(pts[::-1], "MI_Glow", tint=(1.0, 0.7, 0.32))
        else:
            b.quad(pts[::-1], "MI_Plain", tint=(0.03, 0.035, 0.05))
    timber = (.29, .23, .19)
    trim = (.68, .61, .48)
    for s in (-1, 1):
        b.box((s*3.94, 0, 1.55), (.19, 6.23, 3.31), "MI_Planks", tint=timber)
        b.box((0, s*3.48, 3.2), (9.13, .18, .27), "MI_Planks", tint=timber)
        b.box((0, s*3.05, .36), (8.05, .15, .27), "MI_Brick")
        b.box((s*.65, 3.08, 1.09), (.115, .18, 2.23), "MI_Planks", tint=trim)
        for end in (-1, 1):
            b.obox((end*4.49, 0, 5.4), (0, -s*32.15), (0, s*2.075, 0),
                   (.17, 4.2, .22), "MI_Planks", tint=trim, snow=snow_above(5.1,5.4))
        for cx in (-2.4, 2.4):
            b.box((cx+s*.728, 3.085, 1.65), (.105, .15, 1.28), "MI_Planks", tint=trim)
            b.box((cx, 3.095, 1.65+s*.59), (1.66, .21, .12), "MI_Planks", tint=trim, snow=.24)
            b.box((cx+s*.236, 3.07, 1.65), (.044, .065, 1.12), "MI_Planks", tint=timber)
            for plank in range(3):
                b.box((cx+s*(.88+.132*plank), 3.07, 1.65), (.125, .085, 1.23), "MI_Planks", tint=timber)
            b.box((cx, 3.08, 1.83+s*.18), (1.43, .075, .042), "MI_Planks", tint=timber)
    b.box((0, 3.17, 2.27), (1.73, .57, .16), "MI_Planks", tint=timber, snow=snow_above(2.26,2.34))
    b.box((.45, 3.085, 1.16), (.21, .09, .045), "MI_Plain", tint=timber)
    b.box((2, -.9, 5.78), (.87, .87, .14), "MI_Brick", snow=snow_above(5.72,5.84))
    ice = random.Random(name)
    for i in range(54):
        length = ice.uniform(.08, .48)
        b.cone((ice.uniform(-4.4,4.4), 3.54, 3.1-length*.5), .003, .032, length, 6,
               "MI_Plain", tint=(.39,.5,.58))
    return b.finish()


def build_car():
    """Нос машины смотрит в +X. Начало координат — центр у земли."""
    b = Builder("SM_Car")
    paint = (0.38, 0.046, 0.021)
    rubber, steel = (.024,.029,.033), (.31,.34,.36)
    def trim(pos, size, color=rubber):
        b.box(pos, size, "MI_Plain", tint=color)

    # Rounded hood and roof, open sight lines from both rows of seats.
    def panel(pos, size, bevel, frost):
        faces = b.box(pos, size, "MI_CarPaint", tint=paint)
        edges = {edge for f in faces for edge in f.edges}
        new = bmesh.ops.bevel(b.bm, geom=list(edges | {v for e in edges for v in e.verts}),
                              offset=bevel, segments=4, affect='EDGES')
        b.assign([f for f in faces if f.is_valid] + list(new["faces"]), "MI_CarPaint",
                 tint=paint, snow=snow_above(*frost))
    panel((0,0,.66), (4.39,1.77,.62), .11, (.95,1.06))
    panel((1.49,0,.953), (1.39,1.73,.13), .058, (.98,1.09))
    panel((-.56,0,1.697), (2.34,1.58,.13), .058, (1.69,1.75))
    trim((.65,0,1.0), (.44,1.63,.15))
    for s in (-1,1):
        for x, angle in [(.72,-29),(-.53,0),(-1.77,16)]:
            b.obox((x,s*.766,1.31),(angle,0),(0,0,0),(.076,.085,.86),"MI_CarPaint",tint=paint)
        trim((-.47,s*.839,.984),(2.94,.047,.053))
        trim((-.57,s*.63,1.788),(2.03,.04,.06))
        for x in (-1.26,.12):
            trim((x,0,1.827),(.053,1.48,.04),steel)
            trim((x-.17,s*.899,.891),(.2,.035,.037),steel)
        trim((.67,s*.94,1.087),(.16,.28,.115))
        trim((.586,s*.957,1.09),(.011,.209,.083),steel)
        for x in (-1.42,1.42):
            y = s*.858
            for radius, extra, depth, color in [(.391,0,.263,rubber),(.245,.136,.024,steel),
                                                (.194,.152,.019,rubber),(.104,.17,.032,steel)]:
                b.cone((x,y+s*extra,.389),radius,radius,depth,36,"MI_Plain",
                       rot=Matrix.Rotation(math.pi/2,4,'X'),tint=color)
            for k in range(8):
                b.obox((x,s*1.028,.389),(45*k,0),(0,0,.14),(.042,.021,.157),"MI_Plain",tint=steel)
        end = s
        trim((end*2.18,0,.476),(.14,1.84,.135))
        trim((end*2.26,0,.503),(.033,1.68,.037),steel)
        trim((-.34,s*.4,1.016),(.16,.48,.32))
        trim((-.34,s*.4,1.213),(.139,.28,.154))
        for y in (.52,.723):
            for r, x, mat, color in [(.102,2.2,"MI_Plain",steel),(.083,2.224,"MI_Glow",(1,.78,.48))]:
                b.cone((x,s*y,.786),r,r,.052,24,mat,rot=Matrix.Rotation(math.pi/2,4,'Y'),tint=color)
    trim((2.204,0,.76),(.038,.827,.298))
    for k in range(6):
        trim((2.23,0,.644+.046*k),(.016,.79,.012),steel)
    # Tinted exterior panes. Backface culling keeps the view clear from every seat.
    glass = (.011, .025, .039)
    for s in (-1, 1):
        pts = [(-1.86, s*.765, .967), (.915, s*.765, .967),
               (.529, s*.765, 1.65), (-1.67, s*.765, 1.65)]
        b.quad(pts[::-1] if s > 0 else pts, "MI_Plain", tint=glass)
        trim((-.47, s*.896, .631), (3.96, .023, .049))
        trim((-.46, s*.909, .645), (3.92, .012, .009), steel)
        trim((-.49, s*.894, .697), (.011, .02, .522))
        for x in (-1.42, 1.42):
            for k in range(-6, 7):
                b.obox((x, s*.893, .39), (k*14, 0), (0, 0, .411),
                       (.115,.115,.052), "MI_Plain", tint=rubber)
        trim((-2.221, s*.66, .776), (.036,.358,.189))
        for k, tint in enumerate(((.65,.013,.005),(.65,.12,.006),(.36,.37,.34))):
            b.box((-2.246, s*(.765-k*.104), .78), (.024,.096,.127), "MI_Glow", tint=tint)
        trim((-2.242, s*.66, .692), (.04,.34,.022),steel)
    for x1, x2, reverse in [(.914,.53,False),(-1.86,-1.67,True)]:
        pts = [(x1,-.765,.966),(x1,.765,.966),(x2,.765,1.65),(x2,-.765,1.65)]
        b.quad(pts[::-1] if reverse else pts, "MI_Plain", tint=glass)
    # Rear spare tyre, steel rim and wheel nuts.
    for x, r, depth, shade in [(-2.258,.366,.196,rubber),(-2.36,.223,.022,steel),
                               (-2.375,.172,.02,rubber),(-2.394,.085,.035,steel)]:
        b.cone((x,0,.858), r,r,depth,40,"MI_Plain",rot=Matrix.Rotation(math.pi/2,4,'Y'),tint=shade)
    for k in range(40):
        b.obox((-2.258,0,.858),(0,k*9),(0,0,.365),(.202,.048,.018),"MI_Plain",tint=rubber)
    for k in range(8):
        b.obox((-2.395,0,.858),(0,k*45),(0,0,.139),(.029,.042,.126),"MI_Plain",tint=steel)
    # Driver's wheel and recessed instrument cluster.
    for k in range(40):
        b.obox((.378, .4, 1.003),(0,9*k),(0,0,.167),(.034,.031,.03),"MI_Plain",tint=rubber)
    trim((.38,.4,1.003),(.057,.317,.034))
    trim((.38,.4,1.003),(.083,.115,.094),steel)
    for y in (.48,.32):
        b.cone((.518,y,1.084),.078,.078,.12,32,"MI_Plain",rot=Matrix.Rotation(math.pi/2,4,'Y'),tint=rubber)
        for k in range(11):
            b.obox((.454,y,1.084),(0,k*24-120),(0,0,.059),(.006,.004,.012),"MI_Glow",tint=(.48,.22,.056))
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
    layout = {"units": "blender_meters", "half": HALF, "probes": probes, "props": {}, "actors": [],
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
    while sum(len(v) for v in pines.values()) < 15000 and tries < 120000:
        tries += 1
        x, y = rnd.uniform(-HALF + 3, HALF - 3), rnd.uniform(-HALF + 3, HALF - 3)
        if not free_spot(x, y, 9.0, 48.0):
            continue
        if meadow(x, y) > 0.28 and abs(y - road_y(x)) > 40.0:
            continue  # поляна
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
    while len(rocks) < 1300 + 18:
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
        mesh_smooth_type='EDGE',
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
    # Replay the original world seed independently of mesh tessellation.
    rnd.seed(SEED)
    for _ in range(17376):
        rnd.random()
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
