"""Import Art/Gore/SM_StumpDisc.fbx -> /Game/Bloodbath/Gore/SM_StumpDisc with the flesh material. Editor must not be in PIE."""
import unreal
PROJ = unreal.Paths.project_dir()
t = unreal.AssetImportTask()
t.filename = PROJ + "Art/Gore/SM_StumpDisc.fbx"; t.destination_path = "/Game/Bloodbath/Gore"; t.destination_name = "SM_StumpDisc"
t.replace_existing = True; t.automated = True; t.save = True
o = unreal.FbxImportUI(); o.import_materials = False; o.import_textures = False; o.import_as_skeletal = False
o.mesh_type_to_import = unreal.FBXImportType.FBXIT_STATIC_MESH
o.static_mesh_import_data.set_editor_property("combine_meshes", True)
t.options = o
unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([t])
a = unreal.load_asset("/Game/Bloodbath/Gore/SM_StumpDisc")
fl = unreal.load_asset("/Game/Bloodbath/Characters/Player/Gore/M_GoreFlesh")
for i in range(len(a.get_editor_property("static_materials"))): a.set_material(i, fl)
unreal.EditorAssetLibrary.save_loaded_asset(a)
print("STUMPDISC", a, [m.get_editor_property("material_interface").get_name() for m in unreal.load_asset("/Game/Bloodbath/Gore/SM_StumpDisc").get_editor_property("static_materials")])
