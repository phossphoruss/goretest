"""Re-rigs the player character for BLOODBATH. Reads ~/lowpolymale-1.blend (never modified) and writes
Art/Character/bloodbath_player_rig.blend + SK_Player.fbx + per-part gore pieces.
Skeleton (one bone per EBBBodyPart, rigid weights so a part can be hidden cleanly when severed):
  root > pelvis > spine > head ; spine > upperarm_l > forearm_l > hand_l (same _r) ; pelvis > leg_l / leg_r
Units: metres, player ~1.45 m tall, feet on z=0, facing -Y (Unreal +X after import)."""
import bpy, bmesh, os, sys
from mathutils import Vector, Matrix
OUT = sys.argv[sys.argv.index("--") + 1]
os.makedirs(OUT, exist_ok=True)
old = bpy.data.objects["Armature"]; src = bpy.data.objects["Cube"]
S = 1.45 / 0.392
J = lambda n, tail=False: old.matrix_world @ (old.data.bones[n].tail_local if tail else old.data.bones[n].head_local)
ground = J("stub.l", True).z
X = lambda p: Matrix.Scale(S, 4) @ Matrix.Translation(Vector((0, 0, -ground))) @ p   # old space -> new metres

# ---- bake the mesh into a fresh object in new space
me = src.data.copy()
me.transform(Matrix.Scale(S, 4) @ Matrix.Translation(Vector((0, 0, -ground))) @ src.matrix_world)
dom = {}
for v in src.data.vertices:
    g = max(v.groups, key=lambda g: g.weight) if v.groups else None
    dom[v.index] = src.vertex_groups[g.group].name if g else "Bone"

# ---- joints (new space)
P = {}
P["pelvis"] = X(J("Bone")) + Vector((0, 0, 0.0))
P["spine"] = X(J("Bone.001"))
P["head"] = X(J("Bone.003"))
P["head_tail"] = X(J("Bone.003", True))
for s in ("l", "r"):
    P["upperarm_" + s] = X(J("upper_arm." + s))
    P["hand_tail_" + s] = X(J("wrist." + s, True))
    a, b = P["upperarm_" + s], P["hand_tail_" + s]
    P["forearm_" + s] = a.lerp(b, 0.48)
    P["hand_" + s] = a.lerp(b, 0.80)
    P["leg_" + s] = X(J("hip." + s))
    P["leg_tail_" + s] = X(J("stub." + s, True))

def classify(v):
    g = dom[v.index]; co = v.co
    for s in ("l", "r"):
        if g in ("shoulder." + s, "upper_arm." + s, "bicep." + s, "wrist." + s):
            a, b = P["upperarm_" + s], P["hand_tail_" + s]
            t = (co - a).dot(b - a) / (b - a).length_squared
            if t < 0.0: return "spine"
            if t < 0.48: return "upperarm_" + s
            if t < 0.80: return "forearm_" + s
            return "hand_" + s
        if g in ("hip." + s, "stub." + s): return "leg_" + s
    if g in ("Bone.003", "Bone.002"): return "head" if co.z > P["head"].z - 0.04 else "spine"
    if g == "Bone": return "pelvis"
    return "spine"

# The source arm is one long segment: cut edge loops at the elbow and wrist so forearm and hand exist as parts.
gnames = [g.name for g in src.vertex_groups]
bm = bmesh.new(); bm.from_mesh(me)
gl = bm.verts.layers.int.new("grp")
for v in bm.verts: v[gl] = gnames.index(dom[v.index]) + 1
for s_ in ("l", "r"):
    a, b = P["upperarm_" + s_], P["hand_tail_" + s_]
    armg = {gnames.index(n) + 1 for n in ("shoulder." + s_, "upper_arm." + s_, "bicep." + s_, "wrist." + s_)}
    for t in (0.48, 0.80):
        faces = [f for f in bm.faces if all(v[gl] in armg or v[gl] == 0 for v in f.verts)]
        geom = list({e for f in faces for e in f.edges}) + faces + list({v for f in faces for v in f.verts})
        bmesh.ops.bisect_plane(bm, geom=geom, plane_co=a.lerp(b, t), plane_no=(b - a).normalized())
        for v in bm.verts:
            if v[gl] == 0: v[gl] = gnames.index("bicep." + s_) + 1
bm.verts.index_update()
dom = {v.index: gnames[v[gl] - 1] for v in bm.verts}
bm.to_mesh(me); bm.free()
EPS = 1e-4
def classify2(v):
    g = dom[v.index]; co = v.co
    for s_ in ("l", "r"):
        if g in ("shoulder." + s_, "upper_arm." + s_, "bicep." + s_, "wrist." + s_):
            a, b = P["upperarm_" + s_], P["hand_tail_" + s_]
            t = (co - a).dot(b - a) / (b - a).length_squared
            if t < 0.0: return "spine"
            if t < 0.48 + EPS: return "upperarm_" + s_
            if t < 0.80 + EPS: return "forearm_" + s_
            return "hand_" + s_
    return classify(v)
part = {v.index: classify2(v) for v in me.vertices}
body = bpy.data.objects.new("SK_Player", me)
bpy.context.scene.collection.objects.link(body)

# ---- armature
ad = bpy.data.armatures.new("Player_Skeleton")
rig = bpy.data.objects.new("Player_Rig", ad)
bpy.context.scene.collection.objects.link(rig)
bpy.context.view_layer.objects.active = rig
bpy.ops.object.mode_set(mode='EDIT')
def bone(name, head, tail, parent=None):
    b = ad.edit_bones.new(name); b.head = head; b.tail = tail
    if parent: b.parent = ad.edit_bones[parent]
    return b
bone("root", Vector((0, 0, 0)), Vector((0, 0.15, 0)))
bone("pelvis", P["pelvis"], P["spine"], "root")
bone("spine", P["spine"], P["head"], "pelvis")
bone("head", P["head"], P["head_tail"], "spine")
for s in ("l", "r"):
    bone("upperarm_" + s, P["upperarm_" + s], P["forearm_" + s], "spine")
    bone("forearm_" + s, P["forearm_" + s], P["hand_" + s], "upperarm_" + s)
    bone("hand_" + s, P["hand_" + s], P["hand_tail_" + s], "forearm_" + s)
    bone("leg_" + s, P["leg_" + s], P["leg_tail_" + s], "pelvis")
bpy.ops.object.mode_set(mode='OBJECT')

for g in list(body.vertex_groups): body.vertex_groups.remove(g)
groups = {b.name: body.vertex_groups.new(name=b.name) for b in ad.bones if b.name != "root"}
for vi, pn in part.items(): groups[pn].add([vi], 1.0, 'REPLACE')
body.parent = rig
mod = body.modifiers.new("Armature", 'ARMATURE'); mod.object = rig

counts = {}
for pn in part.values(): counts[pn] = counts.get(pn, 0) + 1
print("WEIGHTS", counts)
for n in ("pelvis", "spine", "head", "upperarm_l", "forearm_l", "hand_l", "leg_l"):
    print("JOINT", n, tuple(round(c * 100, 1) for c in ad.bones[n].head_local))

def export(objs, path):
    bpy.ops.object.select_all(action='DESELECT')
    for o in objs: o.select_set(True)
    bpy.context.view_layer.objects.active = objs[0]
    bpy.ops.export_scene.fbx(filepath=path, use_selection=True, object_types={'MESH', 'ARMATURE'}, mesh_smooth_type='FACE',
                             apply_unit_scale=True, apply_scale_options='FBX_SCALE_UNITS', axis_forward='-Y', axis_up='Z',
                             add_leaf_bones=False, primary_bone_axis='Y', secondary_bone_axis='X', use_armature_deform_only=True,
                             bake_anim=False, path_mode='COPY', embed_textures=True)
export([rig, body], os.path.join(OUT, "SK_Player.fbx"))

# ---- gore pieces: each limb part as a static mesh, pivot on its joint (what flies off when severed)
for pn in ("head", "upperarm_l", "forearm_l", "hand_l", "upperarm_r", "forearm_r", "hand_r", "leg_l", "leg_r"):
    pm = me.copy(); bm = bmesh.new(); bm.from_mesh(pm)
    keep = {vi for vi, p in part.items() if p == pn}
    bmesh.ops.delete(bm, geom=[f for f in bm.faces if sum(v.index in keep for v in f.verts) * 2 < len(f.verts)], context='FACES')
    bmesh.ops.delete(bm, geom=[v for v in bm.verts if not v.link_faces], context='VERTS')
    bmesh.ops.transform(bm, matrix=Matrix.Translation(-ad.bones[pn].head_local), verts=bm.verts)
    bm.to_mesh(pm); bm.free()
    po = bpy.data.objects.new("SM_Gore_" + pn, pm); bpy.context.scene.collection.objects.link(po)
    po.location.x = 3 + len(bpy.data.objects) * 0.6
    saved = po.location.copy(); po.location = (0, 0, 0)
    export([po], os.path.join(OUT, po.name + ".fbx")); po.location = saved
    print("PIECE", po.name, len(pm.polygons))
for o in list(bpy.data.objects):
    if o.name in ("Armature", "Cube"): bpy.data.objects.remove(o)
bpy.ops.wm.save_as_mainfile(filepath=os.path.join(OUT, "bloodbath_player_rig.blend"), copy=True)
