"""Body stump cap: a slightly domed 10 cm-radius disc, +Z out of the wound, UV'd so M_GoreFlesh draws the same
skin/fat/muscle/bone cross-section as the severed pieces' cut faces. Scaled per limb in Unreal (BBGoreComponent::CapScale).
  blender -b --factory-startup --python Tools/blender/build_stump_disc.py -- <out.fbx>"""
import bpy, bmesh, math, sys
R, N, DOME = 0.1, 24, 0.0
bm = bmesh.new(); uv = bm.loops.layers.uv.new("UVMap")
mat = bpy.data.materials.new("M_GoreFlesh")
c = bm.verts.new((0, 0, DOME))
ring = [bm.verts.new((math.cos(2 * math.pi * i / N) * R, math.sin(2 * math.pi * i / N) * R, 0)) for i in range(N)]
for i in range(N):
    f = bm.faces.new((c, ring[i], ring[(i + 1) % N])); f.material_index = 0
    for l in f.loops: l[uv].uv = (0.5 + l.vert.co.x / (2 * R * 1.0), 0.5 + l.vert.co.y / (2 * R * 1.0))
me = bpy.data.meshes.new("SM_StumpDisc"); bm.to_mesh(me); bm.free(); me.materials.append(mat)
ob = bpy.data.objects.new("SM_StumpDisc", me); bpy.context.scene.collection.objects.link(ob)
bpy.ops.object.select_all(action='DESELECT'); ob.select_set(True); bpy.context.view_layer.objects.active = ob
bpy.ops.export_scene.fbx(filepath=sys.argv[sys.argv.index("--") + 1], use_selection=True, object_types={'MESH'},
                         mesh_smooth_type='FACE', apply_unit_scale=True, apply_scale_options='FBX_SCALE_UNITS',
                         axis_forward='-Y', axis_up='Z')
