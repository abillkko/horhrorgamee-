"""
Импорт частей персонажей и зверей (ArtSource/Export, см. build_characters.py) в /Game/Environment/Meshes.
Материалы берутся уже готовые (MI_* из build_map.py), карта не трогается.
Запуск: ArtSource/Unreal/run_import_characters.ps1 (окно редактора должно быть закрыто).
"""

import json
import os
import traceback

import unreal

PROJ = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
EXPORT = os.path.join(PROJ, "ArtSource", "Export")
RESULT = os.path.join(PROJ, "Saved", "import_characters_result.txt")
MESH_DIR = "/Game/Environment/Meshes"
MI_DIR = "/Game/Environment/Materials"
GLOW_PATH = "/Game/Environment/M_PS1_Glow"

asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
eal = unreal.EditorAssetLibrary
report = []


def log(msg):
    report.append(str(msg))
    unreal.log("HORHOR: " + str(msg))


def load_materials(names):
    result = {}
    for name in names:
        path = GLOW_PATH if name == "MI_Glow" else MI_DIR + "/" + name
        mat = eal.load_asset(path)
        if mat is None:
            raise RuntimeError("Нет материала " + path + " — сначала run_build_map.ps1")
        result[name] = mat
    return result


def import_part(name, materials, order):
    path = MESH_DIR + "/" + name
    if eal.does_asset_exist(path):
        eal.delete_asset(path)
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", os.path.join(EXPORT, name + ".fbx"))
    task.set_editor_property("destination_path", MESH_DIR)
    task.set_editor_property("destination_name", name)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", False)
    ui = unreal.FbxImportUI()
    ui.set_editor_property("import_mesh", True)
    ui.set_editor_property("import_as_skeletal", False)
    ui.set_editor_property("import_materials", False)
    ui.set_editor_property("import_textures", False)
    ui.set_editor_property("import_animations", False)
    ui.set_editor_property("mesh_type_to_import", unreal.FBXImportType.FBXIT_STATIC_MESH)
    sd = ui.get_editor_property("static_mesh_import_data")
    sd.set_editor_property("combine_meshes", True)
    sd.set_editor_property("auto_generate_collision", False)
    sd.set_editor_property("generate_lightmap_u_vs", False)
    sd.set_editor_property("vertex_color_import_option", unreal.VertexColorImportOption.REPLACE)
    sd.set_editor_property("normal_import_method", unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS)
    task.set_editor_property("options", ui)
    asset_tools.import_asset_tasks([task])

    mesh = eal.load_asset(path)
    if mesh is None:
        raise RuntimeError("Не импортировался " + name)
    slots = mesh.get_editor_property("static_materials")
    if len(slots) != len(order):
        raise RuntimeError("%s: слотов %d, в Blender %d" % (name, len(slots), len(order)))
    for i, slot in enumerate(slots):
        slot_name = str(slot.get_editor_property("material_slot_name"))
        match = next((m for m in materials if slot_name == m or slot_name.startswith(m + "_")), order[i])
        mesh.set_material(i, materials[match])
    sme = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    if name.startswith(("SM_Deer_", "SM_Doe_", "SM_Fawn_", "SM_Skinwalker_")):
        options = unreal.StaticMeshReductionOptions()
        options.set_editor_property("auto_compute_lod_screen_size", False)
        levels = []
        # Олени высокополигональные: 4 уровня, упрощение начинается раньше
        steps = ((1., 1.), (.35, .3), (.12, .12), (.04, .045)) if name.startswith(("SM_Deer_", "SM_Doe_", "SM_Fawn_")) \
            else ((1., 1.), (.48, .085), (.22, .032))
        for ratio, size in steps:
            level = unreal.StaticMeshReductionSettings()
            level.set_editor_property("percent_triangles", ratio)
            level.set_editor_property("screen_size", size)
            levels.append(level)
        options.set_editor_property("reduction_settings", levels)
        sme.set_lods(mesh, options)
    sme.remove_collisions(mesh)
    eal.save_asset(path)
    return mesh


def main():
    try:
        unreal.SystemLibrary.execute_console_command(None, "Interchange.FeatureFlags.Import.FBX 0")
        info = json.load(open(os.path.join(EXPORT, "characters.json"), encoding="utf-8"))
        names = sorted({m for mats in info["mesh_materials"].values() for m in mats})
        materials = load_materials(names)
        meshes = {}
        for name, order in info["mesh_materials"].items():
            meshes[name] = import_part(name, materials, order)
        log("imported %d parts" % len(meshes))
        # Проверка осей: левое плечо в Blender уходит в +Y; после импорта ждём -Y
        box = meshes["SM_Skinwalker_UpperArm"].get_bounding_box()
        mid_y = (box.min.y + box.max.y) * 0.5
        log("axis probe: UpperArm bounds y %.1f..%.1f -> %s" % (
            box.min.y, box.max.y, "Y_FLIPPED" if mid_y < 0 else "Y_SAME"))
        log("IMPORT_CHARACTERS_OK")
    except Exception:
        log("IMPORT_CHARACTERS_FAILED\n" + traceback.format_exc())
    finally:
        with open(RESULT, "w", encoding="utf-8") as fh:
            fh.write("\n".join(report))
        unreal.SystemLibrary.quit_editor()


main()
