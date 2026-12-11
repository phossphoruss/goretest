"""Splits the player character (~/lowpolymale-1.blend, read only, never saved) into per-body-part static meshes
for severing: Body (torso+head+legs), UpperArm_L/R, Forearm_L/R. Each part's pivot sits on its joint so it can be
rotated (and ripped off) in Unreal. Scaled so the player stands ~1.45 m. Run:
  blender -b ~/lowpolymale-1.blend --python Tools/blender/split_character.py -- <out_dir>
"""
import bpy, bmesh, os, sys
from mathutils import Vector, Matrix
OUT = sys.argv[sys.argv.index("--") + 1]
os.makedirs(OUT, exist_ok=True)
arm = bpy.data.objects["Armature"]; src = bpy.data.objects["Cube"]
SCALE = 1.45 / 0.392
PARTS = {
    "Body": ["Bone", "Bone.001", "Bone.002", "Bone.003", "hip.l", "stub.l", "hip.r", "stub.r"],
    "UpperArm_L": ["shoulder.l", "upper_arm.l"], "Forearm_L": ["bicep.l", "wrist.l"],
    "UpperArm_R": ["shoulder.r", "upper_arm.r"], "Forearm_R": ["bicep.r", "wrist.r"],
}
PIVOT = {"Body": "Bone", "UpperArm_L": "shoulder.l", "Forearm_L": "bicep.l", "UpperArm_R": "shoulder.r", "Forearm_R": "bicep.r"}
dom = {}
for v in src.data.vertices:
    g = max(v.groups, key=lambda g: g.weight) if v.groups else None
    dom[v.index] = src.vertex_groups[g.group].name if g else "Bone"
part_of_group = {g: p for p, gs in PARTS.items() for g in gs}
ground = (arm.matrix_world @ arm.data.bones["stub.l"].tail_local).z
report = []
for part, groups in PARTS.items():
    me = src.data.copy()
    bm = bmesh.new(); bm.from_mesh(me)
    kill = []
    for f in bm.faces:
        votes = {}
        for v in f.verts: votes[part_of_group[dom[v.index]]] = votes.get(part_of_group[dom[v.index]], 0) + 1
        if max(votes, key=votes.get) != part: kill.append(f)
    bmesh.ops.delete(bm, geom=kill, context='FACES')
    bmesh.ops.delete(bm, geom=[v for v in bm.verts if not v.link_faces], context='VERTS')
    # world space, pivot on joint, metres scaled to player size, Z up from feet
    piv = arm.matrix_world @ arm.data.bones[PIVOT[part]].head_local
    if part == "Body": piv = Vector((piv.x, piv.y, ground))
    M = Matrix.Scale(SCALE, 4) @ Matrix.Translation(-piv) @ src.matrix_world
    bmesh.ops.transform(bm, matrix=M, verts=bm.verts)
    bm.to_mesh(me); bm.free()
    ob = bpy.data.objects.new("SM_Player_" + part, me)
    bpy.context.scene.collection.objects.link(ob)
    bpy.ops.object.select_all(action='DESELECT'); ob.select_set(True); bpy.context.view_layer.objects.active = ob
    bpy.ops.export_scene.fbx(filepath=os.path.join(OUT, ob.name + ".fbx"), use_selection=True, object_types={'MESH'},
                             mesh_smooth_type='FACE', apply_unit_scale=True, apply_scale_options='FBX_SCALE_UNITS',
                             axis_forward='-Y', axis_up='Z', add_leaf_bones=False, path_mode='COPY', embed_textures=True)
    jp = (Matrix.Scale(SCALE, 4) @ Matrix.Translation(-piv)) @ (arm.matrix_world @ arm.data.bones[PIVOT[part]].head_local)
    report.append((ob.name, len(me.polygons), tuple(round(d, 3) for d in ob.dimensions)))
# joint offsets (cm, Unreal axes: X fwd = -Y blender, Y right = X blender? keep Blender XYZ, convert in UE script)
gw = lambda n: arm.matrix_world @ arm.data.bones[n].head_local
base = Vector((0, 0, ground))
for n in ("shoulder.l", "bicep.l", "shoulder.r", "bicep.r", "wrist.l"):
    p = (gw(n) - base) * SCALE * 100
    print("JOINT", n, round(p.x, 1), round(p.y, 1), round(p.z, 1))
for r in report: print("PART", *r)
