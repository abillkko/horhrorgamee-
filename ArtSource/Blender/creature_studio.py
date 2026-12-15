"""Editable, joint-parented Blender source scene for the four forest creatures."""
import os
import sys
from pathlib import Path

import bpy
from mathutils import Vector

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import build_characters as cast

bpy.ops.wm.read_factory_settings(use_empty=True)
cast.build_skinwalker()
cast.build_animals()
cast.setup_preview_scene()
scene = bpy.context.scene
scene.name = "Black Pass"
scene.world.color = (.09, .115, .14)
scene.display.shading.show_cavity = True
scene.display.shading.cavity_type = 'BOTH'
scene.display.shading.show_specular_highlight = False
scene.display.shading.background_type = 'WORLD'
sources = {obj.name: obj for obj in cast.PARTS}
for name, x, y in (("Skinwalker", 0, -2.38), ("Deer", .18, -.62),
                   ("Doe", -.19, 1.1), ("Fawn", .39, 2.12)):
    collection = bpy.data.collections.new(name)
    scene.collection.children.link(collection)
    nodes = {}
    pivots = {}
    for joint in cast.RIGS[name]:
        if not joint["mesh"]:
            continue
        key, parent = joint["name"], joint["parent"]
        part = sources[joint["mesh"]].copy()
        collection.objects.link(part)
        part.name = name + " • " + key
        nodes[key] = part
        pivots[key] = Vector(joint["pivot"])
        if parent == -1:
            part.location = pivots[key] + Vector((x, y, 0))
        else:
            part.parent = nodes[parent]
            part.location = pivots[key] - pivots[parent]
        # Mirror mesh data only so that child pivots stay in rig coordinates.
        if joint["mirror"]:
            from mathutils import Matrix
            part.data = part.data.copy()
            part.data.transform(Matrix.Diagonal((1., -1., 1., 1.)))
            part.data.flip_normals()
for obj in cast.PARTS:
    bpy.data.objects.remove(obj, do_unlink=True)

cam = bpy.data.objects.new("Lineup", bpy.data.cameras.new("Portrait lens"))
scene.collection.objects.link(cam)
scene.camera = cam
cam.data.lens = 57
cam.location = (9.85, -4.28, 2.64)
cam.rotation_euler = (Vector((.16,-.10,1.28)) - cam.location).to_track_quat('-Z','Y').to_euler()
for area in bpy.context.screen.areas:
    if area.type == 'VIEW_3D':
        space = area.spaces.active
        space.shading.color_type = 'VERTEX'
        space.shading.show_cavity = True
        space.overlay.show_overlays = False
        space.region_3d.view_perspective = 'CAMERA'
        space.region_3d.view_camera_zoom = 13
bpy.context.preferences.filepaths.save_version = 0
bpy.ops.wm.save_as_mainfile(filepath=str(HERE / "BlackPass_Creatures.blend"), compress=True)

