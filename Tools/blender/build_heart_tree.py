"""The Heart Tree: one huge climbable tree in the centre of the Dead Middle (replaces the monolith).
Uses the environment kit's giant_tree() recipe (same look as the other giant trees), about twice the size:
~70 m tall, a 12 m-wide trunk, 12 long branches you can stand on, roots that dive into the paving.
Leaf cards keep a normal size (~3 m) with more of them, so the canopy doesn't turn into giant flat shards.
Hanging lanterns (dark metal cage, warm glowing panes, pointed cap, rope) hang under the branches; each has an
empty "SOCKET_Lantern_NN" at its glow so Unreal can put a light there.
Run:  blender -b --factory-startup --python Tools/blender/build_heart_tree.py -- <project>/Art
Writes Art/Export/SM_GiantTree_Heart.fbx (import: Tools/ue_import_heart_tree.py).
"""
import bpy, os, sys, math, random

KIT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "build_env_kit.py")
src = open(KIT).read()
# Load only the kit's palette, materials and recipes (not its build-everything section).
exec(compile(src.split("# ---------------------------------------------------------------- build + export")[0], KIT, "exec"))
PALETTE["M_LanternGlow"] = (1.0, 0.62, 0.22)   # warm flame colour (emissive in Unreal)

HEIGHT, TRUNK_R, BRANCHES, SEED = 70.0, 6.0, 12, 11
LANTERNS = 12
L_SCALE = 1.6          # lanterns are read from the ground 10-30 m below: chunky, Gorilla-Tag-readable

def lantern(b, top, drop, s, rr):
    """Rope from 'top' (underside of a branch) down 'drop' metres to a 4-post cage lantern. Returns the glow centre."""
    hang = top - Vector((0, 0, drop))
    yaw = rr.uniform(0, math.pi / 2)
    rope_mid = (top + hang) * 0.5
    b.box((0.05 * s, 0.05 * s, drop), "M_Wood", at=tuple(rope_mid), rot_z=yaw)                    # rope
    b.box((0.16 * s, 0.03 * s, 0.16 * s), "M_Metal", at=tuple(hang + Vector((0, 0, 0.02 * s))), rot_z=yaw)  # ring
    b.cone(0.30 * s, 0.03 * s, 0.24 * s, 4, "M_Metal", at=tuple(hang - Vector((0, 0, 0.26 * s))),
           rot=Matrix.Rotation(yaw + math.pi / 4, 4, 'Z'))                                          # pointed cap
    b.box((0.50 * s, 0.50 * s, 0.06 * s), "M_Metal", at=tuple(hang - Vector((0, 0, 0.30 * s))), rot_z=yaw)  # top plate
    glow = hang - Vector((0, 0, 0.58 * s))
    b.box((0.36 * s, 0.36 * s, 0.50 * s), "M_LanternGlow", at=tuple(glow), rot_z=yaw)             # glowing panes
    for cx, cy in ((-1, -1), (1, -1), (-1, 1), (1, 1)):                                            # corner posts
        off = Matrix.Rotation(yaw, 3, 'Z') @ Vector((cx * 0.2 * s, cy * 0.2 * s, 0))
        b.box((0.06 * s, 0.06 * s, 0.56 * s), "M_Metal", at=tuple(glow + off), rot_z=yaw)
    b.box((0.50 * s, 0.50 * s, 0.06 * s), "M_Metal", at=tuple(hang - Vector((0, 0, 0.86 * s))), rot_z=yaw)  # base
    return glow

bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.context.scene.unit_settings.system = 'METRIC'
col = bpy.data.collections.new("HeartTree")
bpy.context.scene.collection.children.link(col)

b = Builder()
ends = []
giant_tree(b, HEIGHT, TRUNK_R, BRANCHES, seed=SEED, card_scale=0.32, leaf_mult=6.0, branch_ends=ends)

rr = random.Random(77)
glows = []
for i, (p0, p1, rad) in enumerate(ends[:LANTERNS]):
    t = rr.uniform(0.35, 0.75)
    on = p0.lerp(p1, t)
    top = on - Vector((0, 0, rad * 0.9))                 # just under the branch surface
    glows.append(lantern(b, top, rr.uniform(1.8, 3.6), L_SCALE, rr))

ob = b.finish("SM_GiantTree_Heart", col)
sockets = []
for i, g in enumerate(glows):
    e = bpy.data.objects.new("SOCKET_Lantern_%02d" % (i + 1), None)
    col.objects.link(e)
    e.location = g
    e.parent = ob
    sockets.append(e)

bpy.ops.object.select_all(action='DESELECT')
ob.select_set(True)
for e in sockets: e.select_set(True)
bpy.context.view_layer.objects.active = ob
path = os.path.join(FBX_DIR, "SM_GiantTree_Heart.fbx")
bpy.ops.export_scene.fbx(filepath=path, use_selection=True, object_types={'MESH', 'EMPTY'}, mesh_smooth_type='FACE',
                         apply_unit_scale=True, apply_scale_options='FBX_SCALE_UNITS', bake_space_transform=False,
                         axis_forward='-Y', axis_up='Z', add_leaf_bones=False)
bpy.ops.wm.save_as_mainfile(filepath=os.path.join(os.path.dirname(FBX_DIR), "heart_tree.blend"))
print("HEART", path, "faces", len(ob.data.polygons), "size", tuple(round(d, 1) for d in ob.dimensions),
      "mats", [m.name for m in ob.data.materials], "lanterns", len(glows),
      "lowest_lantern_z", round(min(g.z for g in glows), 1) if glows else None)
