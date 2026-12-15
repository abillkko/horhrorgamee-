"""
HORHORGAME — сборка карты в Unreal из ассетов Blender.

Запускается редактором (окно редактора должно быть закрыто):
  UnrealEditor.exe HORHORGAME.uproject -ExecutePythonScript="<путь>/build_map.py" -unattended

Что делает:
  1. Импортирует ArtSource/Export/*.fbx в /Game/Environment/Meshes.
  2. Импортирует ArtSource/Textures/T_*.png (цвет, шероховатость и нормали), создаёт
     мастер-материал M_PS1 (текстура x вершинный цвет, снег по альфе),
     M_PS1_Glow для окон и фар и экземпляры MI_* под каждый слот моделей.
  3. Сам определяет, как оси Blender легли на оси Unreal (по контрольным точкам рельефа).
  4. Создаёт карту /Game/Maps/L_Mountain: рельеф, дорога, ели, камни, дома, машина,
     свет, туман, снегопад и точки появления игроков у машины.
Результат/ошибки пишутся в Saved/build_map_result.txt.
"""

import json
import math
import os
import traceback

import unreal

PROJ = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
EXPORT = os.path.join(PROJ, "ArtSource", "Export")
RESULT = os.path.join(PROJ, "Saved", "build_map_result.txt")
TEX_SRC = os.path.join(PROJ, "ArtSource", "Textures")
ENV_DIR = "/Game/Environment"
MESH_DIR = ENV_DIR + "/Meshes"
TEX_DIR = ENV_DIR + "/Textures"
MI_DIR = ENV_DIR + "/Materials"
MASTER_PATH = ENV_DIR + "/M_PS1"
GLOW_PATH = ENV_DIR + "/M_PS1_Glow"
SNOWFLAKE_PATH = ENV_DIR + "/M_Snowflake"
OLD_MAT_PATH = ENV_DIR + "/M_PS1_VertexColor"
MAP_PATH = "/Game/Maps/L_Mountain"

MESHES = ["SM_Terrain", "SM_Road", "SM_PineA", "SM_PineB", "SM_Rock", "SM_HouseA", "SM_HouseB", "SM_Car",
          "SM_Player", "SM_Skinwalker"]
COMPLEX_COLLISION = {"SM_Terrain", "SM_Road", "SM_PineA", "SM_PineB", "SM_Rock"}

asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
eal = unreal.EditorAssetLibrary
report = []


def log(msg):
    report.append(str(msg))
    unreal.log("HORHOR: " + str(msg))


# ------------------------------------------------------------------ текстуры и материалы

def fresh_asset(path):
    """Удаляет ассет. Если он занят (на него ссылается C++-код) — оставляет, вернёт False."""
    if eal.does_asset_exist(path):
        eal.delete_asset(path)
    return not eal.does_asset_exist(path)


def new_material(name):
    """Чистый материал: пересоздаём, а если удалить не вышло — очищаем от узлов."""
    path = ENV_DIR + "/" + name
    if not fresh_asset(path):
        mat = eal.load_asset(path)
        unreal.MaterialEditingLibrary.delete_all_material_expressions(mat)
        return mat
    return asset_tools.create_asset(name, ENV_DIR, unreal.Material, unreal.MaterialFactoryNew())


def new_material_instance(name):
    path = MI_DIR + "/" + name
    if not fresh_asset(path):
        return eal.load_asset(path)
    return asset_tools.create_asset(name, MI_DIR, unreal.MaterialInstanceConstant,
                                    unreal.MaterialInstanceConstantFactoryNew())


def import_texture(name):
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", os.path.join(TEX_SRC, name + ".png"))
    task.set_editor_property("destination_path", TEX_DIR)
    task.set_editor_property("destination_name", name)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", False)
    asset_tools.import_asset_tasks([task])
    tex = eal.load_asset(TEX_DIR + "/" + name)
    if tex is None:
        raise RuntimeError("Не импортировалась текстура " + name)
    tex.set_editor_property("filter", unreal.TextureFilter.TF_DEFAULT)
    if name.endswith("_N"):
        tex.set_editor_property("srgb", False)
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
    else:
        tex.set_editor_property("srgb", True)
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)
    tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_WORLD)
    eal.save_asset(TEX_DIR + "/" + name)
    return tex


def mark_instanced(mat):
    # В игре движок не может сам включить этот флаг — без него ISM/HISM рисуются серым
    mat.set_editor_property("used_with_instanced_static_meshes", True)


def make_master_material(white, snow, neutral, snow_normal):
    """M_PS1: цвет = lerp(Tex * VertexColor.rgb * 2, SnowTex, 1 - VertexColor.a)"""
    mat = new_material("M_PS1")
    mark_instanced(mat)
    mel = unreal.MaterialEditingLibrary

    tex = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -900, -100)
    tex.set_editor_property("parameter_name", "Tex")
    tex.set_editor_property("texture", white)
    snow_tex = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -900, 250)
    snow_tex.set_editor_property("parameter_name", "SnowTex")
    snow_tex.set_editor_property("texture", snow)
    vc = mel.create_material_expression(mat, unreal.MaterialExpressionVertexColor, -900, 550)

    tint = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -600, 0)
    mel.connect_material_expressions(tex, "RGB", tint, "A")
    mel.connect_material_expressions(vc, "", tint, "B")
    double = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -450, 0)
    mel.connect_material_expressions(tint, "", double, "A")
    double.set_editor_property("const_b", 2.0)

    # Tint — цвет, который игра задаёт на лету (куртки игроков); по умолчанию белый
    tint_param = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -600, 250)
    tint_param.set_editor_property("parameter_name", "Tint")
    tint_param.set_editor_property("default_value", unreal.LinearColor(1.0, 1.0, 1.0, 1.0))
    tinted = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -350, 0)
    mel.connect_material_expressions(double, "", tinted, "A")
    mel.connect_material_expressions(tint_param, "", tinted, "B")

    snow_amount = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -600, 550)
    mel.connect_material_expressions(vc, "A", snow_amount, "")

    blend = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -250, 150)
    mel.connect_material_expressions(tinted, "", blend, "A")
    mel.connect_material_expressions(snow_tex, "RGB", blend, "B")
    mel.connect_material_expressions(snow_amount, "", blend, "Alpha")
    mel.connect_material_property(blend, "", unreal.MaterialProperty.MP_BASE_COLOR)

    def normal_sample(name, texture, y):
        node = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -900, y)
        node.set_editor_property("parameter_name", name)
        node.set_editor_property("texture", texture)
        node.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        return node

    def mix_surface(base, frost, channel, y):
        node = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -250, y)
        for src, port, dst in [(base, channel, "A"), (frost, channel, "B"), (snow_amount, "", "Alpha")]:
            if not mel.connect_material_expressions(src, port, node, dst):
                raise RuntimeError("Invalid material input " + port)
        return node

    normal = mix_surface(normal_sample("NormalTex", neutral, 850),
                         normal_sample("SnowNormal", snow_normal, 1200), "RGB", 850)
    mel.connect_material_property(normal, "", unreal.MaterialProperty.MP_NORMAL)
    rough = mix_surface(tex, snow_tex, "A", 450)
    mel.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)

    mel.recompile_material(mat)
    eal.save_asset(MASTER_PATH)
    return mat


def make_glow_material():
    """M_PS1_Glow: окна и фары светятся своим вершинным цветом."""
    mat = new_material("M_PS1_Glow")
    mark_instanced(mat)
    mel = unreal.MaterialEditingLibrary
    vc = mel.create_material_expression(mat, unreal.MaterialExpressionVertexColor, -600, 0)
    mel.connect_material_property(vc, "", unreal.MaterialProperty.MP_BASE_COLOR)
    boost = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -300, 200)
    mel.connect_material_expressions(vc, "", boost, "A")
    boost.set_editor_property("const_b", 2.0)
    mel.connect_material_property(boost, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.recompile_material(mat)
    eal.save_asset(GLOW_PATH)
    return mat


def make_snowflake_material():
    """M_Snowflake: неосвещаемый бело-голубой — снежинки видны и ночью."""
    mat = new_material("M_Snowflake")
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mark_instanced(mat)
    mel = unreal.MaterialEditingLibrary
    color = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -400, 0)
    color.set_editor_property("constant", unreal.LinearColor(0.75, 0.8, 0.9, 1.0))
    mel.connect_material_property(color, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.recompile_material(mat)
    eal.save_asset(SNOWFLAKE_PATH)
    return mat


def make_foliage(tex):
    mat = new_material("M_Spruce")
    mark_instanced(mat)
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    mat.set_editor_property("opacity_mask_clip_value", 0.31)
    mel = unreal.MaterialEditingLibrary
    sample = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -420, 0)
    sample.set_editor_property("texture", tex)
    mel.connect_material_property(sample, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(sample, "A", unreal.MaterialProperty.MP_OPACITY_MASK)
    mel.recompile_material(mat)
    eal.save_asset(ENV_DIR + "/M_Spruce")
    return mat


def make_materials(layout):
    textures = {name: import_texture(name) for name in sorted(set(layout["materials"].values()))}
    textures["T_Snow"] = import_texture("T_Snow")
    flat = import_texture("T_Flat_N")
    normals = {name: import_texture(name + "_N") for name in textures if name not in ("T_White", "T_Needles")}
    master = make_master_material(textures["T_White"], textures["T_Snow"], flat, normals["T_Snow"])
    glow = make_glow_material()
    mel = unreal.MaterialEditingLibrary
    result = {}
    for mi_name, tex_name in layout["materials"].items():
        if mi_name == "MI_Glow":
            result[mi_name] = glow
            continue
        path = MI_DIR + "/" + mi_name
        mi = new_material_instance(mi_name)
        if mi_name == "MI_Needles":
            mel.set_material_instance_parent(mi, make_foliage(textures[tex_name]))
            eal.save_asset(path)
            result[mi_name] = mi
            continue
        mel.set_material_instance_parent(mi, master)
        mel.set_material_instance_texture_parameter_value(mi, "Tex", textures[tex_name])
        mel.set_material_instance_texture_parameter_value(mi, "NormalTex", normals.get(tex_name, flat))
        eal.save_asset(path)
        result[mi_name] = mi
    for path in (MASTER_PATH, GLOW_PATH):
        if not eal.save_asset(path, only_if_is_dirty=False):
            raise RuntimeError("Не сохранился " + path)
    log("materials: %d, textures: %d" % (len(result), len(textures)))
    return result


# ------------------------------------------------------------------ импорт

def assign_slots(mesh, name, materials, blender_order):
    """Слоты сопоставляются по имени, а если имя не сохранилось — по порядку из Blender."""
    slots = mesh.get_editor_property("static_materials")
    if len(slots) != len(blender_order):
        raise RuntimeError("%s: слотов %d, в Blender %d" % (name, len(slots), len(blender_order)))
    names = []
    for i, slot in enumerate(slots):
        slot_name = str(slot.get_editor_property("material_slot_name"))
        match = next((m for m in materials if slot_name == m or slot_name.startswith(m + "_")), None)
        if match is None:
            match = blender_order[i]
        names.append("%s->%s" % (slot_name, match))
        mesh.set_material(i, materials[match])
    return names


def import_mesh(name, materials, blender_order):
    fresh_asset(MESH_DIR + "/" + name)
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
    mesh = eal.load_asset(MESH_DIR + "/" + name)
    if mesh is None:
        raise RuntimeError("Не импортировался " + name)

    slots = assign_slots(mesh, name, materials, blender_order)
    log("%s slots: %s" % (name, ", ".join(slots)))
    sme = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    if name.startswith(("SM_Pine", "SM_Rock", "SM_House", "SM_Car")):
        opts = unreal.StaticMeshReductionOptions()
        opts.set_editor_property("auto_compute_lod_screen_size", False)
        levels = []
        ratios = (.72, .46) if name.startswith("SM_Pine") else (.49, .2)
        for percent, size in ((1.0, 1.0), (ratios[0], .26), (ratios[1], .095)):
            setting = unreal.StaticMeshReductionSettings()
            setting.set_editor_property("percent_triangles", percent)
            setting.set_editor_property("screen_size", size)
            levels.append(setting)
        opts.set_editor_property("reduction_settings", levels)
        log("%s LODs: %s" % (name, sme.set_lods(mesh, opts)))
    sme.remove_collisions(mesh)
    body = mesh.get_editor_property("body_setup")
    if name in COMPLEX_COLLISION:
        body.set_editor_property("collision_trace_flag", unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
    else:
        sme.add_simple_collisions(mesh, unreal.ScriptingCollisionShapeType.BOX)
    if name == "SM_Terrain":
        mesh.set_editor_property("allow_cpu_access", True)
    eal.save_asset(MESH_DIR + "/" + name)
    return mesh


# ------------------------------------------------------------------ оси Blender -> Unreal

MAPPINGS = []
for swap in (False, True):
    for sx in (1, -1):
        for sy in (1, -1):
            MAPPINGS.append((swap, sx, sy))


def apply_mapping(m, x, y):
    swap, sx, sy = m
    if swap:
        x, y = y, x
    return sx * x, sy * y


def detect_mapping(terrain, probes, half=200.0):
    data = unreal.ProceduralMeshLibrary.get_section_from_static_mesh(terrain, 0, 0)
    verts = data[0]
    max_abs = max(max(abs(v.x), abs(v.y)) for v in verts)
    scale = max_abs / half
    grid = {}
    for v in verts:
        grid[(round(v.x / 10.0), round(v.y / 10.0))] = v.z
    best = None
    for m in MAPPINGS:
        err, hits = 0.0, 0
        for bx, by, bz in probes:
            ux, uy = apply_mapping(m, bx * scale, by * scale)
            z = grid.get((round(ux / 10.0), round(uy / 10.0)))
            if z is not None:
                hits += 1
                err += abs(z - bz * scale)
        score = (-hits, err)
        if best is None or score < best[0]:
            best = (score, m)
    log("scale=%.2f mapping=%s hits=%d err=%.1f verts=%d" % (scale, best[1], -best[0][0], best[0][1], len(verts)))
    if -best[0][0] < len(probes) // 2:
        raise RuntimeError("Не удалось сопоставить оси Blender и Unreal")
    return scale, best[1]


class Placer:
    def __init__(self, scale, mapping):
        self.s = scale
        self.m = mapping

    def loc(self, x, y, z):
        ux, uy = apply_mapping(self.m, x * self.s, y * self.s)
        return unreal.Vector(ux, uy, z * self.s)

    def yaw(self, yaw_deg):
        a = math.radians(yaw_deg)
        dx, dy = apply_mapping(self.m, math.cos(a), math.sin(a))
        return math.degrees(math.atan2(dy, dx))

    def rot(self, yaw_deg, pitch=0.0):
        return unreal.Rotator(roll=0.0, pitch=pitch, yaw=self.yaw(yaw_deg))


# ------------------------------------------------------------------ карта

def spawn(eas, cls, loc, rot=None):
    return eas.spawn_actor_from_class(cls, loc, rot or unreal.Rotator())


def setup_light(comp, intensity, color, radius=None):
    comp.set_mobility(unreal.ComponentMobility.MOVABLE)
    comp.set_intensity(intensity)
    comp.set_light_color(unreal.LinearColor(color[0], color[1], color[2], 1.0))
    if radius is not None:
        comp.set_attenuation_radius(radius)


def build_level(meshes, layout, placer):
    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    if eal.does_asset_exist(MAP_PATH):
        eal.delete_asset(MAP_PATH)
    les.new_level(MAP_PATH)

    origin = unreal.Vector(0, 0, 0)
    for name in ("SM_Terrain", "SM_Road"):
        a = eas.spawn_actor_from_object(meshes[name], origin)
        a.set_actor_label(name.replace("SM_", ""))

    props_cls = unreal.load_class(None, "/Script/HORHORGAME.InstancedProps")
    for name, items in layout["props"].items():
        transforms = []
        for x, y, z, yaw, s in items:
            transforms.append(unreal.Transform(placer.loc(x, y, z), placer.rot(yaw), unreal.Vector(s, s, s)))
        a = spawn(eas, props_cls, origin)
        a.set_actor_label("Props_" + name.replace("SM_", ""))
        a.set_editor_property("mesh", meshes[name])
        a.set_editor_property("instance_transforms", transforms)
        a.rebuild()
        log("%s: %d" % (name, len(transforms)))

    car_cls = unreal.load_class(None, "/Script/HORHORGAME.HorrorCar")
    for item in layout["actors"]:
        loc = placer.loc(item["x"], item["y"], item["z"])
        if item["mesh"] == "SM_Car":
            # Машина, которую можно водить (фары — у неё самой)
            a = spawn(eas, car_cls, loc, placer.rot(item["yaw"]))
            a.set_actor_label("Car")
            continue
        a = eas.spawn_actor_from_object(meshes[item["mesh"]], loc, placer.rot(item["yaw"]))
        a.set_actor_label(item["mesh"].replace("SM_", ""))

    for item in layout["lights"]:
        loc = placer.loc(item["x"], item["y"], item["z"])
        if item["type"] == "spot":
            continue  # фары машины — компоненты HorrorCar
        else:
            a = spawn(eas, unreal.PointLight, loc)
            comp = a.get_component_by_class(unreal.PointLightComponent)
            comp.set_editor_property("intensity_units", unreal.LightUnits.CANDELAS)
            setup_light(comp, item["intensity"], item["color"], item["radius"])
            a.set_actor_label("PorchLight")

    for k, ps in enumerate(layout["player_starts"]):
        a = spawn(eas, unreal.PlayerStart, placer.loc(ps["x"], ps["y"], ps["z"]), placer.rot(ps["yaw"]))
        a.set_actor_label("PlayerStart_%d" % (k + 1))

    # небо, луна, туман
    moon = spawn(eas, unreal.DirectionalLight, unreal.Vector(0, 0, 5000), unreal.Rotator(roll=0, pitch=-18, yaw=-120))
    comp = moon.get_component_by_class(unreal.DirectionalLightComponent)
    setup_light(comp, 3.0, (0.62, 0.72, 1.0))
    comp.set_editor_property("atmosphere_sun_light", True)
    moon.set_actor_label("Moon")

    spawn(eas, unreal.SkyAtmosphere, origin).set_actor_label("SkyAtmosphere")
    sky = spawn(eas, unreal.SkyLight, unreal.Vector(0, 0, 3000))
    comp = sky.get_component_by_class(unreal.SkyLightComponent)
    comp.set_mobility(unreal.ComponentMobility.MOVABLE)
    comp.set_editor_property("real_time_capture", True)
    comp.set_intensity(1.0)
    sky.set_actor_label("SkyLight")

    spawn(eas, unreal.ExponentialHeightFog, unreal.Vector(0, 0, 0)).set_actor_label("Fog")

    # навигация для скинволкера: объём на всю карту, сетка строится в игре (RuntimeGeneration=Dynamic)
    nav = spawn(eas, unreal.NavMeshBoundsVolume, unreal.Vector(0, 0, 0))
    half = layout.get("half", 200.0)
    nav.set_actor_scale3d(unreal.Vector(half * 0.975, half * 0.975, 220.0))
    nav.set_actor_label("NavBounds")

    snow_cls = unreal.load_class(None, "/Script/HORHORGAME.Snowfall")
    snowfall = spawn(eas, snow_cls, origin)
    snowfall.set_actor_label("Snowfall")
    flake_mat = make_snowflake_material()
    snowfall.set_editor_property("flake_material", flake_mat)
    snowfall.get_component_by_class(unreal.InstancedStaticMeshComponent).set_material(0, flake_mat)

    les.save_current_level()


def main():
    try:
        layout = json.load(open(os.path.join(EXPORT, "layout.json"), encoding="utf-8"))
        unreal.SystemLibrary.execute_console_command(None, "Interchange.FeatureFlags.Import.FBX 0")
        fresh_asset(OLD_MAT_PATH)
        materials = make_materials(layout)
        meshes = {name: import_mesh(name, materials, layout["mesh_materials"][name]) for name in MESHES}
        log("imported %d meshes" % len(meshes))
        scale, mapping = detect_mapping(meshes["SM_Terrain"], layout["probes"], layout.get("half", 200.0))
        build_level(meshes, layout, Placer(scale, mapping))
        eal.save_directory("/Game", only_if_is_dirty=False, recursive=True)
        log("BUILD_MAP_OK")
    except Exception:
        log("BUILD_MAP_FAILED\n" + traceback.format_exc())
    finally:
        with open(RESULT, "w", encoding="utf-8") as fh:
            fh.write("\n".join(report))
        unreal.SystemLibrary.quit_editor()


main()
