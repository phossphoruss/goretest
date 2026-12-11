"""BLOODBATH low-poly environment kit. Run headless:
  blender -b --factory-startup --python Tools/blender/build_env_kit.py -- <out_dir>
Builds every prop with flat-shaded low-poly geometry, pivot at ground level, a small shared palette of
materials, and UCX_ convex collision for Unreal. Saves Art/bloodbath_environment.blend and one FBX per prop.
Deterministic (fixed seed) so re-running gives identical assets.
"""
import bpy, bmesh, math, os, random, sys
from mathutils import Vector, Matrix

OUT = sys.argv[sys.argv.index("--") + 1] if "--" in sys.argv else os.path.abspath("Art")
FBX_DIR = os.path.join(OUT, "Export")
os.makedirs(FBX_DIR, exist_ok=True)
rng = random.Random(1337)

# ---------------------------------------------------------------- palette (muted, natural)
PALETTE = {
    "M_Bark":      (0.16, 0.10, 0.07),
    "M_Pine":      (0.09, 0.17, 0.11),
    "M_Leaf":      (0.20, 0.27, 0.10),
    "M_LeafDry":   (0.36, 0.30, 0.12),
    "M_Rock":      (0.30, 0.30, 0.29),
    "M_RockMoss":  (0.22, 0.27, 0.17),
    "M_Stone":     (0.45, 0.42, 0.37),
    "M_StoneDark": (0.20, 0.19, 0.18),
    "M_Wood":      (0.30, 0.20, 0.12),
    "M_WoodOld":   (0.24, 0.21, 0.17),
    "M_Metal":     (0.13, 0.13, 0.14),
    "M_Rust":      (0.32, 0.14, 0.07),
    "M_Grass":     (0.17, 0.24, 0.09),
    "M_Cloth":     (0.30, 0.05, 0.04),   # BLOODBATH red, used sparingly (Dead Middle banners)
    "M_Plaster":   (0.42, 0.38, 0.32),
    "M_Timber":    (0.11, 0.075, 0.05),
    "M_RoofSlate": (0.085, 0.08, 0.08),
    "M_RoofThatch":(0.27, 0.21, 0.11),
    "M_Window":    (0.015, 0.02, 0.025),
    "M_BannerTint":(0.8, 0.8, 0.8),        # tinted per district in Unreal (per-instance colour)
    "M_Flower":    (0.45, 0.38, 0.12),
    "M_LeafCard":  (0.20, 0.27, 0.10),
    "M_NeedleCard":(0.09, 0.17, 0.11),
    "M_LeafCardDry":(0.36, 0.30, 0.12),
}

def material(name):
    m = bpy.data.materials.get(name)
    if m: return m
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    bsdf = m.node_tree.nodes.get("Principled BSDF")
    c = PALETTE[name]
    bsdf.inputs["Base Color"].default_value = (*c, 1)
    bsdf.inputs["Roughness"].default_value = 0.35 if name in ("M_Metal",) else 0.9
    m.diffuse_color = (*c, 1)
    return m

# ---------------------------------------------------------------- mesh building helpers
class Builder:
    """Accumulates parts (each with its own material) into one bmesh."""
    def __init__(self):
        self.bm = bmesh.new()
        self.mats = []
        self.uv = self.bm.loops.layers.uv.verify()
        self.clump = self.bm.faces.layers.int.new("clump")   # 0 = solid, k>0 = foliage clump k
        self.centres = [None]

    def tube(self, pts, radii, segs, mat, jitter=0.0, cap_end=True, plain_tip=False):
        """Continuous organic tube through pts (trunks, branches, roots)."""
        bm = self.bm
        rings = []
        side = None
        for i, p in enumerate(pts):
            p = Vector(p)
            t = (Vector(pts[min(i + 1, len(pts) - 1)]) - Vector(pts[max(i - 1, 0)])).normalized()
            if side is None:                       # parallel transport: rings never twist or pinch
                side = t.cross(Vector((0, 0, 1)))
                if side.length < 0.3: side = Vector((1, 0, 0))
            side = (side - t * side.dot(t)).normalized(); up = t.cross(side).normalized()   # (side, up, t) right-handed: faces point outward
            ring = []
            for k in range(segs):
                a = 2 * math.pi * k / segs
                # plain_tip: the extra tip ring takes no random numbers, so every other prop's layout is unchanged
                rr = radii[i] if (plain_tip and i == len(pts) - 1) else radii[i] * (1 + rng.uniform(-jitter, jitter))
                ring.append(bm.verts.new(p + (side * math.cos(a) + up * math.sin(a)) * rr))
            rings.append(ring)
        idx = self._mat_index(mat)
        faces = []
        for i in range(len(rings) - 1):
            for k in range(segs):
                faces.append(bm.faces.new((rings[i][k], rings[i][(k + 1) % segs], rings[i + 1][(k + 1) % segs], rings[i + 1][k])))
        if cap_end: faces.append(bm.faces.new(rings[-1]))                                   # end cap faces along the tube
        for f in faces: f.material_index = idx
        return rings

    def leaf_cards(self, centre, radius, n, mat, card=1.0, squash=0.75, seed=0):
        """Clump of crossed alpha cards (leaf texture). No collision in Unreal: you can climb in and hide."""
        r = random.Random(seed)
        bm = self.bm
        centre = Vector(centre)
        self.centres.append(centre)
        cid = len(self.centres) - 1
        idx = self._mat_index(mat)
        for _ in range(n):
            d = Vector((r.gauss(0, 1), r.gauss(0, 1), r.gauss(0, 1))).normalized() * radius * (r.random() ** 0.4) * 0.8
            d.z *= squash
            c = centre + d
            rot = (Matrix.Rotation(r.uniform(0, 6.28), 3, 'Z') @ Matrix.Rotation(r.uniform(0.2, 1.4), 3, 'X'))
            sz = radius * card * r.uniform(0.85, 1.2)
            corners = [(-1, -1), (1, -1), (1, 1), (-1, 1)]
            vs = [bm.verts.new(c + rot @ Vector((x * sz / 2, y * sz / 2, 0))) for x, y in corners]
            f = bm.faces.new(vs)
            f.material_index = idx
            f[self.clump] = cid
            for loop, (x, y) in zip(f.loops, corners):
                loop[self.uv].uv = ((x + 1) / 2, (y + 1) / 2)

    def _mat_index(self, mat):
        if mat not in self.mats: self.mats.append(mat)
        return self.mats.index(mat)

    def _take(self, geom_verts, mat, jitter=0.0, seed_scale=1.0):
        faces = {f for v in geom_verts for f in v.link_faces}
        idx = self._mat_index(mat)
        for f in faces: f.material_index = idx
        if jitter:
            for v in geom_verts:
                v.co += Vector((rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-1, 1))) * jitter
        return geom_verts

    def cone(self, r1, r2, h, segs, mat, at=(0, 0, 0), jitter=0.0, rot=None):
        ret = bmesh.ops.create_cone(self.bm, cap_ends=True, cap_tris=False, segments=segs,
                                    radius1=r1, radius2=r2, depth=h)
        vs = ret["verts"]
        m = Matrix.Translation(Vector(at) + Vector((0, 0, h / 2)))
        if rot: m = Matrix.Translation(Vector(at)) @ rot @ Matrix.Translation((0, 0, h / 2))
        bmesh.ops.transform(self.bm, matrix=m, verts=vs)
        return self._take(vs, mat, jitter)

    def ico(self, r, mat, at=(0, 0, 0), subdiv=1, scale=(1, 1, 1), jitter=0.0):
        ret = bmesh.ops.create_icosphere(self.bm, subdivisions=subdiv, radius=r)
        vs = ret["verts"]
        bmesh.ops.transform(self.bm, matrix=Matrix.Translation(at) @ Matrix.Diagonal((*scale, 1)), verts=vs)
        return self._take(vs, mat, jitter)

    def box(self, size, mat, at=(0, 0, 0), rot_z=0.0, jitter=0.0, tilt=(0, 0)):
        ret = bmesh.ops.create_cube(self.bm, size=1.0)
        vs = ret["verts"]
        m = (Matrix.Translation(at) @ Matrix.Rotation(rot_z, 4, 'Z') @ Matrix.Rotation(tilt[0], 4, 'X')
             @ Matrix.Rotation(tilt[1], 4, 'Y') @ Matrix.Diagonal((*size, 1)))
        bmesh.ops.transform(self.bm, matrix=m, verts=vs)
        return self._take(vs, mat, jitter)

    def finish(self, name, collection):
        me = bpy.data.meshes.new(name)
        self.bm.normal_update()
        clump_of = [f[self.clump] for f in self.bm.faces]
        self.bm.to_mesh(me)
        self.bm.free()
        for m in self.mats: me.materials.append(material(m))
        for p in me.polygons: p.use_smooth = False   # flat shaded low-poly look
        if any(clump_of):
            # foliage cards get normals pointing out of their clump (soft, rounded canopy lighting)
            normals = [None] * len(me.loops)
            for p in me.polygons:
                c = self.centres[clump_of[p.index]] if clump_of[p.index] else None
                for li in p.loop_indices:
                    if c is None: normals[li] = p.normal.copy()
                    else:
                        v = me.vertices[me.loops[li].vertex_index].co
                        n = (v - c); n.z += n.length * 0.35
                        normals[li] = n.normalized()
                if c is not None: p.use_smooth = True
            me.normals_split_custom_set(normals)
        ob = bpy.data.objects.new(name, me)
        collection.objects.link(ob)
        return ob

def add_collision(owner, shapes, collection):
    """shapes: list of callables(Builder) each making one convex piece -> UCX_<name>_NN objects."""
    out = []
    for i, make in enumerate(shapes):
        b = Builder()
        make(b)
        bmesh.ops.convex_hull(b.bm, input=b.bm.verts[:])
        ob = b.finish("UCX_%s_%02d" % (owner.name, i), collection)
        ob.data.materials.clear()
        ob.display_type = 'WIRE'
        ob.parent = owner
        out.append(ob)
    return out

def taper_top(verts, amount):
    """Random broken/uneven top for ruins: lower the highest verts by random amounts."""
    top = max(v.co.z for v in verts)
    for v in verts:
        if v.co.z > top - 0.01:
            v.co.z -= rng.uniform(0, amount)

# ---------------------------------------------------------------- prop recipes (all metres)
def pine(b, h):
    trunk_r = 0.12 + h * 0.012
    b.cone(trunk_r, trunk_r * 0.6, h * 0.45, 6, "M_Bark", jitter=0.01)
    tiers = 4 if h > 8 else 3
    for i in range(tiers):
        t = i / tiers
        r = (1.6 - 1.0 * t) * h / 9
        z = h * (0.22 + 0.2 * i)
        b.cone(r, 0.0 if i == tiers - 1 else r * 0.25, h * 0.34, 7, "M_Pine", at=(0, 0, z), jitter=0.05 * h / 9)
    return [lambda c: c.cone(trunk_r, trunk_r, h * 0.5, 6, "M_Bark"),
            lambda c: c.cone(1.6 * h / 9, 0.05, h * 0.78, 7, "M_Pine", at=(0, 0, h * 0.22))]

def broadleaf(b, h, mat="M_Leaf"):
    tr = 0.16 + h * 0.015
    b.cone(tr * 1.3, tr * 0.7, h * 0.6, 6, "M_Bark", jitter=0.02)
    # two branches
    for a in (rng.uniform(0, 3), rng.uniform(3, 6)):
        rot = Matrix.Rotation(a, 4, 'Z') @ Matrix.Rotation(0.7, 4, 'X')
        b.cone(tr * 0.5, tr * 0.25, h * 0.3, 5, "M_Bark", at=(0, 0, h * 0.42), rot=rot)
    blobs = []
    for _ in range(4):
        off = (rng.uniform(-0.25, 0.25) * h, rng.uniform(-0.25, 0.25) * h, h * rng.uniform(0.62, 0.8))
        r = h * rng.uniform(0.16, 0.24)
        b.ico(r, mat, at=off, subdiv=1, scale=(1, 1, 0.8), jitter=r * 0.12)
        blobs.append((off, r))
    return [lambda c: c.cone(tr * 1.3, tr * 0.7, h * 0.6, 6, "M_Bark"),
            lambda c: [c.ico(r, mat, at=o, subdiv=1, scale=(1, 1, 0.8)) for o, r in blobs]]

def dead_tree(b, h):
    tr = 0.14 + h * 0.012
    b.cone(tr * 1.3, tr * 0.3, h, 6, "M_WoodOld", jitter=0.02)
    for i in range(5):
        a = rng.uniform(0, 6.28)
        rot = Matrix.Rotation(a, 4, 'Z') @ Matrix.Rotation(rng.uniform(0.6, 1.1), 4, 'X')
        b.cone(tr * 0.35, 0.01, h * rng.uniform(0.2, 0.35), 4, "M_WoodOld", at=(0, 0, h * rng.uniform(0.35, 0.8)), rot=rot)
    return [lambda c: c.cone(tr * 1.3, tr * 0.3, h, 6, "M_WoodOld")]


def giant_tree(b, h, trunk_r, n_branches, leaf="M_LeafCard", seed=0, card_scale=1.0, leaf_mult=1.0, branch_ends=None):
    """Huge climbable tree. One continuous, gently bending trunk, roots that dive into the ground, long thick
    curving branches you can stand on, and big leaf-card canopies (no collision) you can climb into and hide in.
    Bark collides as the real mesh (complex-as-simple in Unreal); leaf cards have collision switched off."""
    r = random.Random(seed)
    # trunk spine with a slow S-bend
    bend = Vector((r.uniform(-1, 1), r.uniform(-1, 1), 0)).normalized() * trunk_r * 0.5
    spine = [Vector((0, 0, -0.6))]
    radii = [trunk_r * 1.25]
    N = 9
    for i in range(1, N + 1):
        t = i / N
        off = bend * math.sin(t * math.pi * 1.3) + Vector((r.uniform(-1, 1), r.uniform(-1, 1), 0)) * trunk_r * 0.06
        spine.append(Vector((0, 0, h * 0.78 * t)) + off)
        radii.append(trunk_r * (1.0 - 0.55 * t) * (1.18 if i == 1 else 1.0))
    b.tube(spine, radii, 14, "M_Bark", jitter=0.06)
    def spine_at(t):
        f = t * N; i = min(int(f), N - 1); u = f - i
        return spine[i].lerp(spine[i + 1], u), radii[i] * (1 - u) + radii[i + 1] * u
    # roots: arc out from the trunk and dive below the ground
    for i in range(6):
        yaw = i * 2 * math.pi / 6 + r.uniform(-0.3, 0.3)
        d = Vector((math.cos(yaw), math.sin(yaw), 0))
        L = trunk_r * r.uniform(1.8, 2.6)
        pts = [Vector((0, 0, trunk_r * 1.2)) + d * trunk_r * 0.3, d * trunk_r * 0.9 + Vector((0, 0, trunk_r * 0.5)),
               d * L * 0.7 + Vector((0, 0, trunk_r * 0.12)), d * L + Vector((0, 0, -0.5))]
        rr = trunk_r * r.uniform(0.38, 0.5)
        b.tube(pts, [rr, rr * 0.85, rr * 0.5, rr * 0.25], 8, "M_Bark", jitter=0.05)
    def branch(start, direction, length, rad, depth, cid):
        """Curving branch that rises toward its tip, may fork; ends in a leaf clump."""
        pts, rads = [start], [rad]
        dirv = direction.normalized()
        p = start.copy()
        for k in range(1, 5):
            dirv = (dirv + Vector((r.uniform(-0.15, 0.15), r.uniform(-0.15, 0.15), 0.12 + 0.05 * k))).normalized()
            p = p + dirv * length / 4
            pts.append(p.copy()); rads.append(rad * (1 - 0.18 * k))
        leaf_at = pts[-1].copy()
        pts.append(p + dirv * length * 0.12); rads.append(rad * 0.08)    # taper to a point: no blunt branch stumps
        b.tube(pts, rads, 8 if depth == 0 else 6, "M_Bark", jitter=0.05, plain_tip=True)
        if depth == 0 and r.random() < 0.75:
            mid = pts[2]
            side = dirv.cross(Vector((0, 0, 1))).normalized() * r.choice((-1, 1))
            branch(mid, dirv * 0.6 + side * 0.8 + Vector((0, 0, 0.3)), length * 0.55, rads[2] * 0.6, 1, cid)
        cr = h * r.uniform(0.10, 0.14) * (1.0 if depth == 0 else 0.75)
        b.leaf_cards(leaf_at + Vector((0, 0, cr * 0.25)), cr, int((26 if depth == 0 else 16) * leaf_mult), leaf,
                     card=1.05 * card_scale, seed=r.randint(0, 1 << 30))
        if branch_ends is not None and depth == 0:
            branch_ends.append((pts[2].copy(), pts[3].copy(), rads[3]))   # a solid stretch of branch (for hanging things)
    for i in range(n_branches):
        t = 0.2 + 0.72 * i / max(n_branches - 1, 1)     # lowest branch ~5 m up: reachable by climbing the trunk
        yaw = i * 2.39996 + r.uniform(-0.35, 0.35)        # golden angle spiral
        start, tr = spine_at(t)
        d = Vector((math.cos(yaw), math.sin(yaw), r.uniform(0.05, 0.35)))
        length = h * r.uniform(0.30, 0.40) * (1.2 - 0.5 * t)
        branch(start + Vector((math.cos(yaw), math.sin(yaw), 0)) * tr * 0.5, d, length,
               tr * r.uniform(0.45, 0.55), 0, i)
    # crown: a big mass of clumps over the top
    top = spine[-1]
    b.leaf_cards(top + Vector((0, 0, h * 0.08)), h * 0.18, int(40 * leaf_mult), leaf, card=1.0 * card_scale, seed=r.randint(0, 1 << 30))
    for k in range(4):
        a = k * 1.57 + r.uniform(-0.4, 0.4)
        c = top + Vector((math.cos(a) * h * 0.13, math.sin(a) * h * 0.13, r.uniform(-h * 0.03, h * 0.05)))
        b.leaf_cards(c, h * r.uniform(0.11, 0.14), int(22 * leaf_mult), leaf, card=1.05 * card_scale, seed=r.randint(0, 1 << 30))
    return []

def wall_with_openings(b, x0, x1, y, h, t, mat, openings, axis="x", base=0.0):
    """Wall from x0..x1 at y (or along y if axis=='y'), with rectangular openings
    [(centre, width, bottom, top)]. Built from solid boxes around the holes, so it stays low-poly."""
    def put(a0, a1, z0, z1):
        if a1 - a0 < 0.01 or z1 - z0 < 0.01: return
        c = ((a0 + a1) / 2, y) if axis == "x" else (y, (a0 + a1) / 2)
        size = (a1 - a0, t, z1 - z0) if axis == "x" else (t, a1 - a0, z1 - z0)
        b.box(size, mat, at=(c[0], c[1], base + (z0 + z1) / 2))
    cursor = x0
    for (oc, ow, ob, ot) in sorted(openings):
        a0, a1 = oc - ow / 2, oc + ow / 2
        put(cursor, a0, 0, h)          # solid section before the opening
        put(a0, a1, 0, ob)             # below (sill)
        put(a0, a1, ot, h)             # above (lintel)
        cursor = a1
    put(cursor, x1, 0, h)

def gable_roof(b, w, d, wall_h, rise, mat, overhang=0.35, base=0.0, gable_mat="M_Plaster"):
    """Two sloped slabs meeting at a ridge along X, plus solid gable triangles."""
    half = d / 2 + overhang
    ang = math.atan2(rise, d / 2)
    slab_len = math.hypot(half, rise * half / (d / 2))
    for side in (-1, 1):
        cy = side * half / 2
        cz = base + wall_h + rise / 2 + 0.05
        b.box((w + overhang * 2, slab_len, 0.14), mat, at=(0, cy, cz), tilt=(-side * ang, 0))
    for sx in (-1, 1):  # gable ends (triangular prisms)
        bm = b.bm
        x = sx * w / 2
        vs = [bm.verts.new((x - 0.1, -d / 2, base + wall_h)), bm.verts.new((x - 0.1, d / 2, base + wall_h)),
              bm.verts.new((x - 0.1, 0, base + wall_h + rise)), bm.verts.new((x + 0.1, -d / 2, base + wall_h)),
              bm.verts.new((x + 0.1, d / 2, base + wall_h)), bm.verts.new((x + 0.1, 0, base + wall_h + rise))]
        faces = [bm.faces.new((vs[0], vs[1], vs[2])), bm.faces.new((vs[5], vs[4], vs[3])),
                 bm.faces.new((vs[0], vs[3], vs[4], vs[1])), bm.faces.new((vs[1], vs[4], vs[5], vs[2])),
                 bm.faces.new((vs[2], vs[5], vs[3], vs[0]))]
        idx = b._mat_index(gable_mat)
        for f in faces: f.material_index = idx

def timber_frame(b, w, d, h, base):
    """Dark corner posts and a top beam: reads as a lived-in timber house at a distance."""
    for sx in (-1, 1):
        for sy in (-1, 1):
            b.box((0.22, 0.22, h), "M_Timber", at=(sx * (w / 2), sy * (d / 2), base + h / 2))
    for sy in (-1, 1):
        b.box((w + 0.22, 0.24, 0.2), "M_Timber", at=(0, sy * d / 2, base + h - 0.1))
    for sx in (-1, 1):
        b.box((0.24, d + 0.22, 0.2), "M_Timber", at=(sx * w / 2, 0, base + h - 0.1))

def house(b, w, d, h, roof="M_RoofSlate", storeys=1, door_x=0.0, chimney=True):
    t = 0.25
    base = 0.45
    b.box((w + 0.5, d + 0.5, base), "M_Stone", at=(0, 0, base / 2), jitter=0.01)      # stone footing
    b.box((w - t, d - t, 0.06), "M_WoodOld", at=(0, 0, base + 0.03))                  # floor
    H = h * storeys
    win = lambda c: (c, 0.8, 1.0, 1.8)
    upper = lambda c: (c, 0.8, h + 0.9, h + 1.7)
    front = [(door_x, 1.1, 0.0, 2.15)] + [win(c) for c in (-w / 3, w / 3) if abs(c - door_x) > 1.2]
    if storeys > 1: front += [upper(c) for c in (-w / 3, 0, w / 3)]
    back = [win(0)] + ([upper(-w / 4), upper(w / 4)] if storeys > 1 else [])
    side = [win(0)] + ([upper(0)] if storeys > 1 else [])
    wall_with_openings(b, -w / 2, w / 2, d / 2, H, t, "M_Plaster", front, base=base)
    wall_with_openings(b, -w / 2, w / 2, -d / 2, H, t, "M_Plaster", back, base=base)
    wall_with_openings(b, -d / 2, d / 2, -w / 2, H, t, "M_Plaster", side, axis="y", base=base)
    wall_with_openings(b, -d / 2, d / 2, w / 2, H, t, "M_Plaster", side, axis="y", base=base)
    timber_frame(b, w, d, H, base)
    if storeys > 1:  # upper floor with a ladder hole you can climb through
        b.box((w - t, d * 0.55, 0.12), "M_WoodOld", at=(0, -d * 0.2, base + h))
        for i in range(7):
            b.box((0.6, 0.06, 0.06), "M_Timber", at=(w / 2 - 0.8, d * 0.25, base + 0.3 + i * 0.36))
    gable_roof(b, w, d, H, d * 0.42, roof, base=base)
    if chimney:
        b.box((0.7, 0.7, d * 0.42 + 1.6), "M_StoneDark", at=(-w / 2 + 0.8, -d / 4, base + H + (d * 0.42 + 1.6) / 2 - 0.4))
    # door frame + step
    b.box((1.4, 0.5, 0.18), "M_Stone", at=(door_x, d / 2 + 0.5, 0.09))
    return []   # collision: complex-as-simple in Unreal (walk in, climb walls and roof)

def fence(b):
    for x in (-1.5, 0.0, 1.5):
        b.box((0.12, 0.12, 1.2), "M_Timber", at=(x, 0, 0.6), tilt=(rng.uniform(-0.05, 0.05), rng.uniform(-0.05, 0.05)))
    for z in (0.45, 0.95):
        b.box((3.2, 0.06, 0.1), "M_WoodOld", at=(0, 0.07, z), tilt=(0, rng.uniform(-0.03, 0.03)))
    return [lambda c: c.box((3.2, 0.15, 1.2), "M_WoodOld", at=(0, 0, 0.6))]

def well(b):
    for i in range(10):
        a = i / 10 * 2 * math.pi
        b.box((0.55, 0.32, 0.8), "M_Stone", at=(math.cos(a) * 0.85, math.sin(a) * 0.85, 0.4), rot_z=a + math.pi / 2, jitter=0.02)
    for sx in (-1, 1):
        b.box((0.14, 0.14, 2.2), "M_Timber", at=(sx * 0.95, 0, 1.1))
    b.box((0.1, 2.1, 0.1), "M_Timber", at=(0, 0, 2.0))
    gable_roof(b, 2.4, 1.6, 2.2, 0.6, "M_RoofThatch", overhang=0.2, gable_mat="M_Timber")
    return [lambda c: c.cone(1.05, 1.05, 0.8, 10, "M_Stone")]

def banner_pole(b):
    """District banner: tall post, crossbar, long cloth tinted with the district colour in Unreal."""
    b.box((0.18, 0.18, 6.0), "M_Timber", at=(0, 0, 3.0))
    b.box((1.6, 0.1, 0.1), "M_Timber", at=(0, 0, 5.7))
    b.box((1.3, 0.03, 2.8), "M_BannerTint", at=(0, 0.08, 4.2), jitter=0.0)
    b.box((0.9, 0.9, 0.35), "M_StoneDark", at=(0, 0, 0.17))
    return [lambda c: c.box((0.9, 0.9, 6.0), "M_StoneDark", at=(0, 0, 3.0))]

def lantern_post(b):
    b.box((0.12, 0.12, 2.6), "M_Timber", at=(0, 0, 1.3))
    b.box((0.5, 0.08, 0.08), "M_Timber", at=(0.22, 0, 2.5))
    b.box((0.22, 0.22, 0.3), "M_Metal", at=(0.42, 0, 2.28))
    b.box((0.16, 0.16, 0.2), "M_Flower", at=(0.42, 0, 2.28))
    return [lambda c: c.box((0.15, 0.15, 2.6), "M_Timber", at=(0, 0, 1.3))]

def plaza(b, radius=31.0, tile=2.1):
    """Dead Middle paving: concentric rings of slightly uneven flagstones, cracked and missing in places."""
    r = tile * 0.6
    ring = 0
    while r < radius:
        n = max(6, int(2 * math.pi * r / tile))
        for i in range(n):
            if rng.random() < 0.07 + 0.25 * (r / radius) ** 3: continue   # broken, missing near the edge
            a0, a1 = 2 * math.pi * i / n, 2 * math.pi * (i + 1) / n
            g = 0.06
            r0, r1 = r - tile / 2 + g, r + tile / 2 - g
            h = rng.uniform(0.08, 0.16)
            bm = b.bm
            pts = [(r0, a0 + g / r), (r1, a0 + g / r), (r1, a1 - g / r), (r0, a1 - g / r)]
            tilt = rng.uniform(-0.05, 0.05), rng.uniform(-0.05, 0.05)
            if rng.random() < 0.12: h -= 0.08                        # sunk slab
            top = [bm.verts.new((rr * math.cos(aa), rr * math.sin(aa), h + tilt[k % 2] * (1 if k < 2 else -1)))
                   for k, (rr, aa) in enumerate(pts)]
            bot = [bm.verts.new((rr * math.cos(aa), rr * math.sin(aa), -0.1)) for rr, aa in pts]
            fs = [bm.faces.new(top)] + [bm.faces.new((bot[k], bot[(k + 1) % 4], top[(k + 1) % 4], top[k])) for k in range(4)]
            idx = b._mat_index("M_Stone" if rng.random() < 0.75 else "M_StoneDark")
            for f in fs: f.material_index = idx
        r += tile
        ring += 1
    return []

def grass_clump(b, blades=16, height=(0.35, 0.8), radius=0.35, flowers=0):
    """Thin bent blades (3 tris each). Unreal bends them away from hands and bodies in the material."""
    bm = b.bm
    idx = b._mat_index("M_Grass")
    for i in range(blades):
        a = rng.uniform(0, 2 * math.pi); d = math.sqrt(rng.random()) * radius
        x, y = math.cos(a) * d, math.sin(a) * d
        hgt = rng.uniform(*height); wdt = rng.uniform(0.035, 0.06)
        face = rng.uniform(0, math.pi); lean = rng.uniform(0.1, 0.35)
        fx, fy = math.cos(face) * wdt, math.sin(face) * wdt
        lx, ly = math.cos(a) * lean * hgt, math.sin(a) * lean * hgt
        v0 = bm.verts.new((x - fx, y - fy, 0)); v1 = bm.verts.new((x + fx, y + fy, 0))
        v2 = bm.verts.new((x - fx * 0.6 + lx * 0.4, y - fy * 0.6 + ly * 0.4, hgt * 0.55))
        v3 = bm.verts.new((x + fx * 0.6 + lx * 0.4, y + fy * 0.6 + ly * 0.4, hgt * 0.55))
        v4 = bm.verts.new((x + lx, y + ly, hgt))
        for f in (bm.faces.new((v0, v1, v3, v2)), bm.faces.new((v2, v3, v4))):
            f.material_index = idx
    if flowers:
        fidx = b._mat_index("M_Flower")
        for _ in range(flowers):
            a = rng.uniform(0, 2 * math.pi); d = rng.uniform(0, radius)
            hgt = rng.uniform(0.5, 0.75)
            for v in b.ico(0.05, "M_Flower", at=(math.cos(a) * d, math.sin(a) * d, hgt), subdiv=0): pass
    return []

def rock(b, r, flat=1.0, moss=False):
    vs = b.ico(r, "M_Rock", subdiv=1, scale=(1, rng.uniform(0.7, 1.0), 0.65 * flat), jitter=r * 0.18,
               at=(0, 0, r * 0.35 * flat))
    if moss:
        top = sorted({f for v in vs for f in v.link_faces}, key=lambda f: -f.calc_center_median().z)[:6]
        idx = b._mat_index("M_RockMoss")
        for f in top: f.material_index = idx
    for v in vs: v.co.z = max(v.co.z, 0.0)  # flat underside sits on ground
    snapshot = [v.co.copy() for v in vs]
    def col(c):
        for p in snapshot:
            bmesh.ops.create_vert(c.bm, co=p)
    return [col]

def bush(b, r, leaf="M_LeafCard"):
    for k in range(3):
        off = (rng.uniform(-r, r) * 0.45, rng.uniform(-r, r) * 0.45, r * 0.55)
        b.leaf_cards(off, r * rng.uniform(0.6, 0.8), 14, leaf, card=1.1, squash=0.6, seed=rng.randint(0, 1 << 30))
    for k in range(5):                                       # a few stems
        a = rng.uniform(0, 6.28)
        b.tube([(0, 0, -0.1), (math.cos(a) * r * 0.4, math.sin(a) * r * 0.4, r * 0.6)], [0.04, 0.02], 4, "M_Bark")
    return []  # bushes don't block movement

def grass(b):
    for _ in range(7):
        a = rng.uniform(0, 6.28); d = rng.uniform(0, 0.25)
        rot = Matrix.Rotation(a, 4, 'Z') @ Matrix.Rotation(rng.uniform(0.0, 0.35), 4, 'X')
        b.cone(0.05, 0.0, rng.uniform(0.3, 0.55), 3, "M_Grass", at=(math.cos(a) * d, math.sin(a) * d, 0), rot=rot)
    return []

def log(b, length):
    rot = Matrix.Rotation(math.pi / 2, 4, 'Y')
    b.cone(0.22, 0.2, length, 7, "M_Bark", at=(-length / 2, 0, 0.21), rot=rot, jitter=0.015)
    return [lambda c: c.cone(0.22, 0.2, length, 7, "M_Bark", at=(-length / 2, 0, 0.21), rot=rot)]

def stump(b):
    b.cone(0.35, 0.28, 0.5, 7, "M_Bark", jitter=0.02)
    return [lambda c: c.cone(0.35, 0.28, 0.5, 7, "M_Bark")]

def stone_block(b, cx, cy, cz, sx, sy, sz, yaw=0.0, wear=0.0, mat="M_Stone"):
    """One plain low-poly block (6 faces), set very slightly out of true so the wall reads as old."""
    b.box((sx, sy, sz), mat, at=(cx, cy, cz), rot_z=yaw, tilt=(rng.uniform(-0.02, 0.02), rng.uniform(-0.02, 0.02)))

def masonry(b, x0, x1, base, profile, depth=0.6, course=0.42, missing=0.07, axis_y=0.0):
    """Courses of blocks from x0..x1. profile(x) -> standing height at x (crumbled top). Sunk 0.4 m into the
    ground so nothing floats. Random blocks missing above the second course."""
    z = base
    row = 0
    while True:
        x = x0 + (0.0 if row % 2 == 0 else -0.35)
        any_block = False
        while x < x1:
            w = rng.uniform(0.55, 0.95)
            xa, xb = max(x, x0), min(x + w, x1)
            xm = (xa + xb) / 2
            if xb - xa > 0.2 and z + course * 0.5 < profile(xm):
                if not (row >= 2 and rng.random() < missing):
                    mat = "M_Stone" if rng.random() < 0.8 else "M_StoneDark"
                    stone_block(b, xm, axis_y + rng.uniform(-0.04, 0.04), z + course / 2, xb - xa - 0.03,
                                depth * rng.uniform(0.92, 1.0), course - 0.03, rng.uniform(-0.03, 0.03), 0.035, mat)
                any_block = True
            x += w
        z += course
        row += 1
        if not any_block or row > 30: break

def crumble_profile(length, height, seed, keep_end=None):
    """Wall top: high at one end, broken down in uneven steps toward the other."""
    r = random.Random(seed)
    hi = r.choice((-1, 1)) if keep_end is None else keep_end
    knots = [(-length / 2 - 0.1, 0), *[(-length / 2 + length * k / 6, 0) for k in range(7)]]
    vals = []
    for k in range(7):
        t = k / 6 if hi > 0 else 1 - k / 6
        vals.append(height * (0.25 + 0.75 * t ** 0.7) * r.uniform(0.75, 1.05))
    def f(x):
        u = (x + length / 2) / length * 6
        i = max(0, min(5, int(u))); fr = u - i
        return vals[i] * (1 - fr) + vals[i + 1] * fr
    return f

def ruin_wall(b, length, height, seed=0):
    masonry(b, -length / 2, length / 2, -0.4, crumble_profile(length, height + 0.4, seed))
    return []   # complex-as-simple in Unreal: climb the broken steps

def arch(b):
    """Weathered gate arch: block piers, voussoirs, a slipped keystone, chipped and with stones missing."""
    span, pier_h, R0 = 1.6, 3.4, 1.6
    for x in (-span, span):
        masonry(b, x - 0.38, x + 0.38, -0.4, lambda _x: pier_h + 0.4 - rng.uniform(0, 0.1), depth=0.75, missing=0.0)
    for i in range(9):
        a = math.pi * (i + 0.5) / 9
        if i in (2,) and rng.random() < 0.8: continue          # one voussoir lost
        cx, cz = -R0 * math.cos(a), pier_h + R0 * math.sin(a)
        drop = -0.12 if i == 4 else 0.0                         # keystone has slipped
        b.box((0.55, 0.78, 0.52), "M_Stone", at=(cx, 0, cz + drop), tilt=(0, -(a - math.pi / 2)))
    return []

def shack(b):
    # 4 x 3 m abandoned hut, open doorway, sagging roof
    W, D, H = 4.0, 3.0, 2.4
    t = 0.12
    b.box((W, t, H), "M_WoodOld", at=(0, -D / 2, H / 2), jitter=0.01)                 # back
    b.box((t, D, H), "M_WoodOld", at=(-W / 2, 0, H / 2), jitter=0.01)                 # left
    b.box((t, D, H), "M_WoodOld", at=(W / 2, 0, H / 2), jitter=0.01)                  # right
    b.box((W * 0.35, t, H), "M_WoodOld", at=(-W * 0.325, D / 2, H / 2))               # front left
    b.box((W * 0.35, t, H), "M_WoodOld", at=(W * 0.325, D / 2, H / 2))                # front right
    b.box((W + 0.4, D + 0.5, 0.1), "M_Wood", at=(0, 0, H + 0.25), tilt=(0.12, 0.04), jitter=0.02)  # roof
    b.box((W, D, 0.08), "M_Wood", at=(0, 0, 0.04))                                    # floor
    return [lambda c: c.box((W, t, H), "M_WoodOld", at=(0, -D / 2, H / 2)),
            lambda c: c.box((t, D, H), "M_WoodOld", at=(-W / 2, 0, H / 2)),
            lambda c: c.box((t, D, H), "M_WoodOld", at=(W / 2, 0, H / 2)),
            lambda c: c.box((W * 0.35, t, H), "M_WoodOld", at=(-W * 0.325, D / 2, H / 2)),
            lambda c: c.box((W * 0.35, t, H), "M_WoodOld", at=(W * 0.325, D / 2, H / 2)),
            lambda c: c.box((W + 0.4, D + 0.5, 0.3), "M_Wood", at=(0, 0, H + 0.25))]

def crate(b, s=0.8):
    b.box((s, s, s), "M_Wood", at=(0, 0, s / 2))
    for z in (0.08, s - 0.08):  # metal bands
        b.box((s + 0.03, s + 0.03, 0.06), "M_Metal", at=(0, 0, z))
    return [lambda c: c.box((s, s, s), "M_Wood", at=(0, 0, s / 2))]

def plinth(b):
    """Dead Middle start pedestal: players stand on these at match start."""
    b.cone(0.75, 0.65, 0.35, 8, "M_StoneDark", jitter=0.0)
    b.cone(0.55, 0.55, 0.06, 8, "M_Metal", at=(0, 0, 0.35))
    return [lambda c: c.cone(0.75, 0.65, 0.41, 8, "M_StoneDark")]

def monolith(b):
    """Dead Middle landmark: a cracked, tilted black obelisk visible across the arena."""
    b.box((4.5, 4.5, 0.6), "M_StoneDark", at=(0, 0, 0.3), jitter=0.03)
    b.box((3.2, 3.2, 0.5), "M_Stone", at=(0, 0, 0.85), jitter=0.03)
    vs = b.cone(1.0, 0.45, 11.0, 4, "M_StoneDark", at=(0, 0, 1.1), rot=Matrix.Rotation(0.06, 4, 'X'), jitter=0.05)
    taper_top(vs, 1.2)
    b.box((0.1, 1.4, 4.0), "M_Cloth", at=(0.72, 0, 6.5), tilt=(0, 0.05))   # torn red banner
    return [lambda c: c.box((4.5, 4.5, 1.1), "M_Stone", at=(0, 0, 0.55)),
            lambda c: c.cone(1.0, 0.45, 11.0, 4, "M_StoneDark", at=(0, 0, 1.1))]

def watchtower(b):
    H = 6.0
    for x, y in ((-1, -1), (1, -1), (-1, 1), (1, 1)):
        b.box((0.22, 0.22, H), "M_WoodOld", at=(x * 1.1, y * 1.1, H / 2), tilt=(y * -0.04, x * 0.04))
    b.box((3.0, 3.0, 0.15), "M_Wood", at=(0, 0, H - 0.4))
    for i in range(10):  # ladder rungs on one side (climbable)
        b.box((0.7, 0.08, 0.08), "M_Wood", at=(0, 1.25, 0.4 + i * 0.55))
    b.box((3.2, 3.2, 0.1), "M_Wood", at=(0, 0, H + 1.2), tilt=(0.1, 0))
    return [lambda c: c.box((3.0, 3.0, 0.15), "M_Wood", at=(0, 0, H - 0.4))] + \
           [(lambda x, y: (lambda c: c.box((0.22, 0.22, H), "M_WoodOld", at=(x * 1.1, y * 1.1, H / 2))))(x, y)
            for x, y in ((-1, -1), (1, -1), (-1, 1), (1, 1))] + \
           [lambda c: c.box((0.7, 0.1, 5.5), "M_Wood", at=(0, 1.25, 2.9))]

RECIPES = [
    # Giant climbable trees (metres): height, trunk radius, branch count, leaf colour
    ("SM_GiantTree_A", lambda b: giant_tree(b, 28.0, 2.5, 7, seed=1)),
    ("SM_GiantTree_B", lambda b: giant_tree(b, 34.0, 3.1, 9, seed=2)),
    ("SM_GiantTree_C", lambda b: giant_tree(b, 22.0, 2.0, 6, seed=3)),
    ("SM_GiantTree_Dark", lambda b: giant_tree(b, 30.0, 2.8, 8, leaf="M_NeedleCard", seed=4)),
    ("SM_GiantTree_Dry", lambda b: giant_tree(b, 26.0, 2.3, 7, leaf="M_LeafCardDry", seed=5)),
    ("SM_Bush_A", lambda b: bush(b, 0.9)), ("SM_Bush_B", lambda b: bush(b, 1.4, "M_NeedleCard")),
    ("SM_GrassClump", lambda b: grass_clump(b)), ("SM_GrassTall", lambda b: grass_clump(b, 24, (0.6, 1.1), 0.45)),
    ("SM_GrassFlowers", lambda b: grass_clump(b, 14, (0.3, 0.6), 0.35, flowers=5)),
    ("SM_House_A", lambda b: house(b, 6.0, 5.0, 2.7, "M_RoofSlate", door_x=0.0)),
    ("SM_House_B", lambda b: house(b, 8.0, 5.5, 2.7, "M_RoofThatch", door_x=-1.8)),
    ("SM_House_Tall", lambda b: house(b, 6.5, 6.0, 2.6, "M_RoofSlate", storeys=2, door_x=1.2)),
    ("SM_Cottage", lambda b: house(b, 4.5, 4.0, 2.5, "M_RoofThatch", door_x=0.0, chimney=False)),
    ("SM_Fence", fence), ("SM_Well", well), ("SM_BannerPole", banner_pole), ("SM_LanternPost", lantern_post),
    ("SM_Plaza", lambda b: plaza(b)),
    ("SM_Log", lambda b: log(b, 4.0)), ("SM_Stump", stump),
    ("SM_RuinWall_A", lambda b: ruin_wall(b, 5.0, 3.5, 1)), ("SM_RuinWall_B", lambda b: ruin_wall(b, 3.4, 2.2, 2)),
    ("SM_RuinWall_C", lambda b: ruin_wall(b, 6.5, 2.8, 3)),
    ("SM_Arch", arch),
    ("SM_Crate", crate), ("SM_Plinth", plinth), ("SM_Monolith", monolith),
]

# ---------------------------------------------------------------- build + export
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.context.scene.unit_settings.system = 'METRIC'
col = bpy.data.collections.new("EnvironmentKit")
bpy.context.scene.collection.children.link(col)

report = []
x = 0.0
for name, recipe in RECIPES:
    b = Builder()
    shapes = recipe(b)
    ob = b.finish(name, col)
    cols = add_collision(ob, shapes, col)
    ob.location.x = x                 # lay the kit out in a row for viewing in the .blend
    width = max(ob.dimensions.x, 2.0)
    x += width + 3.0

    # export this prop alone, at the origin
    saved = ob.location.copy()
    ob.location = (0, 0, 0)
    bpy.ops.object.select_all(action='DESELECT')
    ob.select_set(True)
    # Collision is generated in Unreal (UE 5.9's Interchange importer drops UCX_ hulls); UCX kept in the .blend for reference.
    bpy.context.view_layer.objects.active = ob
    bpy.ops.export_scene.fbx(filepath=os.path.join(FBX_DIR, name + ".fbx"), use_selection=True,
                             object_types={'MESH'}, mesh_smooth_type='FACE', apply_unit_scale=True,
                             apply_scale_options='FBX_SCALE_UNITS', bake_space_transform=False,
                             axis_forward='-Y', axis_up='Z', add_leaf_bones=False)
    ob.location = saved
    report.append((name, len(ob.data.polygons), len(cols), tuple(round(d, 2) for d in ob.dimensions)))

bpy.ops.wm.save_as_mainfile(filepath=os.path.join(OUT, "bloodbath_environment.blend"))
for r in report:
    print("KIT", *r)
print("KIT_TOTAL", len(report))
