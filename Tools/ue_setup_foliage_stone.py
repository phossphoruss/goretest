# Run inside the editor via: python3 Tools/ue_mcp.py py Tools/ue_setup_foliage_stone.py
# Imports painted textures, builds foliage (leaf cards) + world-aligned bark/stone materials, reimports the
# changed kit meshes, assigns materials by slot name and sets collision (leaf cards: none).
import glob, os
mel = unreal.MaterialEditingLibrary; at = unreal.AssetToolsHelpers.get_asset_tools(); eal = unreal.EditorAssetLibrary
ROOT = unreal.Paths.project_dir()
TD, MD, SD = "/Game/Bloodbath/Environment/Textures", "/Game/Bloodbath/Environment/Materials", "/Game/Bloodbath/Environment/Meshes"
log = []

# ---- textures
tasks = []
for f in sorted(glob.glob(os.path.join(ROOT, "Art", "Textures", "*.png"))):
    t = unreal.AssetImportTask(); t.filename = f; t.destination_path = TD
    t.automated = True; t.replace_existing = True; t.save = True; tasks.append(t)
at.import_asset_tasks(tasks)
tex = {os.path.splitext(os.path.basename(t.filename))[0]: unreal.load_asset(TD + "/" + os.path.splitext(os.path.basename(t.filename))[0]) for t in tasks}
log.append(sorted(tex))

def fresh(name):
    p = MD + "/" + name
    if eal.does_asset_exist(p): eal.delete_asset(p)
    return at.create_asset(name, MD, unreal.Material, unreal.MaterialFactoryNew())

# ---- M_FoliageCard: masked, two-sided foliage, gentle wind
m = fresh("M_FoliageCard")
m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
m.set_editor_property("two_sided", True)
m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
m.set_editor_property("opacity_mask_clip_value", 0.5)
E = lambda cls, x, y, mat=m: mel.create_material_expression(mat, cls, x, y)
ts = E(unreal.MaterialExpressionTextureSampleParameter2D, -900, -200)
ts.set_editor_property("parameter_name", "LeafTex"); ts.set_editor_property("texture", tex["T_LeafSpray"])
tint = E(unreal.MaterialExpressionVectorParameter, -900, 100); tint.set_editor_property("parameter_name", "Tint"); tint.set_editor_property("default_value", unreal.LinearColor(1, 1, 1, 1))
mul = E(unreal.MaterialExpressionMultiply, -500, -150)
mel.connect_material_expressions(ts, "RGB", mul, "A"); mel.connect_material_expressions(tint, "", mul, "B")
mel.connect_material_property(mul, "", unreal.MaterialProperty.MP_BASE_COLOR)
mel.connect_material_expressions(ts, "A", E(unreal.MaterialExpressionReroute, -300, 0), "")
mel.connect_material_property(ts, "A", unreal.MaterialProperty.MP_OPACITY_MASK)
ss = E(unreal.MaterialExpressionMultiply, -300, 100); ss.set_editor_property("const_b", 0.55)
mel.connect_material_expressions(mul, "", ss, "A")
mel.connect_material_property(ss, "", unreal.MaterialProperty.MP_SUBSURFACE_COLOR)
rough = E(unreal.MaterialExpressionConstant, -300, 250); rough.set_editor_property("r", 0.8)
mel.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
wind = E(unreal.MaterialExpressionCustom, -500, 400)
wind.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
ins = []
for n in ("WP", "Tm"):
    ci = unreal.CustomInput(); ci.set_editor_property("input_name", n); ins.append(ci)
wind.set_editor_property("inputs", ins)
wind.set_editor_property("code", """
float ph = (WP.x + WP.y) * 0.0012;
float s = sin(Tm * 0.9 + ph) + 0.4 * sin(Tm * 2.1 + WP.z * 0.013);
return float3(s * 5.0, s * 3.5, s * 1.5);
""")
mel.connect_material_expressions(E(unreal.MaterialExpressionWorldPosition, -800, 400), "", wind, "WP")
mel.connect_material_expressions(E(unreal.MaterialExpressionTime, -800, 500), "", wind, "Tm")
mel.connect_material_property(wind, "", unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
mel.recompile_material(m); eal.save_loaded_asset(m)

# ---- M_WorldStone: triplanar texture, moss on top faces, damp dark base
w = fresh("M_WorldAligned")
E2 = lambda cls, x, y: mel.create_material_expression(w, cls, x, y)
to = E2(unreal.MaterialExpressionTextureObjectParameter, -1000, -300)
to.set_editor_property("parameter_name", "Tex"); to.set_editor_property("texture", tex["T_StoneWorn"])
c = E2(unreal.MaterialExpressionCustom, -500, 0)
c.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
names = ["Tex", "WP", "N", "LP", "Scale", "Tint", "Moss", "MossCol", "Dirt"]
ins = []
for n in names:
    ci = unreal.CustomInput(); ci.set_editor_property("input_name", n); ins.append(ci)
c.set_editor_property("inputs", ins)
c.set_editor_property("code", """
float3 bw = pow(abs(N), 4.0); bw /= (bw.x + bw.y + bw.z);
float3 cx = Tex.Sample(TexSampler, WP.yz * Scale).rgb;
float3 cy = Tex.Sample(TexSampler, WP.xz * Scale).rgb;
float3 cz = Tex.Sample(TexSampler, WP.xy * Scale).rgb;
float3 col = (cx * bw.x + cy * bw.y + cz * bw.z) * Tint;
float br = Tex.Sample(TexSampler, WP.xy * Scale * 0.21 + 0.37).r;
float m = saturate((N.z - 0.35) * 2.5) * saturate((br - 0.42) * 5.0) * Moss;
m = max(m, saturate((0.5 - abs(N.z)) * 2.0) * saturate((br - 0.62) * 6.0) * Moss * 0.6);   // moss streaks on sides
col = lerp(col, MossCol * (0.65 + br * 0.6), saturate(m));
float g = saturate(1.0 - (LP.z + 40.0) / 90.0) * Dirt;                                        // damp, earthy base
col *= lerp(1.0, 0.5, g);
return col;
""")
mel.connect_material_expressions(to, "", c, "Tex")
mel.connect_material_expressions(E2(unreal.MaterialExpressionWorldPosition, -1000, -100), "", c, "WP")
mel.connect_material_expressions(E2(unreal.MaterialExpressionVertexNormalWS, -1000, 0), "", c, "N")
mel.connect_material_expressions(E2(unreal.MaterialExpressionLocalPosition, -1000, 100), "", c, "LP")
def sp(name, v, y):
    e = E2(unreal.MaterialExpressionScalarParameter, -1000, y); e.set_editor_property("parameter_name", name); e.set_editor_property("default_value", v); return e
def vp(name, v, y):
    e = E2(unreal.MaterialExpressionVectorParameter, -1000, y); e.set_editor_property("parameter_name", name); e.set_editor_property("default_value", unreal.LinearColor(*v, 1)); return e
mel.connect_material_expressions(sp("Scale", 0.006, 200), "", c, "Scale")
mel.connect_material_expressions(vp("Tint", (1, 1, 1), 300), "", c, "Tint")
mel.connect_material_expressions(sp("Moss", 1.0, 400), "", c, "Moss")
mel.connect_material_expressions(vp("MossCol", (0.075, 0.12, 0.03), 500), "", c, "MossCol")
mel.connect_material_expressions(sp("Dirt", 1.0, 600), "", c, "Dirt")
mel.connect_material_property(c, "", unreal.MaterialProperty.MP_BASE_COLOR)
r2 = sp("Roughness", 0.92, 700)
mel.connect_material_property(r2, "", unreal.MaterialProperty.MP_ROUGHNESS)
mel.recompile_material(w); eal.save_loaded_asset(w)

def mi(name, parent, scal={}, vec={}, texp={}):
    p = MD + "/" + name
    if eal.does_asset_exist(p): eal.delete_asset(p)
    i = at.create_asset(name, MD, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(i, parent)
    for k, v in scal.items(): mel.set_material_instance_scalar_parameter_value(i, k, v)
    for k, v in vec.items(): mel.set_material_instance_vector_parameter_value(i, k, unreal.LinearColor(*v, 1))
    for k, v in texp.items(): mel.set_material_instance_texture_parameter_value(i, k, v)
    mel.update_material_instance(i); eal.save_loaded_asset(i); return i

MI = {
    "M_LeafCard":    mi("MI_LeafCard", m, vec={"Tint": (0.8, 0.85, 0.7)}),
    "M_NeedleCard":  mi("MI_NeedleCard", m, vec={"Tint": (0.75, 0.85, 0.8)}, texp={"LeafTex": tex["T_NeedleSpray"]}),
    "M_LeafCardDry": mi("MI_LeafCardDry", m, vec={"Tint": (1.45, 1.0, 0.42)}),
    "M_Bark":        mi("MI_BarkWorld", w, scal={"Scale": 0.004, "Moss": 0.6, "Dirt": 0.6}, vec={"Tint": (1.5, 1.35, 1.25)}, texp={"Tex": tex["T_Bark"]}),
    "M_Stone":       mi("MI_StoneWorn", w, scal={"Scale": 0.005, "Moss": 1.0}, vec={"Tint": (1.9, 1.8, 1.65)}),
    "M_StoneDark":   mi("MI_StoneWornDark", w, scal={"Scale": 0.005, "Moss": 0.7}, vec={"Tint": (1.0, 0.95, 0.9)}),
}

# ---- reimport changed meshes
CHANGED = ["SM_GiantTree_A", "SM_GiantTree_B", "SM_GiantTree_C", "SM_GiantTree_Dark", "SM_GiantTree_Dry", "SM_Bush_A", "SM_Bush_B",
           "SM_RuinWall_A", "SM_RuinWall_B", "SM_RuinWall_C", "SM_Arch", "SM_Plaza"]
tasks = []
for n in CHANGED:
    t = unreal.AssetImportTask(); t.filename = os.path.join(ROOT, "Art", "Export", n + ".fbx"); t.destination_path = SD
    t.automated = True; t.replace_existing = True; t.save = False
    o = unreal.FbxImportUI(); o.import_mesh = True; o.import_as_skeletal = False; o.import_materials = True; o.import_textures = False
    o.static_mesh_import_data.combine_meshes = True; o.static_mesh_import_data.auto_generate_collision = False
    o.static_mesh_import_data.normal_import_method = unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS
    t.options = o; tasks.append(t)
at.import_asset_tasks(tasks)

sml = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
LEAF = ("M_LeafCard", "M_NeedleCard", "M_LeafCardDry")
out = []
for a in eal.list_assets(SD, recursive=False):
    sm = unreal.load_asset(a)
    if not isinstance(sm, unreal.StaticMesh): continue
    n = sm.get_name()
    mats = list(sm.static_materials)
    changed = False
    for i, s in enumerate(mats):
        k = str(s.material_slot_name)
        if k in MI:
            sm.set_material(i, MI[k]); changed = True
    if n in CHANGED:
        bs = sm.get_editor_property("body_setup")
        sml.remove_collisions(sm)
        if n.startswith("SM_Bush"):
            bs.set_editor_property("collision_trace_flag", unreal.CollisionTraceFlag.CTF_USE_SIMPLE_AS_COMPLEX); mode = "none"
        else:
            bs.set_editor_property("collision_trace_flag", unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE); mode = "complex"
            nsec = sm.get_num_sections(0)
            off = []
            for sec in range(nsec):
                slot = sml.get_lod_material_slot(sm, 0, sec)
                if str(sm.static_materials[slot].material_slot_name) in LEAF:
                    sml.enable_section_collision(sm, False, 0, sec); off.append(sec)
            if off: mode += " leaf-sections-no-collision=%s" % off
        out.append(n + ": " + mode + " tris=" + str(sm.get_num_triangles(0)))
        changed = True
    if changed: eal.save_loaded_asset(sm)
log.append(out)
log
