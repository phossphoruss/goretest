"""Creates /Game/Bloodbath/Maps/L_GoreTest: floor, sun, sky, fog; game mode = BBGoreTestGameMode (sword + dummy).
Run: python3 Tools/ue_mcp.py py Tools/ue_make_gore_test_level.py"""
import unreal
LP = "/Game/Bloodbath/Maps/L_GoreTest"
les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
if unreal.EditorAssetLibrary.does_asset_exist(LP):
    les.load_level(LP)
else:
    les.new_level(LP)
for a in eas.get_all_level_actors():
    if a.get_actor_label().startswith("GT_"): eas.destroy_actor(a)
def spawn(cls, label, loc=(0, 0, 0), rot=(0, 0, 0)):
    a = eas.spawn_actor_from_class(cls, unreal.Vector(*loc), unreal.Rotator(roll=rot[0], pitch=rot[1], yaw=rot[2]))
    a.set_actor_label(label); return a
floor = spawn(unreal.StaticMeshActor, "GT_Floor", (100, 0, -5))
floor.static_mesh_component.set_static_mesh(unreal.load_asset("/Engine/BasicShapes/Cube"))
floor.set_actor_scale3d(unreal.Vector(30, 30, 0.1))
floor.static_mesh_component.set_material(0, unreal.load_asset("/Game/Bloodbath/Environment/Meshes/M_Stone"))
sun = spawn(unreal.DirectionalLight, "GT_Sun", (0, 0, 500), (0, -50, -30))
sun.light_component.set_intensity(6.0)
sun.root_component.set_mobility(unreal.ComponentMobility.MOVABLE)
sky = spawn(unreal.SkyLight, "GT_SkyLight", (0, 0, 300)); sky.root_component.set_mobility(unreal.ComponentMobility.MOVABLE)
sph = eas.spawn_actor_from_class(unreal.load_class(None, "/Engine/EngineSky/BP_Sky_Sphere.BP_Sky_Sphere_C"), unreal.Vector(0, 0, 0)); sph.set_actor_label("GT_SkySphere")
spawn(unreal.ExponentialHeightFog, "GT_Fog", (0, 0, -100))
ws = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world().get_world_settings()
ws.set_editor_property("default_game_mode", unreal.BBGoreTestGameMode.static_class())
print("GORELEVEL saved", les.save_current_level(), "mode", ws.get_editor_property("default_game_mode"))
