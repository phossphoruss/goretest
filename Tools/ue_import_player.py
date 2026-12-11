"""Imports the player meshes made by Tools/blender/add_hands.py into Unreal (run inside the editor's Python).

  SK_Player       full body (hands with 2 fingers + thumb, finger and grip bones) -> replaces the old one, same skeleton
  SK_PlayerArms   arms only, same skeleton (first-person view)
  SM_Gore_hand_l/r  severed-hand pieces

Material slots keep the existing materials (Material = skin texture, Material_001).
Run:  python3 Tools/ue_mcp.py py "exec(open(unreal.Paths.project_dir() + 'Tools/ue_import_player.py').read())"
"""
import unreal

PROJ = unreal.Paths.project_dir()
SRC = PROJ + "Art/Character/"
DST = "/Game/Bloodbath/Characters/Player"
SKEL = DST + "/SK_Player_Skeleton"
log = []


def fbx_task(fbx, dest, name, skeletal, skeleton=None):
    t = unreal.AssetImportTask()
    t.filename = fbx
    t.destination_path = dest
    t.destination_name = name
    t.replace_existing = True
    t.automated = True
    t.save = True
    o = unreal.FbxImportUI()
    o.import_materials = False
    o.import_textures = False
    o.import_animations = False
    o.import_as_skeletal = skeletal
    o.import_mesh = True
    if skeletal:
        o.mesh_type_to_import = unreal.FBXImportType.FBXIT_SKELETAL_MESH
        if skeleton:
            o.skeleton = skeleton
        o.skeletal_mesh_import_data.set_editor_property("import_morph_targets", False)
        o.skeletal_mesh_import_data.set_editor_property("update_skeleton_reference_pose", True)
        o.skeletal_mesh_import_data.set_editor_property("use_t0_as_ref_pose", False)
        o.skeletal_mesh_import_data.set_editor_property("normal_import_method", unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS)
    else:
        o.mesh_type_to_import = unreal.FBXImportType.FBXIT_STATIC_MESH
        o.static_mesh_import_data.set_editor_property("combine_meshes", True)
        o.static_mesh_import_data.set_editor_property("normal_import_method", unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS)
    t.options = o
    return t


WATCH = {  # slot -> (colour, metallic, roughness, emissive)
    "M_WatchSteel": ((0.80, 0.81, 0.83), 1.0, 0.22, 0.0), "M_WatchSteelDark": ((0.60, 0.61, 0.63), 1.0, 0.45, 0.0),
    "M_WatchBezel": ((0.02, 0.24, 0.07), 0.3, 0.25, 0.0), "M_WatchDial": ((0.03, 0.30, 0.09), 0.2, 0.30, 0.0),
    "M_WatchLume": ((0.95, 0.95, 0.88), 0.0, 0.40, 0.35),
    "M_WatchGold": ((1.00, 0.68, 0.22), 1.0, 0.20, 0.0), "M_WatchWhite": ((0.97, 0.97, 0.95), 0.0, 0.40, 0.0),
    "M_WatchBlack": ((0.03, 0.03, 0.03), 0.0, 0.50, 0.0),
    "M_WatchGlass": ((0.86, 0.93, 1.00), 0.0, 0.03, 0.0)}   # translucent (see watch_material)
def watch_material(name):
    path = DST + "/Watch/" + name
    if unreal.EditorAssetLibrary.does_asset_exist(path): return unreal.load_asset(path)
    mel = unreal.MaterialEditingLibrary
    m = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, DST + "/Watch", unreal.Material, unreal.MaterialFactoryNew())
    col, met, rough, emi = WATCH[name]
    c = mel.create_material_expression(m, unreal.MaterialExpressionConstant3Vector, -500, 0); c.set_editor_property("constant", unreal.LinearColor(*col, 1))
    mel.connect_material_property(c, "", unreal.MaterialProperty.MP_BASE_COLOR)
    e = mel.create_material_expression(m, unreal.MaterialExpressionConstant, -500, 150); e.set_editor_property("r", met)
    mel.connect_material_property(e, "", unreal.MaterialProperty.MP_METALLIC)
    r = mel.create_material_expression(m, unreal.MaterialExpressionConstant, -500, 250); r.set_editor_property("r", rough)
    mel.connect_material_property(r, "", unreal.MaterialProperty.MP_ROUGHNESS)
    if emi > 0:
        g = mel.create_material_expression(m, unreal.MaterialExpressionConstant3Vector, -500, 350); g.set_editor_property("constant", unreal.LinearColor(col[0] * emi, col[1] * emi, col[2] * emi, 1))
        mel.connect_material_property(g, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    if name == "M_WatchGlass":   # sapphire crystal: see-through, shiny
        m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
        m.set_editor_property("translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_SURFACE)
        o_ = mel.create_material_expression(m, unreal.MaterialExpressionConstant, -500, 450); o_.set_editor_property("r", 0.12)
        mel.connect_material_property(o_, "", unreal.MaterialProperty.MP_OPACITY)
        s_ = mel.create_material_expression(m, unreal.MaterialExpressionConstant, -500, 550); s_.set_editor_property("r", 1.0)
        mel.connect_material_property(s_, "", unreal.MaterialProperty.MP_SPECULAR)
    m.set_editor_property("used_with_skeletal_mesh", True)
    mel.recompile_material(m); unreal.EditorAssetLibrary.save_loaded_asset(m)
    return m

def flesh_material():
    """Cut face of a severed piece: an anatomy cross-section from the cut's UV (0.5,0.5 = middle, edge = skin):
    marrow, bone, muscle (with a few vessels), fat, skin. Wet."""
    path = DST + "/Gore/M_GoreFlesh"
    if unreal.EditorAssetLibrary.does_asset_exist(path): unreal.EditorAssetLibrary.delete_asset(path)
    mel = unreal.MaterialEditingLibrary
    m = unreal.AssetToolsHelpers.get_asset_tools().create_asset("M_GoreFlesh", DST + "/Gore", unreal.Material, unreal.MaterialFactoryNew())
    uv = mel.create_material_expression(m, unreal.MaterialExpressionTextureCoordinate, -800, 0)
    c = mel.create_material_expression(m, unreal.MaterialExpressionCustom, -500, 0)
    c.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    i = unreal.CustomInput(); i.set_editor_property("input_name", "UV"); c.set_editor_property("inputs", [i])
    c.set_editor_property("code", """
float2 p = UV * 2.0 - 1.0;
float d = length(p);
float a = atan2(p.y, p.x);
float3 skin = float3(0.80, 0.52, 0.38), fat = float3(0.88, 0.72, 0.38), muscle = float3(0.42, 0.025, 0.025);
float3 bone = float3(0.88, 0.84, 0.74), marrow = float3(0.55, 0.12, 0.08);
// muscle: darker fibre bundles + vessels (dark red dots) between them
float3 m = muscle * (0.85 + 0.15 * sin(a * 9.0 + d * 14.0));
float2 v1 = p - float2(0.34, 0.18), v2 = p - float2(-0.28, -0.30), v3 = p - float2(0.05, -0.45);
float ves = step(length(v1), 0.07) + step(length(v2), 0.06) + step(length(v3), 0.05);
m = lerp(m, float3(0.18, 0.0, 0.01), saturate(ves));
float3 c = m;
c = lerp(c, fat, smoothstep(0.76, 0.80, d));
c = lerp(c, skin, smoothstep(0.91, 0.94, d));
c = lerp(c, bone, 1.0 - smoothstep(0.24, 0.27, d));
c = lerp(c, marrow, 1.0 - smoothstep(0.12, 0.15, d));
return c;
""")
    mel.connect_material_expressions(uv, "", c, "UV")
    mel.connect_material_property(c, "", unreal.MaterialProperty.MP_BASE_COLOR)
    r = mel.create_material_expression(m, unreal.MaterialExpressionConstant, -500, 200); r.set_editor_property("r", 0.3)
    mel.connect_material_property(r, "", unreal.MaterialProperty.MP_ROUGHNESS)
    m.set_editor_property("two_sided", True)
    mel.recompile_material(m); unreal.EditorAssetLibrary.save_loaded_asset(m)
    return m

FLESH = None
def assign_materials(asset):
    global FLESH
    if FLESH is None: FLESH = flesh_material()
    mats = {
        "Material": unreal.load_asset(DST + "/Material"),
        "Material_001": unreal.load_asset(DST + "/Material_001"),
        "M_GoreFlesh": FLESH,
    }
    for w in WATCH: mats[w] = watch_material(w)
    if isinstance(asset, unreal.SkeletalMesh):
        new = []   # editing the returned structs in place doesn't stick: build new ones
        for m in asset.get_editor_property("materials"):
            slot = str(m.get_editor_property("material_slot_name"))
            nm = unreal.SkeletalMaterial()
            key = slot.split(".")[0] if slot.split(".")[0] in mats else ("Material_001" if "001" in slot else "Material")
            nm.set_editor_property("material_interface", mats[key])
            nm.set_editor_property("material_slot_name", m.get_editor_property("material_slot_name"))
            new.append(nm)
        asset.set_editor_property("materials", new)
    else:
        sm = asset.get_editor_property("static_materials")
        for i, m in enumerate(sm):
            slot = str(m.get_editor_property("material_slot_name"))
            m.set_editor_property("material_interface", mats["M_GoreFlesh" if "GoreFlesh" in slot else "Material_001" if "001" in slot else "Material"])
            sm[i] = m
        asset.set_editor_property("static_materials", sm)
        for i, m in enumerate(asset.get_editor_property("static_materials")):   # set_material is what actually sticks on save
            slot = str(m.get_editor_property("material_slot_name"))
            asset.set_material(i, mats["M_GoreFlesh" if "GoreFlesh" in slot else "Material_001" if "001" in slot else "Material"])
    unreal.EditorAssetLibrary.save_loaded_asset(asset)


# solid severed pieces from Tools/blender/build_gore_pieces.py (whole limb from each joint, closed with M_GoreFlesh)
GORE = ["head", "upperarm_l", "forearm_l", "hand_l", "upperarm_r", "forearm_r", "hand_r", "leg_l", "leg_r"]
skeleton = unreal.load_asset(SKEL)
tasks = [fbx_task(SRC + "SK_Player.fbx", DST, "SK_Player", True, skeleton)]
unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
log.append("body: %s" % list(tasks[0].imported_object_paths))

skeleton = unreal.load_asset(SKEL)
tasks = [fbx_task(SRC + "SK_PlayerArms.fbx", DST, "SK_PlayerArms", True, skeleton),
         ] + [fbx_task(SRC + "SM_Gore_%s.fbx" % p, DST + "/Gore", "SM_Gore_%s" % p, False) for p in GORE]
unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
for t in tasks:
    log.append("%s: %s" % (t.destination_name, list(t.imported_object_paths)))

for p in [DST + "/SK_Player", DST + "/SK_PlayerArms"] + [DST + "/Gore/SM_Gore_" + g for g in GORE]:
    a = unreal.load_asset(p)
    if a:
        assign_materials(a)

# Cosmetic watch (Tools/blender/build_watch_cosmetic.py): own skeletal mesh on the player skeleton
skeleton = unreal.load_asset(SKEL)
wt = fbx_task(PROJ + "Art/Cosmetics/SK_Watch.fbx", "/Game/Bloodbath/Cosmetics", "SK_Watch", True, skeleton)
unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([wt])
log.append("watch: %s" % list(wt.imported_object_paths))
w = unreal.load_asset("/Game/Bloodbath/Cosmetics/SK_Watch")
if w:
    assign_materials(w)
    log.append("watch slots: %s" % [str(m.get_editor_property("material_slot_name")) + "=" + (m.get_editor_property("material_interface").get_name() if m.get_editor_property("material_interface") else "None") for m in w.get_editor_property("materials")])

body = unreal.load_asset(DST + "/SK_Player")
skel = body.get_editor_property("skeleton")
bones = [str(skel.get_bone_name(i)) if hasattr(skel, "get_bone_name") else "" for i in range(0)]
log.append("skeleton: %s" % skel.get_path_name())
arms = unreal.load_asset(DST + "/SK_PlayerArms")
log.append("arms skeleton: %s" % (arms.get_editor_property("skeleton").get_path_name() if arms else None))
print("\n".join(log))
