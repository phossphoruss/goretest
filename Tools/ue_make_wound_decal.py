"""Creates /Game/Bloodbath/Gore/M_WoundDecal: a deferred decal for wounds on the body (attached to bones by
UBBGoreComponent, so it follows the limb and wraps around its surface). Params: Color (wound colour), Kind (0 = cut:
dark slit down the long axis, 1 = round: stab or bruise). Run in the editor:  python3 Tools/ue_mcp.py py Tools/ue_make_wound_decal.py"""
import unreal
PATH, NAME = "/Game/Bloodbath/Gore", "M_WoundDecal"
lib = unreal.EditorAssetLibrary; mel = unreal.MaterialEditingLibrary
if lib.does_asset_exist(PATH + "/" + NAME): lib.delete_asset(PATH + "/" + NAME)
m = unreal.AssetToolsHelpers.get_asset_tools().create_asset(NAME, PATH, unreal.Material, unreal.MaterialFactoryNew())
m.set_editor_property("material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)
m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
uv = mel.create_material_expression(m, unreal.MaterialExpressionTextureCoordinate, -900, 0)
col = mel.create_material_expression(m, unreal.MaterialExpressionVectorParameter, -900, 150)
col.set_editor_property("parameter_name", "Color"); col.set_editor_property("default_value", unreal.LinearColor(0.32, 0.012, 0.01, 1))
kind = mel.create_material_expression(m, unreal.MaterialExpressionScalarParameter, -900, 300)
kind.set_editor_property("parameter_name", "Kind"); kind.set_editor_property("default_value", 0.0)
c = mel.create_material_expression(m, unreal.MaterialExpressionCustom, -550, 100)
c.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT4)
ins = []
for n in ("UV", "Col", "Kind"):
    i = unreal.CustomInput(); i.set_editor_property("input_name", n); ins.append(i)
c.set_editor_property("inputs", ins)
c.set_editor_property("code", """
float2 p = UV * 2.0 - 1.0;
float a = atan2(p.y, p.x);
// ragged edge so it reads as torn skin + blood, not a perfect ellipse
float r = length(p) + 0.07 * sin(a * 7.0) + 0.04 * sin(a * 13.0 + 1.7);
float mask = 1.0 - smoothstep(0.62, 1.0, r);
// cut: dark open slit along the long axis (U), tapering to the ends; round: dark centre
float slit = (1.0 - smoothstep(0.0, 0.22, abs(p.y))) * (1.0 - smoothstep(0.55, 0.95, abs(p.x)));
float hole = 1.0 - smoothstep(0.0, 0.45, length(p));
float core = lerp(slit, hole, saturate(Kind));
float3 flesh = float3(0.55, 0.05, 0.05);
float3 c = lerp(Col, flesh, 0.35 * (1.0 - smoothstep(0.2, 0.7, r)));   // brighter raw flesh near the wound
c = lerp(c, float3(0.06, 0.0, 0.0), core);                               // deep cut
return float4(c, mask);
""")
mel.connect_material_expressions(uv, "", c, "UV")
mel.connect_material_expressions(col, "", c, "Col")
mel.connect_material_expressions(kind, "", c, "Kind")
rgb = mel.create_material_expression(m, unreal.MaterialExpressionComponentMask, -250, 50)
rgb.set_editor_property("r", True); rgb.set_editor_property("g", True); rgb.set_editor_property("b", True); rgb.set_editor_property("a", False)
al = mel.create_material_expression(m, unreal.MaterialExpressionComponentMask, -250, 200)
for k, v in (("r", False), ("g", False), ("b", False), ("a", True)): al.set_editor_property(k, v)
mel.connect_material_expressions(c, "", rgb, ""); mel.connect_material_expressions(c, "", al, "")
mel.connect_material_property(rgb, "", unreal.MaterialProperty.MP_BASE_COLOR)
mel.connect_material_property(al, "", unreal.MaterialProperty.MP_OPACITY)
ro = mel.create_material_expression(m, unreal.MaterialExpressionConstant, -250, 320); ro.set_editor_property("r", 0.25)
mel.connect_material_property(ro, "", unreal.MaterialProperty.MP_ROUGHNESS)
mel.recompile_material(m); lib.save_loaded_asset(m)
print("WOUND_DECAL ok", m.get_path_name())
