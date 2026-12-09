"""
Быстрые превью-рендеры сцены (Workbench, вершинные цвета).
  blender --background --factory-startup --python ArtSource/Blender/preview.py
Картинки: ArtSource/Preview/*.png (не коммитятся).
"""
import json
import math
import os

import bpy
from mathutils import Euler, Vector

HERE = os.path.dirname(os.path.abspath(__file__))
exec(open(os.path.join(HERE, "build_assets.py"), encoding="utf-8").read())

OUT = os.path.normpath(os.path.join(HERE, "..", "Preview"))
os.makedirs(OUT, exist_ok=True)
layout = json.load(open(os.path.join(EXPORT_DIR, "layout.json"), encoding="utf-8"))

scene = bpy.context.scene
objs = {o.name: o for o in scene.objects}


def place(name, x, y, z, yaw, s=1.0):
    src = objs[name]
    inst = bpy.data.objects.new(name + "_i", src.data)
    inst.location = (x, y, z)
    inst.rotation_euler = Euler((0, 0, math.radians(yaw)))
    inst.scale = (s, s, s)
    scene.collection.objects.link(inst)


for name, items in layout["props"].items():
    for x, y, z, yaw, s in items:
        place(name, x, y, z, yaw, s)
for a in layout["actors"]:
    place(a["mesh"], a["x"], a["y"], a["z"], a["yaw"])
for name in ("SM_PineA", "SM_PineB", "SM_Rock", "SM_HouseA", "SM_HouseB", "SM_Car"):
    objs[name].hide_render = True

scene.render.engine = 'BLENDER_WORKBENCH'
scene.display.shading.light = 'STUDIO'
scene.display.shading.color_type = 'TEXTURE'
scene.display.shading.background_type = 'VIEWPORT'
scene.display.shading.background_color = (0.45, 0.5, 0.6)
scene.render.resolution_x = 960
scene.render.resolution_y = 540

cam_data = bpy.data.cameras.new("cam")
cam_data.clip_end = 1000
cam = bpy.data.objects.new("cam", cam_data)
scene.collection.objects.link(cam)
scene.camera = cam


def shot(fname, loc, target, lens=24):
    cam.location = Vector(loc)
    direction = Vector(target) - Vector(loc)
    cam.rotation_euler = direction.to_track_quat('-Z', 'Y').to_euler()
    cam_data.lens = lens
    scene.render.filepath = os.path.join(OUT, fname)
    bpy.ops.render.render(write_still=True)


car = next(a for a in layout["actors"] if a["mesh"] == "SM_Car")
ps = layout["player_starts"][0]
shot("overview.png", (-260, -260, 260), (0, 0, 0), 22)
shot("player_view.png", (ps["x"], ps["y"], ps["z"] + 1.7),
     (ps["x"] + 30 * math.cos(math.radians(ps["yaw"])), ps["y"] + 30 * math.sin(math.radians(ps["yaw"])), ps["z"] + 1.0), 20)
shot("town.png", (TOWN_X - 60, road_y(TOWN_X - 60), road_z(TOWN_X - 60) + 12), (TOWN_X, TOWN_Y, road_z(TOWN_X)), 28)
shot("car.png", (car["x"] + 9, car["y"] - 6, car["z"] + 3), (car["x"], car["y"], car["z"] + 0.8), 30)
print("HORHOR_PREVIEW_OK", OUT)
