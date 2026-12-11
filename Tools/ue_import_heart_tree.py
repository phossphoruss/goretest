"""Re-imports the trees after the 2026-12-11 fixes (bark tubes were inside out; branch tips now taper; Heart Tree with
hanging lanterns), plus the two bushes (their stems were inside out too). Same material/collision rules as the kit:
  trees   bark/rope/metal = real collision (complex-as-simple, climbable), leaf cards + lanterns = no collision
  bushes  no collision at all
  Heart Tree  M_LanternGlow = new unlit warm emissive material; "SOCKET_Lantern_NN" empties -> mesh sockets (lights)
Run:  python3 Tools/ue_mcp.py py Tools/ue_import_heart_tree.py      (prints a report to the editor log: TREEFIX ...)
"""
import unreal

ROOT = unreal.Paths.project_dir()
SD, MD = "/Game/Bloodbath/Environment/Meshes", "/Game/Bloodbath/Environment/Materials"
eal, mel = unreal.EditorAssetLibrary, unreal.MaterialEditingLibrary
at = unreal.AssetToolsHelpers.get_asset_tools()

# ---- warm glow for the lantern panes (unlit: glows the same by day and night, cheap)
glow_path = MD + "/M_LanternGlowWarm"
if eal.does_asset_exist(glow_path):
    glow = unreal.load_asset(glow_path)
else:
    glow = at.create_asset("M_LanternGlowWarm", MD, unreal.Material, unreal.MaterialFactoryNew())
    glow.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    c = mel.create_material_expression(glow, unreal.MaterialExpressionConstant3Vector, -400, 0)
    c.set_editor_property("constant", unreal.LinearColor(1.5, 0.55, 0.12, 1.0))   # warm flame orange, light bloom
    mel.connect_material_property(c, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
glow.set_editor_property("used_with_instanced_static_meshes", True)
mel.recompile_material(glow)
eal.save_loaded_asset(glow)

MI = {
    "M_Bark": unreal.load_asset(MD + "/MI_BarkWorld"),
    "M_LeafCard": unreal.load_asset(MD + "/MI_LeafCard"),
    "M_NeedleCard": unreal.load_asset(MD + "/MI_NeedleCard"),
    "M_LeafCardDry": unreal.load_asset(MD + "/MI_LeafCardDry"),
    "M_Wood": unreal.load_asset(SD + "/M_Wood"),
    "M_Metal": unreal.load_asset(SD + "/M_Metal"),
    "M_LanternGlow": glow,
}
NO_COLLISION_SLOTS = ("M_LeafCard", "M_NeedleCard", "M_LeafCardDry", "M_LanternGlow", "M_Metal", "M_Wood_rope")
TREES = ["SM_GiantTree_A", "SM_GiantTree_B", "SM_GiantTree_C", "SM_GiantTree_Dark", "SM_GiantTree_Dry", "SM_GiantTree_Heart"]
BUSHES = ["SM_Bush_A", "SM_Bush_B"]

tasks = []
for n in TREES + BUSHES:
    t = unreal.AssetImportTask()
    t.filename = ROOT + "Art/Export/" + n + ".fbx"; t.destination_path = SD; t.destination_name = n
    t.automated = True; t.replace_existing = True; t.save = False
    o = unreal.FbxImportUI(); o.import_mesh = True; o.import_as_skeletal = False; o.import_materials = False; o.import_textures = False
    o.static_mesh_import_data.combine_meshes = True
    o.static_mesh_import_data.auto_generate_collision = False
    o.static_mesh_import_data.normal_import_method = unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS
    t.options = o; tasks.append(t)
at.import_asset_tasks(tasks)

sml = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
report = []
for n in TREES + BUSHES:
    sm = unreal.load_asset(SD + "/" + n)
    mats = sm.get_editor_property("static_materials")
    missing = []
    for i, s in enumerate(mats):
        k = str(s.get_editor_property("material_slot_name")).split(".")[0]
        if k in MI and MI[k]:
            s.set_editor_property("material_interface", MI[k]); mats[i] = s
        else:
            missing.append(k)
    sm.set_editor_property("static_materials", mats)
    sml.remove_collisions(sm)
    bs = sm.get_editor_property("body_setup")
    if n in BUSHES:
        bs.set_editor_property("collision_trace_flag", unreal.CollisionTraceFlag.CTF_USE_SIMPLE_AS_COMPLEX); mode = "none"
    else:
        bs.set_editor_property("collision_trace_flag", unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE); mode = "complex"
        off = []
        for sec in range(sm.get_num_sections(0)):
            slot = sml.get_lod_material_slot(sm, 0, sec)
            name = str(mats[slot].get_editor_property("material_slot_name")).split(".")[0]
            if name in NO_COLLISION_SLOTS or (n == "SM_GiantTree_Heart" and name == "M_Wood"):   # rope
                sml.enable_section_collision(sm, False, 0, sec); off.append(name)
        mode += " no-collision=" + ",".join(off)
    socks = [i for i in range(1, 40) if sm.find_socket("Lantern_%02d" % i) or sm.find_socket("SOCKET_Lantern_%02d" % i)]
    report.append("%s tris=%d mats=%s missing=%s %s sockets=%d" % (n, sm.get_num_triangles(0),
                  [m.get_editor_property("material_interface").get_name() if m.get_editor_property("material_interface") else None for m in mats],
                  missing, mode, len(socks)))
    eal.save_loaded_asset(sm, only_if_is_dirty=False)
fc = unreal.load_asset(MD + "/M_FoliageCard")
report.append("M_FoliageCard two_sided=%s" % fc.get_editor_property("two_sided"))
for r in report:
    print("TREEFIX", r)
