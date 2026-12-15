"""
HORHORGAME — персонажи и звери из отдельных жёстких частей.

Запуск (без окна):
  blender --background --factory-startup --python ArtSource/Blender/build_characters.py

Что делает:
  * строит игрока (парка, капюшон с мехом, рюкзак), скинволкера (череп оленя, рога,
    рёбра, когти, звериные ноги, плащ из шкуры) и пятерых зверей леса;
  * каждая часть тела — своя модель с началом координат в суставе (бедро, колено, плечо...);
  * экспортирует части в ArtSource/Export/<Имя>.fbx и список слотов в characters.json;
  * пишет Source/HORHORGAME/RigLayout.h — где у кого суставы (игра двигает части кодом);
  * рендерит превью в Saved/CharacterPreview/*.png.

Размеры — в метрах, ось X — вперёд (лицом в +X), Y — влево, Z — вверх, ноги в начале координат.
Цвет вершин: RGB — оттенок (0.5 — без изменений), A — 1 - снег. Как в build_assets.py.
"""

import json
import math
import os
import random
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import build_assets as BA  # noqa: E402

ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
EXPORT_DIR = BA.EXPORT_DIR
RIG_HEADER = os.path.join(ROOT, "Source", "HORHORGAME", "RigLayout.h")
PREVIEW_DIR = os.path.join(ROOT, "Saved", "CharacterPreview")

rnd = random.Random(4242)
V = Vector
NEUTRAL = BA.NEUTRAL
BLACK = (0.02, 0.02, 0.02)


def shade(c, k):
    return (c[0] * k, c[1] * k, c[2] * k)


def mix(a, b, t):
    return tuple(a[i] + (b[i] - a[i]) * t for i in range(3))


def snow_up(amount):
    """Снег на гранях, смотрящих вверх (плечи, капюшон, рюкзак)."""
    return lambda loop: amount if loop.face.normal.z > 0.55 else 0.0


# ------------------------------------------------------------------ части и суставы

RIGS = {}       # имя рига -> список суставов
PARTS = []      # все построенные части (объекты Blender)


def joint(rig, name, parent, pivot, mesh=None, mirror=False):
    RIGS.setdefault(rig, []).append(dict(name=name, parent=parent, pivot=V(pivot), mesh=mesh, mirror=mirror))


def mirror_y(p):
    return V((p[0], -p[1], p[2]))


class Part(BA.Builder):
    """Часть тела: строим в координатах всего тела, на выходе начало координат — в суставе."""

    def __init__(self, name, pivot):
        super().__init__(name)
        self.pivot = V(pivot)

    def paint(self, faces, mat, tint=NEUTRAL, snow=None, jitter=0.0, ao=None, tint_fn=None):
        self.assign(faces, mat, tint=tint, snow=snow, jitter=jitter)
        if ao is None and tint_fn is None:
            return
        for f in faces:
            for loop in f.loops:
                c = loop[self.col]
                rgb = tint_fn(loop.vert.co) if tint_fn else (c[0], c[1], c[2])
                k = ao(loop.vert.co) if ao else 1.0
                loop[self.col] = (rgb[0] * k, rgb[1] * k, rgb[2] * k, c[3])

    def _face(self, verts):
        out = []
        for v in verts:
            if not out or out[-1] is not v:
                out.append(v)
        if len(out) > 1 and out[0] is out[-1]:
            out.pop()
        if len(out) < 3:
            return None
        return self.bm.faces.new(out)

    def loft(self, pts, radii, mat, segs=8, ref=None, caps=(True, True), twist=0.0, **kw):
        """Трубка по точкам с эллиптическим сечением.
        radii[i]: r | (ru, rv) | ((ru_перед, ru_зад), rv); ru — вдоль опорного направления
        (вперёд для вертикальных трубок, вверх для горизонтальных), rv — вбок. r = 0 — острый конец."""
        segs *= 2
        pts = [V(p) for p in pts]
        n = len(pts)
        rings = []
        for i, p in enumerate(pts):
            d = (pts[min(i + 1, n - 1)] - pts[max(i - 1, 0)]).normalized()
            r = V(ref) if ref is not None else (V((1, 0, 0)) if abs(d.z) > 0.7 else V((0, 0, 1)))
            u = r - d * r.dot(d)
            if u.length < 1e-5:
                u = V((0, 1, 0)) - d * d.y
            u.normalize()
            v = d.cross(u)
            rad = radii[i]
            if isinstance(rad, (int, float)):
                ruf = rub = rv = float(rad)
            else:
                ru, rv = rad
                ruf, rub = ru if isinstance(ru, tuple) else (ru, ru)
            if max(ruf, rub, rv) < 1e-6:
                vert = self.bm.verts.new(p)
                rings.append([vert] * segs)
                continue
            ring = []
            for k in range(segs):
                a = 2 * math.pi * (k + 0.5) / segs + twist
                ca, sa = math.cos(a), math.sin(a)
                ring.append(self.bm.verts.new(p + u * ((ruf if ca >= 0 else rub) * ca) + v * (rv * sa)))
            rings.append(ring)
        faces = []
        for i in range(n - 1):
            for k in range(segs):
                f = self._face([rings[i][k], rings[i][(k + 1) % segs], rings[i + 1][(k + 1) % segs], rings[i + 1][k]])
                if f:
                    faces.append(f)
        if caps[0] and len(set(rings[0])) > 2:
            faces.append(self.bm.faces.new(list(reversed(rings[0]))))
        if caps[1] and len(set(rings[-1])) > 2:
            faces.append(self.bm.faces.new(rings[-1]))
        bmesh.ops.recalc_face_normals(self.bm, faces=faces)
        self.paint(faces, mat, **kw)
        return faces

    def blob(self, center, radii, mat, segs=8, rings=6, rot=None, **kw):
        """Эллипсоид."""
        m = (Matrix.Translation(V(center)) @ (rot or Matrix.Identity(4))
             @ Matrix.Diagonal(V((radii[0], radii[1], radii[2], 1.0))))
        faces = self.track(lambda: bmesh.ops.create_uvsphere(
            self.bm, u_segments=segs * 2, v_segments=rings + 3, radius=1.0, matrix=m))
        self.paint(faces, mat, **kw)
        return faces

    def spike(self, base, tip, r, mat, segs=5, **kw):
        return self.loft([base, tip], [r, 0.0], mat, segs=segs, **kw)

    def sheet(self, grid, mat, **kw):
        """Двусторонняя поверхность (плащ из шкуры): grid[строка][столбец] — точки."""
        faces = []
        for side in (0, 1):
            verts = [[self.bm.verts.new(V(p)) for p in row] for row in grid]
            for i in range(len(grid) - 1):
                for j in range(len(grid[i]) - 1):
                    q = [verts[i][j], verts[i][j + 1], verts[i + 1][j + 1], verts[i + 1][j]]
                    faces.append(self.bm.faces.new(q if side == 0 else list(reversed(q))))
        self.paint(faces, mat, **kw)
        return faces

    def finish(self):
        bmesh.ops.translate(self.bm, vec=-self.pivot, verts=list(self.bm.verts))
        obj = super().finish()
        PARTS.append(obj)
        return obj


# ------------------------------------------------------------------ игрок

SKIN = (0.48, 0.34, 0.27)
PANTS = (0.11, 0.115, 0.13)
BOOT = (0.17, 0.11, 0.07)
SOLE = (0.04, 0.035, 0.03)
FUR = (0.52, 0.47, 0.4)
PACK = (0.2, 0.19, 0.11)
ROLL = (0.3, 0.08, 0.06)
SCARF = (0.36, 0.07, 0.06)
MITT = (0.12, 0.12, 0.13)
PARKA_DARK = shade(NEUTRAL, 0.62)


def build_player():
    rig = "Player"
    hips, chest, head = V((0, 0, 0.98)), V((0, 0, 1.06)), V((0.01, 0, 1.53))
    sh, el = V((0, 0.205, 1.45)), V((0.0, 0.237, 1.17))
    hip, knee = V((0, 0.1, 0.93)), V((0.01, 0.1, 0.49))
    joint(rig, "Hips", -1, hips, "SM_Player_Hips")
    joint(rig, "Chest", "Hips", chest, "SM_Player_Chest")
    joint(rig, "Head", "Chest", head, "SM_Player_Head")
    for side, m in (("L", False), ("R", True)):
        f = mirror_y if m else (lambda p: p)
        joint(rig, "UpperArm_" + side, "Chest", f(sh), "SM_Player_UpperArm", m)
        joint(rig, "LowerArm_" + side, "UpperArm_" + side, f(el), "SM_Player_LowerArm", m)
        joint(rig, "Thigh_" + side, "Hips", f(hip), "SM_Player_Thigh", m)
        joint(rig, "Shin_" + side, "Thigh_" + side, f(knee), "SM_Player_Shin", m)

    # Низ парки (полы ниже пояса)
    b = Part("SM_Player_Hips", hips)
    b.loft([(0, 0, 0.82), (0, 0, 0.92), (0, 0, 1.0), (0, 0, 1.08)],
           [((0.165, 0.155), 0.205), ((0.158, 0.148), 0.2), ((0.152, 0.142), 0.195), ((0.15, 0.14), 0.19)],
           "MI_Parka", segs=10, jitter=0.03)
    b.loft([(0, 0, 0.8), (0, 0, 0.845)], [((0.172, 0.162), 0.212)] * 2, "MI_Parka", segs=10, tint=PARKA_DARK)
    b.loft([(0, 0, 0.78), (0, 0, 0.9)], [((0.12, 0.11), 0.17)] * 2, "MI_Plain", segs=8, tint=PANTS)
    b.box((0.168, 0.0, 0.95), (0.012, 0.018, 0.22), "MI_Plain", tint=BLACK)  # молния
    b.finish()

    # Корпус: парка, карманы, лямки, рюкзак со спальником и котелком
    b = Part("SM_Player_Chest", chest)
    b.loft([(0, 0, 1.04), (0, 0, 1.18), (0.005, 0, 1.32), (0, 0, 1.42), (-0.01, 0, 1.49), (0, 0, 1.54)],
           [((0.15, 0.14), 0.195), ((0.165, 0.15), 0.205), ((0.162, 0.15), 0.21), ((0.148, 0.14), 0.205),
            ((0.12, 0.12), 0.17), ((0.08, 0.08), 0.09)],
           "MI_Parka", segs=10, jitter=0.03, snow=snow_up(0.45))
    for s in (-1, 1):
        b.blob((0, s * 0.19, 1.43), (0.085, 0.08, 0.075), "MI_Parka", snow=snow_up(0.5))
        b.box((0.16, s * 0.1, 1.13), (0.03, 0.09, 0.1), "MI_Parka", tint=PARKA_DARK)       # карман
        b.box((0.17, s * 0.1, 1.175), (0.035, 0.095, 0.02), "MI_Parka", tint=shade(NEUTRAL, 0.5))
        b.box((0.163, s * 0.1, 1.3), (0.014, 0.04, 0.24), "MI_Plain", tint=shade(PACK, 0.6))  # лямка
        b.box((0.02, s * 0.11, 1.475), (0.27, 0.045, 0.03), "MI_Plain", tint=shade(PACK, 0.6))
    b.box((0.165, 0.0, 1.28), (0.012, 0.018, 0.44), "MI_Plain", tint=BLACK)
    for i in range(6):
        z = 1.09 + i * .059
        b.blob((.175, 0, z), (.004, .006, .006), "MI_Plain", tint=(.48, .38, .23))
    for side in (-1, 1):
        b.box((.173, side * .1, 1.345), (.008, .041, .025), "MI_Plain", tint=(.72, .74, .65))
        b.loft([(-.235, side * .11, 1.0), (-.235, side * .135, 1.0)], [.065]*2, "MI_Plain", tint=BLACK)
    b.loft([(-0.225, 0, 1.03), (-0.24, 0, 1.2), (-0.235, 0, 1.36), (-0.22, 0, 1.45)],
           [((0.08, 0.09), 0.14), ((0.09, 0.1), 0.15), ((0.085, 0.095), 0.145), ((0.06, 0.07), 0.12)],
           "MI_Plain", segs=8, tint=PACK, jitter=0.05, snow=snow_up(0.6))
    b.box((-0.325, 0, 1.18), (0.04, 0.18, 0.15), "MI_Plain", tint=shade(PACK, 0.8))       # наружный карман
    b.loft([(-0.225, 0, 1.43), (-0.225, 0, 1.47)], [((0.075, 0.085), 0.125)] * 2, "MI_Plain", segs=8,
           tint=shade(PACK, 0.75), snow=snow_up(0.7))                                       # клапан
    b.loft([(-0.235, -0.19, 1.0), (-0.235, 0.19, 1.0)], [0.062, 0.062], "MI_Plain", segs=8, tint=ROLL, jitter=0.05)
    b.loft([(-0.2, 0.16, 1.11), (-0.2, 0.16, 1.2)], [0.042, 0.042], "MI_Plain", segs=8, tint=(0.3, 0.3, 0.32))
    b.finish()

    # Голова: лицо, шарф, капюшон с меховой оторочкой
    b = Part("SM_Player_Head", head)
    b.loft([(0, 0, 1.5), (0, 0, 1.6)], [((0.105, 0.1), 0.1)] * 2, "MI_Plain", segs=10, tint=SCARF, jitter=0.08)
    b.blob((0.04, 0, 1.665), (0.095, 0.085, 0.115), "MI_Plain", segs=10, rings=8, tint=SKIN)
    # Double-lens glacier goggles, seals and knitted face covering.
    for side in (-1, 1):
        for x, size, color in [(0.122, 1, BLACK), (0.134, .84, (.035, .079, .104))]:
            b.blob((x, side * .043, 1.696), (.026, .054 * size, .038 * size),
                   "MI_Plain", tint=color)
        b.blob((.155, side * .043, 1.71), (.002, .026, .003), "MI_Plain", tint=(.35,.49,.56))
    for i in range(5):
        b.blob((.057, 0, 1.57 + i * .02), (.093, .097, .036), "MI_Plain",
               tint=shade(SCARF, .75 + i * .06))
    hood_c, hood_r = V((-0.045, 0, 1.71)), V((0.15, 0.14, 0.165))
    b.blob(hood_c, hood_r, "MI_Parka", segs=10, rings=8, snow=snow_up(0.55))
    b.loft([(-0.17, 0, 1.6), (-0.19, 0, 1.68)], [((0.04, 0.03), 0.07)] * 2, "MI_Parka", segs=6, tint=PARKA_DARK)
    for k in range(14):
        a = 2 * math.pi * k / 14
        y, z = 0.088 * math.cos(a), 1.672 + 0.112 * math.sin(a)
        q = 1 - (y / hood_r.y) ** 2 - ((z - hood_c.z) / hood_r.z) ** 2
        x = hood_c.x + hood_r.x * math.sqrt(max(q, 0.0)) + 0.004
        b.blob((x, y, z), (0.03, 0.032, 0.032), "MI_Plain", segs=6, rings=4, tint=FUR, jitter=0.12)
    b.finish()

    b = Part("SM_Player_UpperArm", sh)
    b.blob((0, 0.215, 1.44), (0.075, 0.072, 0.07), "MI_Parka")
    b.loft([(0, 0.21, 1.47), (0, 0.222, 1.38), (0, 0.232, 1.27), (0, 0.237, 1.16)],
           [(0.07, 0.068), (0.072, 0.068), (0.064, 0.062), (0.058, 0.056)], "MI_Parka", segs=8, jitter=0.03)
    b.finish()

    b = Part("SM_Player_LowerArm", el)
    b.loft([(0, 0.237, 1.19), (0.01, 0.243, 1.05), (0.015, 0.248, 0.95)],
           [(0.06, 0.057), (0.055, 0.053), (0.052, 0.05)], "MI_Parka", segs=8, jitter=0.03)
    b.loft([(0.015, 0.248, 0.965), (0.016, 0.249, 0.93)], [(0.056, 0.054)] * 2, "MI_Parka", segs=8, tint=PARKA_DARK)
    b.blob((0.022, 0.25, 0.875), (0.045, 0.034, 0.062), "MI_Plain", tint=MITT, jitter=0.05)
    b.blob((0.055, 0.226, 0.9), (0.02, 0.018, 0.032), "MI_Plain", tint=MITT)
    b.finish()

    b = Part("SM_Player_Thigh", hip)
    b.loft([(0, 0.1, 0.95), (0.005, 0.1, 0.78), (0.01, 0.1, 0.62), (0.01, 0.1, 0.48)],
           [(0.088, 0.082), (0.084, 0.076), (0.07, 0.066), (0.064, 0.06)], "MI_Plain", segs=8, tint=PANTS, jitter=0.04)
    b.box((0.08, 0.1, 0.7), (0.012, 0.07, 0.09), "MI_Plain", tint=shade(PANTS, 0.7))  # карман
    b.finish()

    b = Part("SM_Player_Shin", knee)
    b.loft([(0.01, 0.1, 0.51), (0.008, 0.1, 0.35), (0.0, 0.1, 0.2)],
           [(0.064, 0.06), (0.058, 0.055), (0.055, 0.052)], "MI_Plain", segs=8, tint=PANTS)
    b.loft([(0.03, 0.1, 0.0), (0.03, 0.1, 0.035), (0.025, 0.1, 0.09), (0.005, 0.1, 0.16), (0, 0.1, 0.23)],
           [((0.14, 0.075), 0.06), ((0.145, 0.08), 0.065), ((0.12, 0.075), 0.062), ((0.075, 0.07), 0.062),
            ((0.07, 0.068), 0.064)], "MI_Plain", segs=8, tint=BOOT, jitter=0.04)
    b.loft([(0.03, 0.1, -0.002), (0.03, 0.1, 0.026)], [((0.15, 0.082), 0.068)] * 2, "MI_Plain", segs=8, tint=SOLE)
    b.loft([(0, 0.1, 0.215), (0, 0.1, 0.265)], [((0.082, 0.078), 0.075)] * 2, "MI_Plain", segs=8, tint=FUR, jitter=0.1)
    for k in range(3):
        b.box((0.1 - k * 0.025, 0.1, 0.08 + k * 0.025), (0.01, 0.07, 0.008), "MI_Plain", tint=(0.5, 0.45, 0.35))
    b.finish()


# ------------------------------------------------------------------ скинволкер

HIDE = (0.4, 0.36, 0.33)     # бледная мёртвая кожа
CLOAK = (0.17, 0.13, 0.1)    # снятая шкура
BONE = (0.66, 0.62, 0.53)
ANTLER = (0.5, 0.44, 0.34)
HOOF = (0.09, 0.08, 0.07)
EYE_GLOW = (0.95, 0.8, 0.45)


def bezier(p0, p1, p2, t):
    return p0 * ((1 - t) ** 2) + p1 * (2 * (1 - t) * t) + p2 * (t * t)


def build_skinwalker():
    rig = "Skinwalker"
    hips, chest = V((0, 0, 1.18)), V((0, 0, 1.26))
    head, jaw = V((0.47, 0, 1.92)), V((0.66, 0, 2.0))
    sh, el = V((0.38, 0.25, 1.83)), V((0.47, 0.3, 1.33))
    hip, knee, hock = V((0, 0.15, 1.12)), V((0.2, 0.16, 0.7)), V((-0.06, 0.16, 0.33))
    joint(rig, "Hips", -1, hips, "SM_Skinwalker_Hips")
    joint(rig, "Chest", "Hips", chest, "SM_Skinwalker_Chest")
    joint(rig, "Head", "Chest", head, "SM_Skinwalker_Head")
    joint(rig, "Jaw", "Head", jaw, "SM_Skinwalker_Jaw")
    for side, m in (("L", False), ("R", True)):
        f = mirror_y if m else (lambda p: p)
        joint(rig, "UpperArm_" + side, "Chest", f(sh), "SM_Skinwalker_UpperArm", m)
        joint(rig, "LowerArm_" + side, "UpperArm_" + side, f(el), "SM_Skinwalker_LowerArm", m)
        joint(rig, "Thigh_" + side, "Hips", f(hip), "SM_Skinwalker_Thigh", m)
        joint(rig, "Shin_" + side, "Thigh_" + side, f(knee), "SM_Skinwalker_Shin", m)
        joint(rig, "Foot_" + side, "Shin_" + side, f(hock), "SM_Skinwalker_Foot", m)

    ao_low = lambda lo, hi: (lambda co: 0.7 + 0.3 * BA.smoothstep(lo, hi, co.z))

    b = Part("SM_Skinwalker_Hips", hips)
    b.loft([(0, 0, 1.03), (0, 0, 1.14), (0, 0, 1.25)],
           [((0.1, 0.11), 0.15), ((0.11, 0.12), 0.165), ((0.09, 0.1), 0.13)], "MI_Skin", segs=8, tint=HIDE, jitter=0.08)
    for s in (-1, 1):
        b.blob((0.05, s * 0.15, 1.2), (0.05, 0.04, 0.035), "MI_Bone", tint=shade(BONE, 0.8))
    b.finish()

    # Корпус: согнутый вперёд хребет, торчащие рёбра, позвонки, плащ из шкуры
    p0, p1, p2 = V((0, 0, 1.26)), V((0.05, 0, 1.62)), V((0.42, 0, 1.88))
    ts = [0.0, 0.15, 0.35, 0.55, 0.75, 0.9, 1.0]
    rads = [((0.085, 0.08), 0.12), ((0.09, 0.09), 0.13), ((0.15, 0.12), 0.18), ((0.16, 0.12), 0.2),
            ((0.13, 0.11), 0.22), ((0.1, 0.1), 0.23), ((0.07, 0.07), 0.12)]
    spine = [bezier(p0, p1, p2, t) for t in ts]

    def frame(t):
        d = (bezier(p0, p1, p2, min(t + 0.02, 1)) - bezier(p0, p1, p2, max(t - 0.02, 0))).normalized()
        u = V((1, 0, 0)) - d * d.x
        u.normalize()
        return bezier(p0, p1, p2, t), u, d.cross(u)

    def radius_at(t):
        for i in range(len(ts) - 1):
            if ts[i] <= t <= ts[i + 1]:
                a = (t - ts[i]) / (ts[i + 1] - ts[i])
                (f0, b0), s0 = rads[i]
                (f1, b1), s1 = rads[i + 1]
                return f0 + (f1 - f0) * a, b0 + (b1 - b0) * a, s0 + (s1 - s0) * a
        return rads[-1][0][0], rads[-1][0][1], rads[-1][1]

    b = Part("SM_Skinwalker_Chest", chest)
    b.loft(spine, rads, "MI_Skin", segs=10, ref=(1, 0, 0), tint=HIDE, jitter=0.08)
    for t in (0.36, 0.45, 0.54, 0.63, 0.72):
        P, u, v = frame(t)
        rf, rb, rs = radius_at(t)
        arc = []
        for k in range(9):
            a = math.radians(-115 + k * 230 / 8)
            rr = (rf if math.cos(a) >= 0 else rb) * 1.04
            arc.append(P + u * (rr * math.cos(a)) + v * (rs * 1.04 * math.sin(a)))
        b.loft(arc, [0.012] * len(arc), "MI_Bone", segs=5, tint=shade(BONE, 0.75))
    for k in range(9):
        t = 0.08 + k * 0.105
        P, u, v = frame(t)
        rf, rb, rs = radius_at(t)
        base = P - u * (rb + 0.002)
        b.spike(base, base - u * 0.055 + (P - p0).normalized() * 0.01, 0.022, "MI_Bone", tint=shade(BONE, 0.85))
    # плащ: от плеч по спине и ниже пояса, рваный край
    cols = 11
    grid = []
    rows_t = [1.0, 0.86, 0.7, 0.54, 0.38, 0.22, 0.06]
    for t in rows_t:
        P, u, v = frame(t)
        rf, rb, rs = radius_at(max(t, 0.0))
        span = 95 if t > 0.8 else 75
        row = []
        for j in range(cols):
            a = math.radians(180 - span + j * 2 * span / (cols - 1))
            rr = (rf if math.cos(a) >= 0 else rb) + 0.035
            row.append(P + u * (rr * math.cos(a)) + v * ((rs + 0.035) * math.sin(a)))
        grid.append(row)
    for k in range(1, 4):
        prev = grid[-1]
        row = []
        for j, p in enumerate(prev):
            out = V((p.x, p.y, 0)) - V((0, 0, 0))
            out = out.normalized() * 0.03 if out.length > 1e-4 else V((0, 0, 0))
            drop = 0.16 + (rnd.uniform(0.0, 0.14) if k == 3 else 0.0)
            row.append(p + out + V((0, 0, -drop)))
        grid.append(row)
    b.sheet(grid, "MI_Skin", tint=CLOAK, jitter=0.18)
    for side in (-1, 1):
        for i in range(15):
            t = .56 + .028*i
            P,u,v = frame(t)
            rf,rb,rs = radius_at(t)
            start = P + v*(side*rs*.9) - u*.03
            tip = start - u*(.12+.055*math.sin(i)) + v*(side*.114) - V((.056,0,.28+.13*math.cos(i*2)))
            b.loft([start, start.lerp(tip,.35)+v*side*.05, tip],
                   [.036,(.029,.048),0],"MI_Skin",segs=4,tint=shade(CLOAK,1+.3*math.sin(i)))
    for j in range(1,cols-1):
        p = grid[-1][j]
        b.loft([grid[-2][j],p,p + V((-.06,.042*math.sin(j),-.1-.085*math.cos(j)))],
               [.028,.017,0],"MI_Skin",segs=4,tint=CLOAK)
    for k in range(7):
        a = math.radians(110 + k * 140 / 6)
        P, u, v = frame(0.93)
        rf, rb, rs = radius_at(0.93)
        c = P + u * ((rb + 0.05) * math.cos(a)) + v * ((rs + 0.04) * math.sin(a))
        b.blob(c, (0.07, 0.07, 0.055), "MI_Skin", segs=6, rings=4, tint=shade(CLOAK, 0.8), jitter=0.2)
    b.finish()

    # Голова: шея, череп оленя, светящиеся глаза, зубы, рога, клочья шкуры
    b = Part("SM_Skinwalker_Head", head)
    b.loft([(0.4, 0, 1.86), (0.5, 0, 1.95), (0.59, 0, 2.03)], [0.065, 0.05, 0.05], "MI_Skin", segs=8, tint=HIDE)
    b.blob((0.62, 0, 2.08), (0.11, 0.085, 0.095), "MI_Bone", segs=10, rings=7, tint=BONE, jitter=0.05)
    b.loft([(0.66, 0, 2.065), (0.76, 0, 2.045), (0.86, 0, 2.005), (0.935, 0, 1.975)],
           [(0.075, 0.068), (0.064, 0.058), (0.05, 0.044), (0.034, 0.03)], "MI_Bone", segs=8, tint=BONE, jitter=0.05)
    # Twin neck tendons and a ragged mane merging into the shoulders.
    for sign in (-1, 1):
        for k in range(5):
            y = sign*(.042+.009*k)
            b.loft([(.408,y*1.55,1.833),(.478,y*1.21,1.925),(.61,y,2.039)],
                   [.019,.009,.016],"MI_Skin",segs=5,tint=shade(HIDE,1+.15*k))
        for i in range(26):
            a = i*2.39996
            p = V((.556+.032*math.cos(a),sign*(.043+.051*abs(math.sin(a))),2.09+.05*math.sin(a)))
            tip = p + V((-.21-.095*math.sin(a),sign*(.09+.055*math.cos(a)), -.2-.14*abs(math.sin(3*a))))
            b.loft([p,p.lerp(tip,.34)+V((-.026,sign*.023,.026)),tip],
                   [.013,(.008,.019),0],"MI_Skin",segs=3,tint=shade(HIDE,.57+.22*math.sin(a)))
    # Broken nasal bridge, orbit rims, dark palate and uneven teeth.
    b.blob((.807, 0, 1.983), (.121,.045,.024), "MI_Plain", tint=(.038,.009,.007))
    for s in (-1, 1):
        b.blob((.933,s*.019,1.992),(.022,.013,.022),"MI_Plain",tint=BLACK)
        b.loft([(.634,s*.055,2.135),(.694,s*.084,2.149),(.75,s*.067,2.117),
                (.79,s*.048,2.075),(.91,s*.029,2.019)],
               [.023,.027,.019,.012,.004],"MI_Bone",ref=(0,0,1),tint=BONE)
        b.loft([(.612,s*.049,2.056),(.67,s*.098,2.052),(.733,s*.081,2.065),(.807,s*.039,2.038)],
               [.024,.017,.012,.005],"MI_Bone",ref=(0,0,1),tint=BONE)
        b.blob((.703,s*.075,2.095),(.046,.028,.041),"MI_Plain",tint=BLACK)
        b.blob((.744,s*.084,2.091),(.009,.009,.014),"MI_Glow",segs=6,rings=5,tint=EYE_GLOW)
        for k in range(10):
            x = .724 + .021*k
            y = s*(.051-.003*k)
            tip = 1.951 - (.049 if k in (1,7) else .011*math.sin(4*k+s))
            b.loft([(x,y,1.987),(x+.004,y,1.966),(x-.008,y*.94,tip)],
                   [.011,.007,0],"MI_Bone",segs=4,tint=BONE)
        # Asymmetric crown with a broken tine and hanging strips of hide.
        beam = [V((x, s*y, z)) for x,y,z in [(.595,.056,2.142),(.545,.126,2.27),
                (.45,.266,2.405),(.382,.40,2.51),(.388,.49,2.655),(.47,.505,2.81 if s>0 else 2.719)]]
        b.loft(beam,[.039,.032,.028,.021,.015,.0 if s>0 else .012],"MI_Bone",ref=(1,0,0),tint=ANTLER)
        # Grooves around the pedicles and forked tips.
        for j in range(7):
            t = .08+j*.062
            p = beam[0].lerp(beam[1],t)
            normal = (beam[1]-beam[0]).normalized()
            r = .042-.001*j
            b.loft([p-normal*.004,p,p+normal*.004],[r-.004,r,r-.004],"MI_Bone",
                   segs=8,tint=shade(ANTLER,.77+.17*math.sin(j)))
        fork = beam[3]
        b.loft([fork,fork+V((-.075,s*.053,.051)),fork+V((-.12,s*.076,.165)),
                fork+V((-.093,s*.08,.275 if s<0 else .213))],
               [.018,.016,.011,0],"MI_Bone",segs=6,tint=ANTLER)
        for i in range(1,5):
            p = beam[i]
            h = .145+.041*math.sin(i*3.5+s)
            b.loft([p,p+V((.084,s*.008,h*.22)),p+V((.129,s*.025,h*.62)),p+V((.165,s*.012,h))],
                   [.021,.015,.009,0],"MI_Bone",segs=5,ref=(0,1,0),tint=ANTLER)
            if (i+s)%3 == 0:
                b.loft([p,p+V((-.08,s*.006,-.168)),p+V((-.074,s*.034,-.3))],
                       [(.015,.012),(.004,.019),0],"MI_Skin",segs=4,tint=CLOAK)
        for k in range(12):
            a = k*2.4
            y = s*(.043+.057*abs(math.sin(a)))
            b.loft([(.597,y,2.145),(.48+.04*math.cos(a),y*1.38,1.992),
                    (.407+.067*math.sin(a),y*1.62,1.75+.145*math.cos(a))],
                   [.019,(.012,.026),0],"MI_Skin",segs=4,tint=shade(CLOAK,.65+.3*math.cos(a)))
    b.finish()

    b = Part("SM_Skinwalker_Jaw", jaw)
    b.loft([(0.64, 0, 2.0), (0.75, 0, 1.97), (0.88, 0, 1.945)],
           [((0.025, 0.025), 0.055), ((0.02, 0.02), 0.045), ((0.015, 0.015), 0.028)], "MI_Bone", segs=6, tint=BONE)
    for s in (-1, 1):
        for x in (.719,.739,.762,.781,.802,.823,.844,.864):
            y = s * (0.038 - (x - 0.74) * 0.12)
            b.spike((x, y, 1.975), (x - 0.003, y, 2.01), 0.008, "MI_Bone", segs=4, tint=BONE)
    b.finish()

    b = Part("SM_Skinwalker_UpperArm", sh)
    b.blob((0.38, 0.26, 1.85), (0.07, 0.07, 0.06), "MI_Skin", tint=HIDE)
    b.loft([(0.38, 0.25, 1.86), (0.4, 0.27, 1.7), (0.44, 0.29, 1.5), (0.47, 0.3, 1.34)],
           [0.07, 0.05, 0.04, 0.045], "MI_Skin", segs=8, ref=(1, 0, 0), tint=HIDE, jitter=0.06)
    b.finish()

    b = Part("SM_Skinwalker_LowerArm", el)
    b.blob((0.465, 0.3, 1.33), (0.045, 0.045, 0.05), "MI_Bone", tint=shade(BONE, 0.7))
    b.loft([(0.47, 0.3, 1.33), (0.51, 0.305, 1.1), (0.55, 0.31, 0.86)], [0.045, 0.04, 0.03], "MI_Skin",
           segs=8, ref=(1, 0, 0), tint=HIDE, ao=ao_low(0.8, 1.3))
    for j in range(6):
        a = math.tau*j/6
        radial = V((math.cos(a),math.sin(a),0))
        b.loft([el+radial*.04,V((.504,.304,1.19))+radial*.054,
                V((.533,.308,.984))+radial*.038,V((.564,.31,.809))+radial*.025],
               [.009,.014,.006,.004],"MI_Skin",segs=4,tint=shade(HIDE,.77+.13*j))
    b.blob((0.565, 0.31, 0.8), (0.03, 0.045, 0.055), "MI_Skin", tint=shade(HIDE, 0.85))
    for dy in (-0.03, -0.01, 0.01, 0.03):
        y = 0.31 + dy
        tip = V((.64+dy, y+dy*1.8, .492+abs(dy)*2))
        b.loft([(.57,y,.77),(.578,y+dy,.665),(.62+dy,y+dy*1.6,.594),tip], [.014,.012,.011,.009],
               "MI_Skin", segs=5, ref=(1, 0, 0), tint=shade(HIDE, 0.8))
        b.loft([tip,tip+V((.058,0,-.032)),tip+V((.097,0,-.013))], [.012,.007,.0], "MI_Bone", segs=5,
               tint=(0.3, 0.28, 0.24))
    b.loft([(0.57, 0.275, 0.79), (0.6, 0.265, 0.72), (0.63, 0.262, 0.68)], [0.012, 0.009, 0.0], "MI_Bone",
           segs=5, tint=(0.3, 0.28, 0.24))
    b.finish()

    b = Part("SM_Skinwalker_Thigh", hip)
    b.loft([(0, 0.15, 1.15), (0.08, 0.155, 0.98), (0.15, 0.16, 0.82), (0.2, 0.16, 0.7)],
           [0.085, 0.085, 0.06, 0.05], "MI_Skin", segs=8, ref=(1, 0, 0), tint=HIDE, jitter=0.06)
    b.finish()

    b = Part("SM_Skinwalker_Shin", knee)
    b.blob((0.2, 0.16, 0.7), (0.05, 0.045, 0.05), "MI_Bone", tint=shade(BONE, 0.7))
    b.loft([(0.2, 0.16, 0.7), (0.1, 0.16, 0.52), (-0.06, 0.16, 0.33)], [0.05, 0.04, 0.035], "MI_Skin", segs=8,
           ref=(1, 0, 0), tint=HIDE)
    b.finish()

    b = Part("SM_Skinwalker_Foot", hock)
    b.blob((-0.06, 0.16, 0.33), (0.04, 0.037, 0.045), "MI_Bone", tint=shade(BONE, 0.7))
    b.loft([(-0.06, 0.16, 0.33), (0.0, 0.16, 0.18), (0.05, 0.16, 0.07)], [0.035, 0.03, 0.03], "MI_Skin",
           segs=8, ref=(1, 0, 0), tint=HIDE, ao=ao_low(0.0, 0.3))
    for s in (-1, 1):
        b.blob((0.08, 0.16 + s * 0.018, 0.035), (0.048, 0.02, 0.04), "MI_Bone", segs=6, rings=5, tint=HOOF)
    b.blob((0.0, 0.16, 0.08), (0.02, 0.02, 0.025), "MI_Bone", segs=5, rings=4, tint=HOOF)
    b.finish()


# ------------------------------------------------------------------ звери

def build_quadruped(name, Q):
    rig = name[3:]
    L, W, H, LEG = Q["len"], Q["w"], Q["h"], Q["leg"]
    fur, belly, legc, dark = Q["fur"], Q["belly"], Q.get("legs", Q["fur"]), Q.get("dark", shade(Q["fur"], 0.4))
    body_z = LEG + H * 0.5 - 0.03
    neck_base = V((L * 0.42, 0, body_z + H * 0.25))
    a = math.radians(Q["neck_ang"])
    ndir = V((math.cos(a), 0, math.sin(a)))
    head_p = neck_base + ndir * Q["neck_len"]
    HL, HW, HH = Q["head"]
    hx, hy = L * 0.38, W * 0.3
    eye = head_p + V((HL * 0.28, HW * 0.4, HH * 0.18))

    joint(rig, "Body", -1, (0, 0, 0), name + "_Body")
    joint(rig, "Neck", "Body", neck_base, name + "_Head")
    joint(rig, "LegFL", "Body", (hx, hy, LEG), name + "_LegF")
    joint(rig, "LegFR", "Body", (hx, -hy, LEG), name + "_LegF")
    joint(rig, "LegBL", "Body", (-hx, hy, LEG), name + "_LegB")
    joint(rig, "LegBR", "Body", (-hx, -hy, LEG), name + "_LegB")
    joint(rig, "Eye_L", "Neck", eye)
    joint(rig, "Eye_R", "Neck", mirror_y(eye))

    belly_z = body_z - H * 0.22

    back = Q.get("back")

    def coat(co):
        c = mix(fur, belly, BA.smoothstep(belly_z + 0.04, belly_z - 0.06, co.z))
        if back:
            c = mix(c, back, BA.smoothstep(body_z + H * 0.25, body_z + H * 0.45, co.z))
        return c

    b = Part(name + "_Body", (0, 0, 0))
    b.loft([(-0.5 * L, 0, body_z + 0.02), (-0.42 * L, 0, body_z + 0.015), (-0.15 * L, 0, body_z),
            (0.2 * L, 0, body_z + 0.01), (0.42 * L, 0, body_z + 0.04), (0.52 * L, 0, body_z + 0.05)],
           [(0.25 * H, 0.25 * W), (0.47 * H, 0.45 * W), (0.5 * H, 0.5 * W), (0.5 * H, 0.48 * W),
            (0.46 * H, 0.42 * W), (0.28 * H, 0.28 * W)], "MI_Plain", segs=10, tint_fn=coat, jitter=0.05)
    for sx in (1, -1):
        for s in (1, -1):
            b.blob((sx * hx * 0.98, s * W * 0.33, LEG + H * 0.32), (0.13 * L, 0.2 * W, 0.34 * H), "MI_Plain",
                   segs=8, rings=6, tint_fn=coat)
    if Q.get("hump"):
        b.blob((0.3 * L, 0, body_z + H * 0.45), (0.22 * L, 0.32 * W, 0.22 * H), "MI_Plain", tint=fur, jitter=0.05)
    if name == "SM_Fawn":
        # Pale, staggered markings following the flank.
        for side in (-1,1):
            for row in range(2):
                for j in range(7):
                    x = L*(-.283+.079*j+.032*row)
                    z = (.116+.173*row+.027*math.cos(j*4))*H
                    y = W*.486*math.sqrt(1-(z/(H*.5))**2)
                    b.blob((x,side*y,body_z+z),(.017,.013,.016),"MI_Plain",segs=4,rings=3,tint=belly)
    Q["tail"](b, V((-0.5 * L, 0, body_z + 0.02)))
    b.finish()

    b = Part(name + "_Head", neck_base)
    nr0, nr1 = Q["neck_r"]
    b.loft([neck_base - ndir * 0.12 * L, neck_base + ndir * (Q["neck_len"] * 0.5), head_p],
           [nr0, ((nr0[0] + nr1[0]) / 2, (nr0[1] + nr1[1]) / 2), nr1], "MI_Plain", segs=8,
           tint=Q.get("neck_tint", fur), jitter=0.05)
    hp = head_p
    b.loft([hp + V((-0.18 * HL, 0, 0.02 * HH)), hp + V((0.2 * HL, 0, 0.04 * HH)), hp + V((0.6 * HL, 0, -0.05 * HH)),
            hp + V((0.95 * HL, 0, -0.18 * HH))],
           [(0.45 * HH, 0.42 * HW), (0.5 * HH, 0.5 * HW), (0.36 * HH, 0.34 * HW), (0.22 * HH, 0.2 * HW)],
           "MI_Plain", segs=8, tint=fur, jitter=0.04,
           tint_fn=lambda co: mix(fur, Q.get("muzzle", fur), BA.smoothstep(hp.x + 0.45 * HL, hp.x + 0.8 * HL, co.x)))
    b.blob(hp + V((0.96 * HL, 0, -0.16 * HH)), (0.06 * HL, 0.16 * HW, 0.14 * HH), "MI_Plain", segs=6, rings=4,
           tint=BLACK)
    for s in (-1, 1):
        e = hp + V((HL * 0.28, s * HW * 0.4, HH * 0.18))
        b.blob(e, (max(0.012, 0.07 * HW),) * 3, "MI_Plain", segs=6, rings=4, tint=BLACK)
    if name in ("SM_Deer","SM_Doe","SM_Fawn"):
        for side in (-1,1):
            p = hp+V((-.05*HL,side*.35*HW,.3*HH))
            reach = .114 if name=="SM_Fawn" else .14
            b.loft([p,p+V((.012,side*reach*.57,reach*.25)),p+V((0,side*reach,reach*.49))],
                   [.006,(.012,.026),0],"MI_Plain",segs=6,ref=(1,0,0),tint=(.26,.132,.085))
            b.blob(hp+V((.987*HL,side*HW*.094,-.109*HH)),(.008,.009,.006),
                   "MI_Plain",segs=4,rings=3,tint=(.012,.008,.005))
    if name in ("SM_Deer","SM_Doe"):
        b.loft([neck_base + V((.1,0,-.048)), hp + V((.056,0,-.097)), hp+V((.194,0,-.078))],
               [(.052,.069),(.042,.06),(.016,.029)],"MI_Plain",tint=(.74,.63,.47))
        for side in (-1,1):
            eye = hp + V((HL*.28,side*HW*.4,HH*.18))
            b.blob(eye+V((-.009,side*.001,.016)),(.039,.016,.011),"MI_Plain",tint=(.69,.55,.36))
            b.blob(eye+V((.005,side*.011,.004)),(.004,.003,.004),"MI_Plain",segs=4,rings=3,tint=(.8,.84,.78))
            b.loft([hp+V((.07,side*.061,-.04)), hp+V((.176,side*.049,-.052)), hp+V((.302,side*.031,-.061))],
                   [.02,.014,.006],"MI_Plain",tint=shade(fur,.48))
    Q["ears"](b, hp, HL, HW, HH)
    if Q.get("antlers"):
        Q["antlers"](b, hp, HL, HW, HH)
    b.finish()

    r = Q["leg_d"] * 0.5
    hoof_tint = Q.get("hoof", dark)
    paw = Q.get("paw", False)
    leg_tint = (lambda co: mix(legc, fur, BA.smoothstep(LEG * 0.45, LEG * 0.75, co.z))) if Q.get("legs") else None

    b = Part(name + "_LegF", (hx, hy, LEG))
    o = V((hx, hy, LEG))
    b.loft([o + V((0, 0, 0.06)), o + V((0.01, 0, -0.32 * LEG)), o + V((-0.005, 0, -0.55 * LEG)),
            o + V((0.015, 0, -0.9 * LEG)), o + V((0.03, 0, -LEG + 0.035))],
           [(1.7 * r, 1.3 * r), (1.15 * r, 1.0 * r), (0.85 * r, 0.8 * r), (0.7 * r, 0.65 * r), (0.75 * r, 0.7 * r)],
           "MI_Plain", segs=7, tint=fur if leg_tint is None else NEUTRAL, tint_fn=leg_tint)
    b.blob(o + V((0.04 if paw else 0.03, 0, -LEG + 0.03)), (1.4 * r if paw else 1.1 * r, 0.95 * r, 0.75 * r),
           "MI_Plain" if paw else "MI_Bone", segs=6, rings=4, tint=hoof_tint)
    b.finish()

    b = Part(name + "_LegB", (-hx, hy, LEG))
    o = V((-hx, hy, LEG))
    b.loft([o + V((0.02, 0, 0.08)), o + V((-0.06 * LEG, 0, -0.28 * LEG)), o + V((-0.13 * LEG, 0, -0.5 * LEG)),
            o + V((-0.06 * LEG, 0, -0.86 * LEG)), o + V((0.0, 0, -LEG + 0.035))],
           [(2.1 * r, 1.5 * r), (1.5 * r, 1.15 * r), (0.8 * r, 0.75 * r), (0.68 * r, 0.62 * r), (0.75 * r, 0.7 * r)],
           "MI_Plain", segs=7, ref=(1, 0, 0), tint=fur if leg_tint is None else NEUTRAL, tint_fn=leg_tint)
    b.blob(o + V((0.03 if paw else 0.02, 0, -LEG + 0.03)), (1.4 * r if paw else 1.1 * r, 0.95 * r, 0.75 * r),
           "MI_Plain" if paw else "MI_Bone", segs=6, rings=4, tint=hoof_tint)
    b.finish()


def antler_branch(b, base, s, scale, tines, tint):
    beam = [base, base + V((-0.04, s * 0.06, 0.12)) * scale, base + V((-0.07, s * 0.12, 0.26)) * scale,
            base + V((-0.05, s * 0.16, 0.4)) * scale, base + V((0.0, s * 0.17, 0.5)) * scale]
    beam = [beam[0]] + [base + (p - base) for p in beam[1:]]
    b.loft(beam, [0.022 * scale, 0.019 * scale, 0.016 * scale, 0.012 * scale, 0.0], "MI_Bone", segs=5, tint=tint)
    for i in tines:
        p = beam[i]
        b.loft([p, p + V((0.07, s * 0.01, 0.07)) * scale, p + V((0.11, s * 0.015, 0.15)) * scale],
               [0.011 * scale, 0.007 * scale, 0.0], "MI_Bone", segs=4, tint=tint)


def tail_cone(length, ang, r, tint, tip=None):
    def make(b, rump):
        a = math.radians(ang)
        d = V((-math.cos(a), 0, -math.sin(a)))
        pts = [rump + V((0.03, 0, 0)), rump + d * (length * 0.4), rump + d * (length * 0.8), rump + d * length]
        b.loft(pts, [r * 0.6, r, r * 0.8, 0.0], "MI_Plain", segs=7, ref=(0, 0, 1), tint=tint, jitter=0.06)
        if tip:
            b.blob(rump + d * (length * 0.9), (r * 0.6, r * 0.6, r * 0.6), "MI_Plain", segs=6, rings=4, tint=tip)
    return make


def ears_pointed(size, tint, inner=None, spread=20):
    def make(b, hp, HL, HW, HH):
        for s in (-1, 1):
            base = hp + V((-0.02 * HL, s * 0.3 * HW, 0.38 * HH))
            tip = base + V((-0.15 * size, s * size * math.sin(math.radians(spread)), size))
            b.loft([base, base + (tip - base) * 0.5, tip], [((0.25 * size, 0.18 * size), 0.35 * size),
                                                          ((0.15 * size, 0.1 * size), 0.25 * size), 0.0],
                   "MI_Plain", segs=6, tint=tint)
    return make


def ears_wide(size, tint):
    def make(b, hp, HL, HW, HH):
        for s in (-1, 1):
            base = hp + V((-0.05 * HL, s * 0.35 * HW, 0.3 * HH))
            b.blob(base + V((-0.02, s * size * 0.55, size * 0.25)), (size * 0.3, size * 0.6, size * 0.16), "MI_Plain",
                   segs=6, rings=4, rot=Matrix.Rotation(math.radians(s * -25), 4, 'X'), tint=tint)
    return make


def build_animals():
    deer_fur = (0.44, 0.29, 0.17)

    def deer_antlers(b, hp, HL, HW, HH):
        for s in (-1, 1):
            antler_branch(b, hp + V((0.0, s * 0.05, 0.4 * HH)), s, 1.13 if s>0 else 1.06, (1, 2, 3), (0.72, 0.65, 0.52))

    def deer_tail(b, rump):
        b.blob(rump + V((-0.01, 0, 0.0)), (0.05, 0.1, 0.11), "MI_Plain", segs=6, rings=4, tint=(0.85, 0.82, 0.76))
        b.blob(rump + V((-0.03, 0, 0.04)), (0.04, 0.035, 0.07), "MI_Plain", segs=6, rings=4, tint=deer_fur)

    stag = dict(
        len=1.05, w=0.38, h=0.44, leg=0.78, leg_d=0.075, neck_len=0.52, neck_ang=60, neck_r=((0.13, 0.11), (0.08, 0.07)),
        head=(0.34, 0.17, 0.19), fur=deer_fur, belly=(0.82, 0.76, 0.66), muzzle=(0.3, 0.2, 0.13),
        ears=ears_wide(0.14, deer_fur), antlers=deer_antlers, tail=deer_tail, hoof=(0.1, 0.08, 0.06),
        back=shade(deer_fur, 0.8), legs=(.214,.13,.079))
    build_quadruped("SM_Deer", stag)
    doe = dict(stag, len=.98, w=.33, h=.392, leg=.746, leg_d=.064, neck_ang=55, neck_len=.491,
               neck_r=((.113,.092),(.069,.064)),head=(.30,.157,.178), fur=(.49,.32,.205),
               antlers=None, ears=ears_wide(.155,(.45,.291,.178)))
    build_quadruped("SM_Doe", doe)
    build_quadruped("SM_Fawn", dict(doe,len=.724,w=.26,h=.313,leg=.573,leg_d=.053,
                    neck_len=.316, neck_r=((.084,.067),(.058,.053)),head=(.209,.133,.157),
                    fur=(.62,.338,.156),back=(.43,.211,.078),ears=ears_wide(.121,(.55,.32,.178))))

    elk_fur = (0.27, 0.19, 0.12)

    def elk_antlers(b, hp, HL, HW, HH):
        for s in (-1, 1):
            base = hp + V((-0.02, s * 0.07, 0.42 * HH))
            beam = [base, base + V((0.0, s * 0.18, 0.1)), base + V((-0.05, s * 0.36, 0.2))]
            b.loft(beam, [0.035, 0.03, 0.025], "MI_Bone", segs=6, tint=(0.66, 0.6, 0.46))
            palm = base + V((-0.04, s * 0.43, 0.24))
            b.blob(palm, (0.17, 0.15, 0.04), "MI_Bone", segs=8, rings=4,
                   rot=Matrix.Rotation(math.radians(s * -35), 4, 'X'), tint=(0.66, 0.6, 0.46), jitter=0.05)
            for k in range(5):
                a = math.radians(-60 + k * 30)
                p = palm + V((0.17 * math.cos(a) * 0.9, s * 0.1 * math.sin(a + 1.2), 0.12 + 0.05 * math.sin(a)))
                b.spike(p, p + V((0.04 * math.cos(a), s * 0.05, 0.12)), 0.022, "MI_Bone", segs=4, tint=(0.66, 0.6, 0.46))

    def elk_ears(b, hp, HL, HW, HH):
        ears_wide(0.16, elk_fur)(b, hp, HL, HW, HH)
        b.blob(hp + V((0.82 * HL, 0, -0.05 * HH)), (0.2 * HL, 0.26 * HW, 0.28 * HH), "MI_Plain", tint=elk_fur)  # нос
        b.loft([hp + V((0.2 * HL, 0, -0.4 * HH)), hp + V((0.15 * HL, 0, -0.9 * HH))], [(0.04, 0.03), 0.0],
               "MI_Plain", segs=5, tint=shade(elk_fur, 0.6))  # «серьга» под горлом

    build_quadruped("SM_Elk", dict(
        len=1.65, w=0.58, h=0.78, leg=1.12, leg_d=0.12, neck_len=0.5, neck_ang=35, neck_r=((0.24, 0.2), (0.15, 0.12)),
        head=(0.58, 0.25, 0.3), fur=elk_fur, belly=shade(elk_fur, 0.6), legs=(0.42, 0.36, 0.28),
        neck_tint=shade(elk_fur, 0.65), muzzle=shade(elk_fur, 0.7), hump=True,
        ears=elk_ears, antlers=elk_antlers, tail=tail_cone(0.1, 70, 0.04, elk_fur), hoof=(0.08, 0.07, 0.06)))

    wolf_fur = (0.4, 0.39, 0.4)

    def wolf_ears(b, hp, HL, HW, HH):
        ears_pointed(0.085, shade(wolf_fur, 0.8))(b, hp, HL, HW, HH)
        for k in range(5):
            a = math.radians(-60 + k * 30)
            b.blob(hp + V((-0.12, 0.09 * math.sin(a), -0.02 + 0.06 * math.cos(a))), (0.07, 0.06, 0.07), "MI_Plain",
                   segs=6, rings=4, tint=shade(wolf_fur, 1.15), jitter=0.12)  # грива-воротник

    build_quadruped("SM_Wolf", dict(
        len=0.92, w=0.27, h=0.32, leg=0.52, leg_d=0.065, neck_len=0.24, neck_ang=25, neck_r=((0.12, 0.1), (0.08, 0.075)),
        head=(0.3, 0.17, 0.17), fur=wolf_fur, belly=(0.66, 0.64, 0.6), muzzle=(0.62, 0.6, 0.56),
        back=(0.2, 0.19, 0.19), ears=wolf_ears, tail=tail_cone(0.45, 55, 0.06, wolf_fur, tip=(0.08, 0.08, 0.08)),
        paw=True, hoof=shade(wolf_fur, 0.6)))

    fox_fur = (0.82, 0.38, 0.12)
    build_quadruped("SM_Fox", dict(
        len=0.56, w=0.18, h=0.2, leg=0.28, leg_d=0.04, neck_len=0.12, neck_ang=30, neck_r=((0.08, 0.07), (0.055, 0.05)),
        head=(0.2, 0.14, 0.13), fur=fox_fur, belly=(0.94, 0.9, 0.84), muzzle=(0.94, 0.9, 0.84),
        legs=(0.06, 0.05, 0.04), ears=ears_pointed(0.075, fox_fur, spread=15),
        tail=tail_cone(0.42, 20, 0.07, fox_fur, tip=(0.95, 0.93, 0.9)), paw=True, hoof=(0.05, 0.04, 0.035)))

    build_rabbit()


def build_rabbit():
    rig = "Rabbit"
    fur, dark = (0.88, 0.88, 0.9), (0.06, 0.06, 0.06)
    neck = V((0.12, 0, 0.24))
    joint(rig, "Body", -1, (0, 0, 0), "SM_Rabbit_Body")
    joint(rig, "Neck", "Body", neck, "SM_Rabbit_Head")
    joint(rig, "LegFL", "Body", (0.1, 0.045, 0.1), "SM_Rabbit_LegF")
    joint(rig, "LegFR", "Body", (0.1, -0.045, 0.1), "SM_Rabbit_LegF")
    joint(rig, "LegBL", "Body", (-0.08, 0.075, 0.1), "SM_Rabbit_LegB")
    joint(rig, "LegBR", "Body", (-0.08, -0.075, 0.1), "SM_Rabbit_LegB")
    eye = neck + V((0.075, 0.048, 0.05))
    joint(rig, "Eye_L", "Neck", eye)
    joint(rig, "Eye_R", "Neck", mirror_y(eye))

    b = Part("SM_Rabbit_Body", (0, 0, 0))
    b.loft([(-0.19, 0, 0.17), (-0.15, 0, 0.18), (-0.04, 0, 0.18), (0.08, 0, 0.19), (0.14, 0, 0.21)],
           [(0.05, 0.05), (0.1, 0.1), (0.11, 0.105), (0.09, 0.085), (0.05, 0.05)], "MI_Plain", segs=8, tint=fur,
           jitter=0.04)
    b.blob((-0.19, 0, 0.2), (0.04, 0.045, 0.045), "MI_Plain", segs=6, rings=4, tint=(1, 1, 1))
    b.finish()

    b = Part("SM_Rabbit_Head", neck)
    b.blob(neck + V((0.04, 0, 0.03)), (0.075, 0.06, 0.065), "MI_Plain", segs=8, rings=6, tint=fur)
    b.blob(neck + V((0.1, 0, 0.015)), (0.03, 0.035, 0.03), "MI_Plain", segs=6, rings=4, tint=fur)
    b.blob(neck + V((0.128, 0, 0.022)), (0.008, 0.012, 0.008), "MI_Plain", segs=5, rings=3, tint=(0.4, 0.25, 0.25))
    for s in (-1, 1):
        b.blob(neck + V((0.075, s * 0.048, 0.05)), (0.012, 0.012, 0.012), "MI_Plain", segs=5, rings=3, tint=BLACK)
        base = neck + V((0.0, s * 0.03, 0.08))
        b.loft([base, base + V((-0.03, s * 0.015, 0.09)), base + V((-0.05, s * 0.025, 0.17)),
                base + V((-0.055, s * 0.027, 0.19))],
               [((0.012, 0.012), 0.022), ((0.012, 0.012), 0.028), ((0.01, 0.01), 0.018), 0.0], "MI_Plain", segs=6,
               tint=fur, tint_fn=lambda co, b0=base: mix(fur, dark, BA.smoothstep(b0.z + 0.13, b0.z + 0.16, co.z)))
    b.finish()

    b = Part("SM_Rabbit_LegF", (0.1, 0.045, 0.1))
    o = V((0.1, 0.045, 0.1))
    b.loft([o + V((0, 0, 0.03)), o + V((0.01, 0, -0.06)), o + V((0.02, 0, -0.095))], [0.02, 0.015, 0.016],
           "MI_Plain", segs=6, tint=fur)
    b.finish()

    b = Part("SM_Rabbit_LegB", (-0.08, 0.075, 0.1))
    o = V((-0.08, 0.075, 0.1))
    b.blob(o + V((0.0, 0, 0.02)), (0.06, 0.03, 0.06), "MI_Plain", segs=6, rings=5, tint=fur)
    b.loft([o + V((-0.04, 0, -0.06)), o + V((0.03, 0, -0.085)), o + V((0.08, 0, -0.09))],
           [((0.012, 0.012), 0.025), ((0.012, 0.012), 0.025), 0.0], "MI_Plain", segs=6, ref=(0, 0, 1), tint=fur)
    b.finish()


# ------------------------------------------------------------------ вывод

def write_rig_header():
    """RigLayout.h: суставы в сантиметрах Unreal (Y из Blender — с обратным знаком)."""
    lines = [
        "#pragma once",
        "",
        "// Сгенерировано ArtSource/Blender/build_characters.py — не править руками.",
        "// Суставы персонажей: смещение от родителя в см (оси Unreal), модель части и зеркальность.",
        "",
        '#include "CoreMinimal.h"',
        "",
        "struct FRigJointDesc",
        "{",
        "\tconst TCHAR* Name;",
        "\tint32 Parent;",
        "\tfloat X, Y, Z;",
        "\tconst TCHAR* Mesh;",
        "\tbool bMirror;",
        "};",
        "",
        "namespace RigLayout",
        "{",
    ]
    for rig, joints in RIGS.items():
        names = [j["name"] for j in joints]
        lines.append("\tinline const FRigJointDesc %s[] = {" % rig)
        for j in joints:
            parent = names.index(j["parent"]) if j["parent"] != -1 else -1
            base = joints[parent]["pivot"] if parent >= 0 else V((0, 0, 0))
            d = (j["pivot"] - base) * 100.0
            mesh = 'TEXT("%s")' % j["mesh"] if j["mesh"] else "nullptr"
            lines.append('\t\t{ TEXT("%s"), %d, %.2ff, %.2ff, %.2ff, %s, %s },' % (
                j["name"], parent, d.x, -d.y, d.z, mesh, "true" if j["mirror"] else "false"))
        lines.append("\t};")
    lines += ["}", ""]
    with open(RIG_HEADER, "w", encoding="utf-8-sig", newline="\r\n") as fh:
        fh.write("\n".join(lines))


def setup_preview_scene():
    scene = bpy.context.scene
    scene.render.engine = 'BLENDER_WORKBENCH'
    scene.display.shading.light = 'STUDIO'
    scene.display.shading.color_type = 'VERTEX'
    scene.display.shading.show_cavity = False
    scene.render.resolution_x, scene.render.resolution_y = 1400, 800
    scene.render.film_transparent = False
    world = bpy.data.worlds.new("W")
    scene.world = world
    world.color = (0.25, 0.27, 0.3)


def place_rig(rig, offset, tint_parka=None):
    """Копии частей на местах суставов — только для превью."""
    joints = RIGS[rig]
    objs = {o.name: o for o in PARTS}
    for j in joints:
        if not j["mesh"]:
            continue
        src = objs[j["mesh"]]
        o = src.copy()
        o.hide_render = False
        bpy.context.scene.collection.objects.link(o)
        o.location = j["pivot"] + V(offset)
        if j["mirror"]:
            o.scale = (1, -1, 1)


def render(path, cam_loc, target, lens=50):
    cam_data = bpy.data.cameras.new("Cam")
    cam_data.lens = lens
    cam = bpy.data.objects.new("Cam", cam_data)
    bpy.context.scene.collection.objects.link(cam)
    cam.location = cam_loc
    direction = V(target) - V(cam_loc)
    cam.rotation_euler = direction.to_track_quat('-Z', 'Y').to_euler()
    bpy.context.scene.camera = cam
    bpy.context.scene.render.filepath = path
    bpy.ops.render.render(write_still=True)


def main():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    os.makedirs(EXPORT_DIR, exist_ok=True)
    build_player()
    build_skinwalker()
    build_animals()
    for obj in PARTS:
        BA.export(obj)
    info = {"mesh_materials": {o.name: [m.name for m in o.data.materials] for o in PARTS},
            "materials": {name: tex for name, (tex, _) in BA.MATERIALS.items()}}
    with open(os.path.join(EXPORT_DIR, "characters.json"), "w", encoding="utf-8") as fh:
        json.dump(info, fh, indent=1)
    write_rig_header()
    tris = {o.name: sum(len(p.vertices) - 2 for p in o.data.polygons) for o in PARTS}

    # Превью: каждый персонаж отдельно спереди-сбоку и в профиль
    os.makedirs(PREVIEW_DIR, exist_ok=True)
    for o in PARTS:
        o.hide_render = True
    setup_preview_scene()

    def clear():
        for o in list(bpy.context.scene.collection.objects):
            if o.type in ('MESH', 'CAMERA') and o not in PARTS:
                bpy.data.objects.remove(o)

    shots = [
        ("Player", "player", [((3.2, -1.9, 1.3), (0, 0, 0.92), 30), ((0.2, 3.8, 1.1), (0, 0, 0.92), 30),
                              ((-3.0, -1.8, 1.5), (0, 0, 0.95), 30)]),
        ("Skinwalker", "skinwalker", [((3.8, -2.6, 1.6), (0.25, 0, 1.25), 26), ((0.3, 4.6, 1.4), (0.25, 0, 1.25), 26),
                                      ((1.7, -0.7, 2.15), (0.7, 0, 2.08), 40)]),
    ]
    for rig, tag, cams in shots:
        clear()
        place_rig(rig, (0, 0, 0))
        for i, (loc, target, lens) in enumerate(cams):
            render(os.path.join(PREVIEW_DIR, "%s_%d.png" % (tag, i)), loc, target, lens)
    clear()
    xs = 0.0
    for rig, gap in (("Rabbit", 0.6), ("Fox", 0.9), ("Wolf", 1.3), ("Deer", 1.6), ("Elk", 2.2)):
        place_rig(rig, (0, xs, 0))
        xs -= gap
    render(os.path.join(PREVIEW_DIR, "animals_0.png"), (7.5, -6.0, 2.6), (0, -3.0, 0.9), 32)
    render(os.path.join(PREVIEW_DIR, "animals_1.png"), (0.0, 4.5, 1.2), (0.0, -3.0, 0.7), 28)
    print("HORHOR_CHARACTERS_OK", len(PARTS), "parts, tris:", sum(tris.values()), tris)


if __name__ == "__main__":
    main()
