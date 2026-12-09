"""
Превью персонажей (игрок и скинволкер рядом).
  blender --background --factory-startup --python ArtSource/Blender/preview_characters.py
Картинки: ArtSource/Preview/characters_*.png (не коммитятся).
"""
import os

import bpy
from mathutils import Vector

HERE = os.path.dirname(os.path.abspath(__file__))
exec(open(os.path.join(HERE, "build_assets.py"), encoding="utf-8").read())

OUT = os.path.normpath(os.path.join(HERE, "..", "Preview"))
os.makedirs(OUT, exist_ok=True)
scene = bpy.context.scene
for o in scene.objects:
    o.hide_render = o.name not in ("SM_Player", "SM_Skinwalker")
scene.objects["SM_Player"].location = (0, -0.9, 0)
scene.objects["SM_Skinwalker"].location = (0, 0.9, 0)

scene.render.engine = 'BLENDER_WORKBENCH'
scene.display.shading.light = 'STUDIO'
scene.display.shading.color_type = 'TEXTURE'
scene.display.shading.background_type = 'VIEWPORT'
scene.display.shading.background_color = (0.45, 0.5, 0.6)
scene.render.resolution_x = 800
scene.render.resolution_y = 600

cam_data = bpy.data.cameras.new("cam")
cam = bpy.data.objects.new("cam", cam_data)
scene.collection.objects.link(cam)
scene.camera = cam


def shot(fname, loc, target, lens=35):
    cam.location = Vector(loc)
    cam.rotation_euler = (Vector(target) - Vector(loc)).to_track_quat('-Z', 'Y').to_euler()
    cam_data.lens = lens
    scene.render.filepath = os.path.join(OUT, fname)
    bpy.ops.render.render(write_still=True)


shot("characters_front.png", (5.5, 1.5, 1.6), (0, 0, 1.15))
shot("characters_side.png", (1.0, -6.0, 1.5), (0.2, 0, 1.15))
print("HORHOR_CHAR_PREVIEW_OK")
