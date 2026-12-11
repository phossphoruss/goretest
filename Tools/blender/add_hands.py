"""Gives the BLOODBATH player Gorilla-Tag-style hands with separate fingers.

Reads  Art/Character/bloodbath_player_rig.blend  (made by rerig_player.py; not modified)
Writes Art/Character/bloodbath_player.blend, SK_Player.fbx (whole body), SK_PlayerArms.fbx (arms only,
same skeleton, for the first-person view) and the hand gore pieces SM_Gore_hand_l/r.fbx.

Hands follow Gilla's look: arm tapering to a narrow wrist, one smooth blended hand with 2 fingers + thumb,
in the character's own skin (Gilla hands match the face colour). 3 bones per digit.
Bones added per side (s = l/r):
  thumb_01_s..03_s, index_01_s..03_s, middle_01_s..03_s   (parent chain from hand_s)
  grip_s   head = where a held handle sits, tail points out of the palm (the palm normal). Use as the grip socket.
Weights: built on simple parts (knuckles shared 50/50), then copied onto the remeshed surface.
Run:  blender -b --python Tools/blender/add_hands.py -- <project dir>
"""
import bpy, bmesh, os, sys, math
from mathutils import Vector

PROJ = sys.argv[sys.argv.index("--") + 1]
CHAR = os.path.join(PROJ, "Art", "Character")
bpy.context.preferences.filepaths.save_version = 0  # no .blend1 copies
bpy.ops.wm.open_mainfile(filepath=os.path.join(CHAR, "bloodbath_player_rig.blend"))
bpy.context.preferences.filepaths.save_version = 0

rig = bpy.data.objects["Player_Rig"]
body = bpy.data.objects["SK_Player"]
ad = rig.data

# ---------- hand frames (armature space == world, rig sits at origin) ----------
def frame(side):
    hb = ad.bones["hand_" + side]
    head, tail = hb.head_local.copy(), hb.tail_local.copy()
    d = (tail - head).normalized()                          # along the hand
    n = Vector((0, 0, -1)); n = (n - d * n.dot(d)).normalized()   # palm normal (palms down/in in the rest pose)
    k = Vector((0, -1, 0)); k = (k - d * k.dot(d) - n * k.dot(n)).normalized()  # thumb side = character front (-Y)
    return head, d, n, k

# Gilla-style: long thin splayed fingers. Offsets/radii are fractions of the palm half-width W (measured from the wrist).
FINGERS = [  # name, side offset (x W, + = thumb side), length scale, radius (x W)   -- 2 fingers + thumb, like Gilla
    ("index", 0.34, 1.00, 0.33),
    ("middle", -0.34, 0.97, 0.33),
]
SEG = (0.048, 0.036, 0.030)   # long fingers: ~65% of the hand, like Gorilla Tag
PALM_LEN = 0.065                # short, flat palm
WRIST_SCALE = 0.58     # the forearm tapers to a narrow wrist...
WRIST_FLATTEN = 0.62   # ...and flattens (thickness only), so the wrist is already palm-shaped: no collar

def finger_chain(side, head, d, n, k, W, H):
    """Returns {bone_name: (head, tail, radius)} for one hand."""
    chains = {}
    for name, off, scale, rad in FINGERS:
        base = head + d * (PALM_LEN - 0.015) + k * off * W * 0.95
        fd = (d + k * off * 0.04 + n * 0.08).normalized()       # parallel and close together, slight natural curl
        p = base
        for i, L in enumerate(SEG):
            q = p + fd * L * scale
            chains[f"{name}_0{i + 1}_{side}"] = (p.copy(), q.copy(), rad * W * (1.0 - 0.1 * i))
            fd = (fd + n * 0.07).normalized()                  # each joint curls a little more
            p = q
    tb = head + d * 0.026 + k * W * 0.50 + n * H * 0.10          # thumb root sits inside the palm's thumb edge
    td = (d * 0.65 + k * 0.72 + n * 0.10).normalized()           # small stub angled out ~45 deg in the palm plane
    p = tb
    for i, L in enumerate((0.033, 0.027, 0.022)):         # thumb made bigger (user, 2026-12-11)
        q = p + td * L
        chains[f"thumb_0{i + 1}_{side}"] = (p.copy(), q.copy(), 0.34 * W * (1.0 - 0.12 * i))
        td = (td + n * 0.06 + d * 0.08).normalized()
        p = q
    return chains

# ---------- mesh prep: drop the old mitten hands, taper the wrists, measure them ----------
bm = bmesh.new(); bm.from_mesh(body.data)
deform = bm.verts.layers.deform.verify()
uvl = bm.loops.layers.uv.verify()
gid = {g.name: g.index for g in body.vertex_groups}
def group(name):
    if name not in gid:
        gid[name] = body.vertex_groups.new(name=name).index
    return gid[name]
for side in ("l", "r"):
    hg = gid["hand_" + side]
    dead = [f for f in bm.faces if any(hg in v[deform] and v[deform][hg] > 0.5 for v in f.verts)]  # incl. the old wrist band
    bmesh.ops.delete(bm, geom=dead, context='FACES')
bmesh.ops.delete(bm, geom=[v for v in bm.verts if not v.link_faces], context='VERTS')

wrist = {}
for side in ("l", "r"):
    head, d, n, k = frame(side)
    # The source forearm is two coincident shells, so the wrist has two open 6-vertex rings. Walk each along its
    # real boundary edges; the palm grows from the first, the other is capped (it sits hidden inside the palm).
    near = lambda e: e.is_boundary and all((v.co - head).length < 0.16 for v in e.verts)
    bedges = {e for e in bm.edges if near(e)}
    loops = []
    while bedges:
        e0 = bedges.pop(); loop = [e0.verts[0], e0.verts[1]]
        while True:
            nxt = [e for e in loop[-1].link_edges if e in bedges]
            if not nxt: break
            bedges.discard(nxt[0]); v = nxt[0].other_vert(loop[-1])
            if v is loop[0]: break
            loop.append(v)
        loops.append(loop)
    print("WRIST_LOOPS", side, [len(l) for l in loops])
    loop = loops[0]
    ang = lambda v: math.atan2((v.co - head).dot(n), (v.co - head).dot(k))
    area = sum(math.sin(ang(loop[(i + 1) % len(loop)]) - ang(loop[i])) for i in range(len(loop)))
    if area < 0: loop.reverse()                               # same winding for both hands
    c = sum((v.co for v in loop), Vector()) / len(loop)
    for v in [v for l in loops for v in l]:                   # taper both shells toward the wrist centre (across the arm only)
        off = v.co - c; along = d * off.dot(d)
        nn = n * off.dot(n)
        v.co = c + along + (off - along - nn) * WRIST_SCALE + nn * WRIST_SCALE * WRIST_FLATTEN
    W = max(abs((v.co - c).dot(k)) for v in loop) * 1.12        # palm half-width
    H = max(abs((v.co - c).dot(n)) for v in loop)                 # palm half-thickness at the wrist
    wrist[side] = (loop, c, W, H, loops, [v.co.copy() for v in loop])
    print("WRIST", side, "verts", len(loop), "W", round(W, 3), "H", round(H, 3))

# ---------- bones ----------
bpy.context.view_layer.objects.active = rig
bpy.ops.object.mode_set(mode='EDIT')
all_chains = {}
for side in ("l", "r"):
    head, d, n, k = frame(side)
    # build the fingers around the arm MESH's wrist centre (it sits off the bone line), so they come out of the
    # front of the palm instead of hanging under it
    ch = finger_chain(side, wrist[side][1], d, n, k, wrist[side][2], wrist[side][3])
    all_chains[side] = (ch, head, d, n, k)
    for bn, (h, t, _r) in ch.items():
        b = ad.edit_bones.new(bn); b.head = h; b.tail = t
        b.align_roll(n)                                    # bone Z ~ palm normal: curl is a rotation about bone X
        idx = int(bn.split("_")[1])
        b.parent = ad.edit_bones["hand_" + side] if idx == 1 else ad.edit_bones[bn.replace(f"_0{idx}_", f"_0{idx - 1}_")]
    g = ad.edit_bones.new("grip_" + side)
    g.head = wrist[side][1] + d * (PALM_LEN * 0.55) + n * (wrist[side][3] + 0.02)
    g.tail = g.head + n * 0.03
    g.align_roll(d)
    g.parent = ad.edit_bones["hand_" + side]
bpy.ops.object.mode_set(mode='OBJECT')

# ---------- hand geometry ----------
# Each hand is first built from simple parts (palm slab, finger and thumb tubes, a short wrist stub that sits inside the
# arm end), each part already weighted to its bones. The parts are voxel-remeshed into ONE smooth surface, so the fingers
# grow out of the palm instead of being sausages stuck on, decimated back to a VR-friendly count, and the bone weights
# are copied from the parts onto the new surface (nearest point, interpolated). Then it is joined to the body.
from mathutils.bvhtree import BVHTree
from mathutils import interpolate

# find the skin: the material of the forearm faces, and the flattest patch of its texture they use
def find_skin():
    gi = {gid["forearm_l"], gid["forearm_r"], gid["upperarm_l"], gid["upperarm_r"]}
    me = body.data
    fa = [p for p in me.polygons if all(any(g.group in gi and g.weight > 0.5 for g in me.vertices[vi].groups) for vi in p.vertices)]
    mi = max(set(p.material_index for p in fa), key=lambda m: sum(p.material_index == m for p in fa))
    mat = me.materials[mi]
    img = next(nd.image for nd in mat.node_tree.nodes if nd.type == 'TEX_IMAGE' and nd.image)
    w, h = img.size; px = img.pixels[:]
    def col(u, v):
        x = int((u % 1.0) * (w - 1)); y = int((v % 1.0) * (h - 1)); i = (y * w + x) * 4
        return px[i:i + 3]
    uvs = [me.uv_layers.active.data[li].uv.copy() for p in fa for li in p.loop_indices]
    cols = [col(*uv) for uv in uvs]
    # target = the colour the forearm has at the wrist end (the arm texture brightens toward the hand), so arm and
    # hand meet in the same colour
    head_l = ad.bones["hand_l"].head_local; d_l = (ad.bones["hand_l"].tail_local - head_l).normalized()
    wuv = [me.uv_layers.active.data[li].uv.copy() for p in fa for li, vi in zip(p.loop_indices, p.vertices)
           if abs((me.vertices[vi].co - head_l).dot(d_l)) < 0.003]
    wc = [col(*uv) for uv in wuv] or cols
    med = [sorted(c[i] for c in wc)[len(wc) // 2] for i in range(3)]
    best = None
    for uv in uvs[::2]:
        # neighbourhood of +-0.012 uv: want close to the median skin colour and low variation
        sm = [col(uv.x + dx * 0.006, uv.y + dy * 0.006) for dx in (-2, -1, 0, 1, 2) for dy in (-2, -1, 0, 1, 2)]
        err = sum(sum((s_[i] - med[i]) ** 2 for i in range(3)) for s_ in sm)
        if best is None or err < best[0]: best = (err, uv.copy())
    print("SKIN material", mat.name, "image", img.name, "median", [round(x, 3) for x in med], "uv", tuple(round(x, 3) for x in best[1]), "err", round(best[0], 4))
    return mi, best[1]

SKIN_MAT, SKIN_UV = find_skin()
uvl = bm.loops.layers.uv.verify()
# cap the hidden second forearm shell; the main wrist loop is stitched to the hand below
for side in ("l", "r"):
    for extra in wrist[side][4][1:]:
        # hidden inside the arm: cap it 1 cm back from the wrist (a pushed-in fan) so it never shows at the seam
        _c = wrist[side][1]; _d = frame(side)[1]
        mid = bm.verts.new(_c - _d * 0.01)
        mid[deform][group("forearm_" + side)] = 1.0   # weighted like the arm end it caps
        for i in range(len(extra)):
            f = bm.faces.new((extra[i], extra[(i + 1) % len(extra)], mid)); f.material_index = SKIN_MAT
            for l in f.loops: l[uvl].uv = SKIN_UV
bm.to_mesh(body.data); bm.free(); body.data.update()

def part_mesh(side):
    ch, head, d, n, k = all_chains[side]
    loop, c, W, H = wrist[side][:4]
    hm = bmesh.new(); dl = hm.verts.layers.deform.verify()
    def ring(cc, a, b, r_a, r_b, sides):
        return [hm.verts.new(cc + a * math.cos(2 * math.pi * i / sides) * r_a + b * math.sin(2 * math.pi * i / sides) * r_b) for i in range(sides)]
    def tube(rings, caps=True):
        for r0, r1 in zip(rings, rings[1:]):
            for i in range(len(r0)):
                j = (i + 1) % len(r0); hm.faces.new((r0[i], r0[j], r1[j], r1[i]))
        if caps:
            hm.faces.new(list(reversed(rings[0]))); hm.faces.new(rings[-1])
    def weigh(verts, weights):
        for v in verts:
            for name, w in weights.items(): v[dl][group(name)] = w
    # palm: starts at the arm end's size and eases out to a hand, then narrows to the knuckles. The wrist end is
    # cut off again after remeshing and stitched to the arm, so the start only needs to be the right size.
    Wa = W / 1.12; Ha = H
    # wrist: the arm end's exact hexagon (so the cut loop after remeshing has the arm's shape), then the palm
    loc = [((p - c).dot(k), (p - c).dot(n)) for p in wrist[side][5]]
    hexr = [[hm.verts.new(c + d * t + k * x + n * y) for x, y in loc] for t in (-0.012, 0.004)]
    tube(hexr, caps=False); hm.faces.new(list(reversed(hexr[0])))
    sec = [(0.004, 1.00, 1.00), (0.022, 0.99, 0.92), (0.042, 0.96, 0.82), (PALM_LEN - 0.008, 0.91, 0.74), (PALM_LEN, 0.85, 0.68)]
    rs = [ring(c + d * t, k, n, Wa * sx, Ha * sy, 12) for t, sx, sy in sec]
    bmesh.ops.bridge_loops(hm, edges=[e for r in (hexr[1], rs[0]) for e in {e for v in r for e in v.link_edges if all(x in r for x in e.verts)}]
                           if False else [hm.edges.new((r[i], r[(i + 1) % len(r)])) if not hm.edges.get((r[i], r[(i + 1) % len(r)])) else hm.edges.get((r[i], r[(i + 1) % len(r)])) for r in (hexr[1], rs[0]) for i in range(len(r))])
    tube(rs, caps=False); hm.faces.new(rs[-1])
    weigh([v for r in hexr + rs for v in r], {"hand_" + side: 1.0})
    # webbing: a flat slab from the knuckles to a third of the first finger segment, joining the finger roots,
    # so after remeshing the fingers grow out of one paddle instead of being stuck on
    i1, m1 = ch[f"{FINGERS[0][0]}_01_{side}"], ch[f"{FINGERS[-1][0]}_01_{side}"]
    w0 = c + d * (PALM_LEN - 0.02); w1 = (i1[0].lerp(i1[1], 0.45) + m1[0].lerp(m1[1], 0.45)) * 0.5
    wl = Wa * 0.80; wh = Ha * 0.42
    web = [ring(w0, k, n, wl, wh, 12), ring(w1, k, n, wl * 0.9, wh * 0.8, 12)]
    tube(web); weigh(web[0], {"hand_" + side: 1.0})
    weigh(web[1], {"hand_" + side: 0.5, f"{FINGERS[0][0]}_01_{side}": 0.25, f"{FINGERS[-1][0]}_01_{side}": 0.25})
    for f in ["thumb"] + [x[0] for x in FINGERS]:
        segs = [ch[f"{f}_0{i}_{side}"] for i in (1, 2, 3)]
        fd = (segs[0][1] - segs[0][0]).normalized()
        a = (n - fd * n.dot(fd)).normalized(); b = fd.cross(a)
        pts = [segs[0][0] - fd * (0.008 if f == "thumb" else 0.02), segs[0][0], segs[0][1], segs[1][1], segs[2][1]]
        rads = [segs[0][2] * 1.25, segs[0][2] * 1.08, segs[0][2] * 0.95, segs[1][2] * 0.85, segs[2][2] * 0.72]
        frs = [ring(p, a, b, r * 0.85, r, 10) for p, r in zip(pts, rads)]
        tipdir = (pts[4] - pts[3]).normalized()
        frs.append(ring(pts[4] + tipdir * rads[4] * 0.45, a, b, rads[4] * 0.78, rads[4] * 0.85, 10))   # blunt tip
        tube(frs)
        bn = [f"{f}_0{i}_{side}" for i in (1, 2, 3)]
        weigh(frs[0] + frs[1], {bn[0]: 1.0}); weigh(frs[2], {bn[0]: 0.5, bn[1]: 0.5})
        weigh(frs[3], {bn[1]: 0.5, bn[2]: 0.5}); weigh(frs[4] + frs[5], {bn[2]: 1.0})
    me = bpy.data.meshes.new("hand_parts_" + side); hm.to_mesh(me); hm.free()
    src = bpy.data.objects.new("hand_parts_" + side, me); bpy.context.scene.collection.objects.link(src)
    for g in body.vertex_groups: src.vertex_groups.new(name=g.name)   # same group order/indices as the body
    return src

def blended_hand(side):
    src = part_mesh(side)
    dst = bpy.data.objects.new("hand_" + side + "_mesh", src.data.copy()); bpy.context.scene.collection.objects.link(dst)
    bpy.ops.object.select_all(action='DESELECT'); dst.select_set(True); bpy.context.view_layer.objects.active = dst
    rm = dst.modifiers.new("Remesh", 'REMESH'); rm.mode = 'VOXEL'; rm.voxel_size = 0.0026; rm.adaptivity = 0.0
    bpy.ops.object.modifier_apply(modifier=rm.name)
    sm = dst.modifiers.new("Smooth", 'SMOOTH'); sm.factor = 0.6; sm.iterations = 4
    bpy.ops.object.modifier_apply(modifier=sm.name)
    # same low-poly faceted style as the body (its arm is a 6-sided flat-shaded tube): few faces, flat shading
    dc = dst.modifiers.new("Decimate", 'DECIMATE'); dc.ratio = min(1.0, HAND_FACES / max(1, len(dst.data.polygons)))
    bpy.ops.object.modifier_apply(modifier=dc.name)
    # open the wrist end exactly at the arm's end plane; it is stitched to the arm after joining
    ch_, head_, d_, n_, k_ = all_chains[side]
    cut = wrist[side][1] + d_ * 0.004
    cbm = bmesh.new(); cbm.from_mesh(dst.data)
    bmesh.ops.bisect_plane(cbm, geom=cbm.verts[:] + cbm.edges[:] + cbm.faces[:], plane_co=cut, plane_no=d_, clear_inner=True)
    cbm.to_mesh(dst.data); cbm.free()
    # copy bone weights from the parts: nearest surface point, weights interpolated across that face
    sbm = bmesh.new(); sbm.from_mesh(src.data); sbm.faces.ensure_lookup_table(); sdl = sbm.verts.layers.deform.verify()
    tree = BVHTree.FromBMesh(sbm)
    for g in body.vertex_groups: dst.vertex_groups.new(name=g.name)
    dbm = bmesh.new(); dbm.from_mesh(dst.data); ddl = dbm.verts.layers.deform.verify()
    for v in dbm.verts:
        loc, _nrm, fi, _dist = tree.find_nearest(v.co)
        f = sbm.faces[fi]
        wts = interpolate.poly_3d_calc([x.co for x in f.verts], loc)
        acc = {}
        for x, w in zip(f.verts, wts):
            for gi, gw in x[sdl].items(): acc[gi] = acc.get(gi, 0.0) + gw * w
        tot = sum(acc.values()) or 1.0
        for gi, gw in acc.items():
            if gw / tot > 0.01: v[ddl][gi] = gw / tot
    # skin: map onto a flat patch of the body's own skin texture (Gilla hands match the face, which is this skin)
    uvl = dbm.loops.layers.uv.verify()
    for f in dbm.faces:
        f.smooth = False; f.material_index = 0
        for l in f.loops:
            l[uvl].uv = skin_uv(l.vert.co, side)
    dbm.to_mesh(dst.data); dbm.free(); sbm.free()
    dst.data.materials.clear(); dst.data.materials.append(body.data.materials[SKIN_MAT])
    bpy.data.objects.remove(src)
    print("HAND", side, "faces", len(dst.data.polygons))
    return dst

def skin_uv(co, side):
    o = co - wrist[side][1]          # relative to the wrist: the whole hand stays inside the flat skin patch
    return (SKIN_UV[0] + (o.x + o.y * 0.5) * SKIN_UV_SCALE, SKIN_UV[1] + (o.z + o.y * 0.5) * SKIN_UV_SCALE)
HAND_FACES = 320          # per hand, after decimation (body style is ~6-sided limbs)
SKIN_UV_SCALE = 0.05     # the whole hand spans ~0.01 uv: stays inside the flat skin patch

hand_objs = [blended_hand(s) for s in ("l", "r")]
bpy.ops.object.select_all(action='DESELECT')
for o in hand_objs: o.select_set(True)
body.select_set(True); bpy.context.view_layer.objects.active = body
bpy.ops.object.join()
body.data.update()

# stitch each hand's open wrist to the arm's open end loop: one surface, no lip, no overlap
bm = bmesh.new(); bm.from_mesh(body.data)
uvl = bm.loops.layers.uv.verify()
for side in ("l", "r"):
    c = wrist[side][1]
    edges = [e for e in bm.edges if e.is_boundary and all((v.co - c).length < 0.14 for v in e.verts)]
    # snap the hand's remeshed wrist edge onto the arm's hexagon, and blend its first 1.4 cm onto the arm's flat sides,
    # so the arm surface carries straight on into the palm (no groove at the join)
    _ch, _h, d, n, k = all_chains[side]
    hexp = [((p - c).dot(k), (p - c).dot(n)) for p in wrist[side][5]]
    armv = {v for v in {v for e in edges for v in e.verts} if min((v.co - p).length for p in wrist[side][5]) < 1e-5}
    hexa = sorted((math.atan2(y, x), x, y) for x, y in hexp)
    BLEND = 0.014
    hand_start = {v for v in bm.verts if v not in armv and -0.002 < (v.co - c).dot(d) < BLEND
                  and ((v.co - c) - d * (v.co - c).dot(d)).length < 0.1}
    for v in hand_start | ({v for e in edges for v in e.verts} - armv):
        off = v.co - c; x, y = off.dot(k), off.dot(n); t = off.dot(d)
        wgt = 1.0 if v in {v for e in edges for v in e.verts} else max(0.0, 1.0 - t / BLEND) ** 0.7
        a = math.atan2(y, x)
        for i in range(len(hexa)):          # the hexagon edge this direction crosses
            a0, x0, y0 = hexa[i]; a1, x1, y1 = hexa[(i + 1) % len(hexa)]
            span = (a1 - a0) % (2 * math.pi); rel = (a - a0) % (2 * math.pi)
            if rel <= span:
                dx, dy = math.cos(a), math.sin(a)
                den = dx * (y1 - y0) - dy * (x1 - x0)
                if abs(den) > 1e-9:
                    rr = (x0 * (y1 - y0) - y0 * (x1 - x0)) / den
                    v.co = v.co.lerp(c + d * t + k * dx * rr + n * dy * rr, wgt)
                break
    r = bmesh.ops.bridge_loops(bm, edges=edges)
    for f in r["faces"]:
        f.material_index = SKIN_MAT; f.smooth = False
        for l in f.loops:
            l[uvl].uv = skin_uv(l.vert.co, side)
    print("STITCH", side, "edges", len(edges), "faces", len(r["faces"]))
bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
bm.to_mesh(body.data); bm.free(); body.data.update()


# (The watch is a separate cosmetic: Tools/blender/build_watch_cosmetic.py)


# ---------- exports ----------
def export(objs, path):
    bpy.ops.object.select_all(action='DESELECT')
    for o in objs: o.select_set(True)
    bpy.context.view_layer.objects.active = objs[0]
    bpy.ops.export_scene.fbx(filepath=path, use_selection=True, object_types={'MESH', 'ARMATURE'}, mesh_smooth_type='FACE',
                             apply_unit_scale=True, apply_scale_options='FBX_SCALE_UNITS', axis_forward='-Y', axis_up='Z',
                             add_leaf_bones=False, primary_bone_axis='Y', secondary_bone_axis='X', use_armature_deform_only=False,
                             bake_anim=False, path_mode='COPY', embed_textures=True)

export([rig, body], os.path.join(CHAR, "SK_Player.fbx"))

def subset(name, keep_groups, cap_holes=False):
    """Copy of the body keeping only faces whose vertices all belong (mostly) to keep_groups."""
    me = body.data.copy(); me.name = name
    o = bpy.data.objects.new(name, me); bpy.context.scene.collection.objects.link(o)
    for g in body.vertex_groups: o.vertex_groups.new(name=g.name)
    o.parent = rig; o.modifiers.new("Armature", 'ARMATURE').object = rig
    keep = {o.vertex_groups[g].index for g in keep_groups if g in o.vertex_groups}
    bm = bmesh.new(); bm.from_mesh(me); dl = bm.verts.layers.deform.verify()
    def ok(v):
        w = v[dl]; tot = sum(w.values()) or 1.0
        return sum(x for gi, x in w.items() if gi in keep) / tot > 0.5
    bmesh.ops.delete(bm, geom=[f for f in bm.faces if not all(ok(v) for v in f.verts)], context='FACES')
    bmesh.ops.delete(bm, geom=[v for v in bm.verts if not v.link_faces], context='VERTS')
    if cap_holes:   # close the cut ends (e.g. the shoulders of the first-person arms) so no hole shows
        bmesh.ops.holes_fill(bm, edges=[e for e in bm.edges if e.is_boundary], sides=0)
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
    bm.to_mesh(me); bm.free()
    return o

hand_bones = lambda s: ["hand_" + s] + [f"{f}_0{i}_{s}" for f in ["thumb"] + [x[0] for x in FINGERS] for i in (1, 2, 3)]
arm_groups = [b + "_" + s for s in ("l", "r") for b in ("upperarm", "forearm")] + hand_bones("l") + hand_bones("r")
arms = subset("SK_PlayerArms", arm_groups, cap_holes=True)
export([rig, arms], os.path.join(CHAR, "SK_PlayerArms.fbx"))

# hand gore pieces (palm + fingers in the rest pose), pivot on the wrist
for s in ("l", "r"):
    o = subset("SM_Gore_hand_" + s + "_new", hand_bones(s), cap_holes=True)
    o.modifiers.clear(); o.parent = None
    me = o.data
    piv = ad.bones["hand_" + s].head_local
    for v in me.vertices: v.co -= piv
    for g in list(o.vertex_groups): o.vertex_groups.remove(g)
    old = bpy.data.objects.get("SM_Gore_hand_" + s)
    if old: bpy.data.objects.remove(old)
    o.name = "SM_Gore_hand_" + s
    export([o], os.path.join(CHAR, o.name + ".fbx"))
    o.location = (2.0 if s == "l" else -2.0, 1.0, 0.4)

nb = len([b for b in ad.bones if b.name.split("_")[0] in ("thumb", "index", "middle", "ring", "pinky")])
print("HANDS_DONE finger_bones=%d body_verts=%d arms_verts=%d" % (nb, len(body.data.vertices), len(arms.data.vertices)))
arms.location.y = 1.2  # side by side in the saved file so both are visible
bpy.ops.wm.save_as_mainfile(filepath=os.path.join(CHAR, "bloodbath_player.blend"))
