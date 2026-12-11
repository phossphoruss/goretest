"""Solid severed pieces (no more hollow limbs).

For every place the body can be cut (head, upper arms, forearms, hands, legs) this cuts the CURRENT player mesh
(Art/Character/SK_Player.fbx) with a plane at that joint, keeps everything beyond it (the whole lost limb, as ONE
piece: an upper-arm cut gives upper arm + forearm + hand), and closes the cut with a flat "flesh" face. That face gets
a planar UV centred on the cut (0.5, 0.5 = middle of the limb, edge = the skin) so M_GoreFlesh can paint an anatomy
cross-section on it: skin, fat, muscle, bone and marrow.

Pivot of each piece = its joint (the cut); rest pose; same units/axes as the player export.
Writes Art/Character/SM_Gore_<part>.fbx (replaces the old hollow per-part pieces).  Does not touch any .blend.
Run:  blender -b --python Tools/blender/build_gore_pieces.py -- <project>
"""
import bpy, bmesh, os, sys, math
from mathutils import Vector
from mathutils.geometry import intersect_point_line

PROJ = sys.argv[sys.argv.index("--") + 1]
CHAR = os.path.join(PROJ, "Art", "Character")
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.fbx(filepath=os.path.join(CHAR, "SK_Player.fbx"))
rig = bpy.data.objects["Player_Rig"]; body = bpy.data.objects["SK_Player"]
RW, MW = rig.matrix_world, body.matrix_world
bone_head = lambda n: RW @ rig.data.bones[n].head_local
bone_tail = lambda n: RW @ rig.data.bones[n].tail_local
FINGERS = ("index", "middle", "thumb")
hand = lambda s: ["hand_" + s, "grip_" + s] + [f"{f}_0{i}_{s}" for f in FINGERS for i in (1, 2, 3)]

flesh = bpy.data.materials.get("M_GoreFlesh") or bpy.data.materials.new("M_GoreFlesh")
flesh.diffuse_color = (0.55, 0.05, 0.05, 1)


def build(name, point, normal, keep_groups, limb_line=None, limb_radius=0.0, side=None, pivot=None, flood=True):
    """Plane cut at point (normal points INTO the piece), keep the far side, close the cut."""
    me = body.data.copy(); me.name = name
    bm = bmesh.new(); bm.from_mesh(me)
    bmesh.ops.transform(bm, matrix=MW, verts=bm.verts)          # world space (metres), same as the bones
    dl = bm.verts.layers.deform.verify()
    gidx = {g.name: g.index for g in body.vertex_groups}
    keep = {gidx[g] for g in keep_groups if g in gidx}
    res = bmesh.ops.bisect_plane(bm, geom=bm.verts[:] + bm.edges[:] + bm.faces[:], plane_co=point, plane_no=normal,
                                 clear_inner=True)               # inner = behind the normal = the body side
    # The plane is infinite: of what's left, keep only the limb (near its line / on its side / owned by its bones).
    def owned(f):
        tot = 0.0; mine = 0.0
        for v in f.verts:
            w = v[dl]; tot += sum(w.values()); mine += sum(x for gi, x in w.items() if gi in keep)
        return tot > 0 and mine / tot > 0.5
    def near(f):
        c = f.calc_center_median()
        if limb_line:
            q, t = intersect_point_line(c, *limb_line)
            if (c - q).length > limb_radius: return False
        if side is not None and (c - point).dot(side) < 0: return False
        return True
    # flood from faces the limb's bones own, through faces near the limb
    seeds = [f for f in bm.faces if owned(f) and near(f)]
    good = set(seeds); stack = list(seeds) if flood else []   # no flood: only faces the limb's own bones own
    while stack:
        f = stack.pop()
        for e in f.edges:
            for g in e.link_faces:
                if g not in good and near(g): good.add(g); stack.append(g)
    bmesh.ops.delete(bm, geom=[f for f in bm.faces if f not in good], context='FACES')
    bmesh.ops.delete(bm, geom=[v for v in bm.verts if not v.link_faces], context='VERTS')
    # close the cut (and any other opening) -> solid: walk every open edge loop and fan it shut from its centre
    before = set(bm.faces)
    bmesh.ops.remove_doubles(bm, verts=bm.verts[:], dist=0.0005)   # coincident shells (the wrist) -> one surface
    for _ in range(3):
        bnd = [e for e in bm.edges if e.is_boundary]
        if not bnd: break
        used = set()
        for e0 in bnd:
            if e0 in used: continue
            loop = [e0.verts[0]]; cur = e0.verts[1]; prev_e = e0; used.add(e0)
            while cur is not loop[0] and len(loop) < 2000:
                loop.append(cur)
                nxt = [e for e in cur.link_edges if e.is_boundary and e not in used]
                if not nxt: break
                prev_e = nxt[0]; used.add(prev_e); cur = prev_e.other_vert(cur)
            if len(loop) < 3: continue
            c = bm.verts.new(sum((v.co for v in loop), Vector()) / len(loop))
            for i in range(len(loop)):
                try: bm.faces.new((loop[i], loop[(i + 1) % len(loop)], c))
                except ValueError: pass
    caps = [f for f in bm.faces if f not in before]
    bm.normal_update()
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
    # cut faces: flesh material + UV centred on the cut, radius 0.5 at the skin
    if "M_GoreFlesh" not in [m.name for m in me.materials]: me.materials.append(flesh)
    mi = [m.name for m in me.materials].index("M_GoreFlesh")
    uvl = bm.loops.layers.uv.verify()
    if caps:
        cv = {v for f in caps for v in f.verts}
        cen = sum((v.co for v in cv), Vector()) / len(cv)
        n = normal.normalized(); a = n.orthogonal().normalized(); b = n.cross(a)
        rmax = max(((v.co - cen) - n * (v.co - cen).dot(n)).length for v in cv) or 1.0
        for f in caps:
            f.material_index = mi
            for l in f.loops:
                d = l.vert.co - cen
                l[uvl].uv = (0.5 + d.dot(a) / (2 * rmax), 0.5 + d.dot(b) / (2 * rmax))
    bmesh.ops.translate(bm, vec=-(pivot if pivot is not None else point), verts=bm.verts)   # pivot on the bone's joint (what the game poses)
    closed = sum(1 for e in bm.edges if len(e.link_faces) != 2)
    bm.to_mesh(me); bm.free()
    o = bpy.data.objects.new(name, me); bpy.context.scene.collection.objects.link(o)
    print("PIECE", name, "faces", len(me.polygons), "cut faces", len(caps), "open/odd edges", closed)
    return o


def export(o):
    for x in bpy.data.objects: x.select_set(False)
    o.select_set(True); bpy.context.view_layer.objects.active = o
    bpy.ops.export_scene.fbx(filepath=os.path.join(CHAR, o.name + ".fbx"), use_selection=True, object_types={'MESH'},
                             mesh_smooth_type='FACE', apply_unit_scale=True, apply_scale_options='FBX_SCALE_UNITS',
                             axis_forward='-Y', axis_up='Z', bake_anim=False, path_mode='COPY', embed_textures=True)


pieces = []
for s in ("l", "r"):
    sh, el, wr = bone_head("upperarm_" + s), bone_head("forearm_" + s), bone_head("hand_" + s)
    tip = wr + (wr - el).normalized() * 0.20
    line = (sh, tip)
    pieces.append(build("SM_Gore_upperarm_" + s, sh, (el - sh).normalized(), ["upperarm_" + s, "forearm_" + s] + hand(s), line, 0.15))
    pieces.append(build("SM_Gore_forearm_" + s, el, (wr - el).normalized(), ["forearm_" + s] + hand(s), line, 0.22))
    pieces.append(build("SM_Gore_hand_" + s, wr, (wr - el).normalized(), hand(s), line, 0.22))
    # legs: the leg bones start in the middle of the pelvis, so cut level with the top of the leg, on its own side
    lg = "leg_" + s
    gi = body.vertex_groups[lg].index
    zs = [(MW @ v.co).z for v in body.data.vertices if any(g.group == gi and g.weight > 0.9 for g in v.groups)]
    ztop = max(zs) - 0.01 if zs else bone_head(lg).z
    out = (bone_tail(lg) - bone_head(lg)); out.z = 0; out.normalize()
    pt = Vector((bone_head(lg).x, bone_head(lg).y, ztop))
    pieces.append(build("SM_Gore_" + lg, pt, Vector((0, 0, -1)), [lg], None, 0.0, side=out, pivot=bone_head(lg), flood=False))
hp = bone_head("head")
pieces.append(build("SM_Gore_head", hp, Vector((0, 0, 1)), ["head"], (hp, bone_tail("head")), 0.40))
for o in pieces: export(o)
print("GORE_PIECES_DONE", len(pieces))
