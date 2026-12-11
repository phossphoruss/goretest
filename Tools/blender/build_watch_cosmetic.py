"""Cosmetic: two-tone Rolex-Submariner-STYLE dive watch for the LEFT wrist (no names/logos: trademarks).
A separate cosmetic, not part of the player: own skeletal mesh SK_Watch on the player skeleton (case + bracelet
weighted to forearm_l, hands on bones watch_hour_l / watch_min_l / watch_sec_l), fitted to the player's real wrist
cross-section; the case back follows the arm's surface. In game it copies the player's pose like the first-person arms.
Reads Art/Character/bloodbath_player.blend (made by add_hands.py; not modified). Writes Art/Cosmetics/SK_Watch.fbx,
Art/Cosmetics/watch_cosmetic.blend and preview renders in Art/Cosmetics/preview/.
Run (background only):  blender -b --python Tools/blender/build_watch_cosmetic.py -- <project>
"""
import bpy, bmesh, os, sys, math
from mathutils import Vector, Matrix
PROJ = sys.argv[sys.argv.index("--") + 1]
OUT = os.path.join(PROJ, "Art", "Cosmetics"); os.makedirs(os.path.join(OUT, "preview"), exist_ok=True)
bpy.ops.wm.open_mainfile(filepath=os.path.join(PROJ, "Art", "Character", "bloodbath_player.blend"))
rig = bpy.data.objects["Player_Rig"]; body = bpy.data.objects["SK_Player"]; ad = rig.data
for o in list(bpy.data.objects):
    if o.type == 'MESH' and o.name != "SK_Player": bpy.data.objects.remove(o)
T0 = -0.072   # watch sits this far up the forearm from the wrist joint (m)

# ---------- left-wrist watch: two-tone Rolex-Submariner-STYLE dive watch (no names or logos: those are trademarks) ----------
# Low-poly like the rest of the game, but rich: two-tone steel + yellow gold, gold knurled bezel with a green insert and
# gold markings, sunken green dial with a minute track and gold-framed lume markers, date window at 3 with a cyclops
# magnifier on a domed glass crystal, gold-edged hands, fluted gold crown with guards, bracelet of separate links
# (gold centre row), and a clasp. The case back sinks into the wrist and the lugs slope down to meet the bracelet
# exactly where it sits on the arm (no floating). Case + bracelet are weighted to forearm_l; the three hands have
# bones watch_hour_l / watch_min_l / watch_sec_l (head = dial centre, tail = out of the dial) for the real time.
WATCH_MATS = {"M_WatchSteel": (0.80, 0.81, 0.83), "M_WatchSteelDark": (0.55, 0.56, 0.58), "M_WatchGold": (1.0, 0.68, 0.22),
              "M_WatchBezel": (0.01, 0.22, 0.06), "M_WatchDial": (0.02, 0.30, 0.09), "M_WatchLume": (0.95, 0.95, 0.88),
              "M_WatchGlass": (0.86, 0.93, 1.0), "M_WatchWhite": (0.97, 0.97, 0.95), "M_WatchBlack": (0.03, 0.03, 0.03)}
PBR = {"M_WatchSteel": (1.0, 0.18), "M_WatchSteelDark": (1.0, 0.42), "M_WatchGold": (1.0, 0.2), "M_WatchBezel": (0.0, 0.12),
       "M_WatchDial": (0.0, 0.25), "M_WatchLume": (0.0, 0.5), "M_WatchGlass": (0.0, 0.02), "M_WatchWhite": (0.0, 0.4), "M_WatchBlack": (0.0, 0.5)}
def watch_mat(name):
    m = bpy.data.materials.get(name) or bpy.data.materials.new(name)
    col = WATCH_MATS[name]
    m.diffuse_color = (*col, 0.35 if name == "M_WatchGlass" else 1.0)
    m.use_nodes = True
    b = next(n for n in m.node_tree.nodes if n.type == 'BSDF_PRINCIPLED')
    b.inputs["Base Color"].default_value = (*col, 1.0)
    b.inputs["Metallic"].default_value, b.inputs["Roughness"].default_value = PBR[name]
    if name == "M_WatchGlass":
        b.inputs["Alpha"].default_value = 0.06
        for attr, val in (("surface_render_method", 'BLENDED'), ("blend_method", 'BLEND'), ("use_backface_culling", True),
                          ("use_transparency_overlap", False)):
            if hasattr(m, attr):
                try: setattr(m, attr, val)
                except Exception: pass
    return m

def build_watch(side="l"):
    hb = ad.bones["hand_" + side]
    head = hb.head_local.copy()
    d = (hb.tail_local - head).normalized()
    n = Vector((0, 0, -1)); n = (n - d * n.dot(d)).normalized()                 # palm normal (palms down in rest pose)
    k = Vector((0, -1, 0)); k = (k - d * k.dot(d) - n * k.dot(n)).normalized()
    up = -n                                  # back of the wrist
    origin = head + d * T0                   # recentred on the arm's real cross-section below
    # the forearm's real cross-section at t0 (cut a copy of the body)
    me = body.data.copy()
    cb = bmesh.new(); cb.from_mesh(me)
    near_arm = lambda co: -0.35 < (co - origin).dot(d) < 0.10 and ((co - origin) - d * (co - origin).dot(d)).length < 0.15
    arm_faces = [f for f in cb.faces if all(near_arm(v.co) for v in f.verts)
                 and min((v.co - origin).dot(d) for v in f.verts) < 0 < max((v.co - origin).dot(d) for v in f.verts)]
    res = bmesh.ops.bisect_plane(cb, geom=arm_faces + list({e for f in arm_faces for e in f.edges}) + list({v for f in arm_faces for v in f.verts}),
                                 plane_co=origin, plane_no=d)
    cut = [x for x in res["geom_cut"] if isinstance(x, bmesh.types.BMVert) and (x.co - origin).length < 0.15]
    if cut:
        cen = sum((v.co for v in cut), Vector()) / len(cut)
        origin = origin + k * (cen - origin).dot(k) + up * (cen - origin).dot(up)   # the mesh centre is off the bone line
    poly = sorted({(round((v.co - origin).dot(k), 4), round((v.co - origin).dot(up), 4)) for v in cut}, key=lambda p: math.atan2(p[1], p[0]))
    cb.free(); bpy.data.meshes.remove(me)
    assert len(poly) >= 3, "no forearm cross-section"
    # Sit the watch FLAT on the arm face that points most upward (the arm is a 6-sided tube): the case back rests on a
    # flat face, so nothing pokes into or through the arm and there is no gap under the case.
    def out2(a, b):
        nx, ny = (b[1] - a[1]), -(b[0] - a[0]); nl = math.hypot(nx, ny) or 1.0
        mx, my = (a[0] + b[0]) / 2, (a[1] + b[1]) / 2
        if nx * mx + ny * my < 0: nx, ny = -nx, -ny
        return nx / nl, ny / nl
    edges2 = [(poly[i], poly[(i + 1) % len(poly)]) for i in range(len(poly))]
    fa, fb = max(edges2, key=lambda e: out2(*e)[1])            # face whose outward normal is closest to "up"
    nf = out2(fa, fb)
    fmid = ((fa[0] + fb[0]) / 2, (fa[1] + fb[1]) / 2)
    FACE_W = math.dist(fa, fb)
    Z = (k * nf[0] + up * nf[1]).normalized()                 # out of the dial = out of that face
    X = d                                                     # 3 o'clock, toward the hand
    Y = Z.cross(X).normalized()                               # 12 o'clock
    ydir = (Y.dot(k), Y.dot(up))
    LIFT = 0.0060                                             # case bottom (local z=-0.006) sits right on the face
    centre = origin + k * fmid[0] + up * fmid[1] + Z * LIFT
    def loc2(p2):                                             # arm-section point -> (lateral along Y, height along Z) in watch space
        dx, dy = p2[0] - fmid[0], p2[1] - fmid[1]
        return dx * ydir[0] + dy * ydir[1], dx * nf[0] + dy * nf[1] - LIFT
    rpoly = [loc2(p2) for p2 in poly]
    def hz(lat):
        """Arm surface height (watch-local z) at lateral position lat (along Y)."""
        best = None
        for i in range(len(rpoly)):
            (x0, y0), (x1, y1) = rpoly[i], rpoly[(i + 1) % len(rpoly)]
            if (x0 - lat) * (x1 - lat) <= 0 and x0 != x1:
                yy = y0 + (y1 - y0) * (lat - x0) / (x1 - x0)
                best = yy if best is None else max(best, yy)
        return best if best is not None else min(y for _, y in rpoly)
    top = max(p[1] for p in poly)
    wb = bmesh.new(); wdl = wb.verts.layers.deform.verify()
    mats = list(WATCH_MATS)
    gidx = {}
    def g(name):
        if name not in gidx: gidx[name] = len(gidx)
        return gidx[name]
    def L(x, y, z): return centre + X * x + Y * y + Z * z
    def finish(verts, faces, mat, bone):
        for f in faces: f.material_index = mats.index(mat)
        for v in verts: v[wdl][g(bone)] = 1.0
    def prism(pl, z0, z1, mat, bone, ztop=None, zbot=None):   # polygon (local xy) extruded z0..z1; ztop/zbot(x,y) shape top/bottom
        b0 = [wb.verts.new(L(x, y, zbot(x, y) if zbot else z0)) for x, y in pl]
        b1 = [wb.verts.new(L(x, y, ztop(x, y) if ztop else z1)) for x, y in pl]
        fs = [wb.faces.new(b1), wb.faces.new(list(reversed(b0)))]
        for i in range(len(pl)):
            j = (i + 1) % len(pl); fs.append(wb.faces.new((b0[i], b0[j], b1[j], b1[i])))
        finish(b0 + b1, fs, mat, bone)
    def ngon(r, segs, cx=0.0, cy=0.0, rfun=None, rot=0.0):
        return [(cx + (rfun(i) if rfun else r) * math.cos(rot + 2 * math.pi * i / segs), cy + (rfun(i) if rfun else r) * math.sin(rot + 2 * math.pi * i / segs)) for i in range(segs)]
    def disc(r, segs, z0, z1, mat, bone, cx=0.0, cy=0.0, rfun=None):
        prism(ngon(r, segs, cx, cy, rfun), z0, z1, mat, bone)
    def ring(r0, r1, segs, z0, z1, mat, bone):         # flat annulus as small closed prisms
        for i in range(segs):
            a0, a1 = 2 * math.pi * i / segs, 2 * math.pi * (i + 1) / segs
            pl = [(r0 * math.cos(a0), r0 * math.sin(a0)), (r1 * math.cos(a0), r1 * math.sin(a0)), (r1 * math.cos(a1), r1 * math.sin(a1)), (r0 * math.cos(a1), r0 * math.sin(a1))]
            prism(pl, z0, z1, mat, bone)
    def rect(cx, cy, w, h, ang, z0, z1, mat, bone):
        ca, sa = math.cos(ang), math.sin(ang)
        prism([(cx + ca * x - sa * y, cy + sa * x + ca * y) for x, y in ((-w/2, -h/2), (w/2, -h/2), (w/2, h/2), (-w/2, h/2))], z0, z1, mat, bone)
    def tri(cx, cy, s_, ang, z0, z1, mat, bone):        # triangle with its tip toward the centre (ang rotates it)
        pts = [(0, -s_ * 0.6), (-s_ * 0.55, s_ * 0.45), (s_ * 0.55, s_ * 0.45)]
        ca, sa = math.cos(ang), math.sin(ang)
        prism([(cx + ca * x - sa * y, cy + sa * x + ca * y) for x, y in pts], z0, z1, mat, bone)
    F = "forearm_" + side
    R = min(0.023, FACE_W * 0.5)                      # case fits on the flat face
    # --- case: the case back follows the arm's surface (hugs the wrist: no gap above it, nothing poking through it)
    prism(ngon(R * 0.93, 24), -0.006, 0.0045, "M_WatchSteel", F)                              # middle case + case back (flat on the face)
    ring(R * 0.70, R * 0.97, 24, 0.0045, 0.006, "M_WatchGold", F)                                      # gold bezel base
    ring(R * 0.74, R * 0.95, 24, 0.006, 0.0092, "M_WatchGold", F)                             # gold bezel body (open middle: dial shows)
    for i in range(48):                                                                       # knurled gold bezel edge (ridges)
        if i % 2: continue
        a0, a1 = 2 * math.pi * i / 48, 2 * math.pi * (i + 1) / 48
        prism([(R * 0.94 * math.cos(a0), R * 0.94 * math.sin(a0)), (R * math.cos(a0), R * math.sin(a0)),
               (R * math.cos(a1), R * math.sin(a1)), (R * 0.94 * math.cos(a1), R * 0.94 * math.sin(a1))], 0.006, 0.0092, "M_WatchGold", F)
    ring(R * 0.76, R * 0.94, 24, 0.0092, 0.0102, "M_WatchBezel", F)                           # green ceramic insert
    for m_ in range(1, 12):                                                                  # gold bezel markings
        a = math.pi / 2 - m_ * math.pi / 6
        rect(R * 0.85 * math.cos(a), R * 0.85 * math.sin(a), 0.0012, 0.0036 if m_ % 3 == 0 else 0.0022, a + math.pi / 2, 0.0102, 0.0105, "M_WatchGold", F)
    tri(0.0, R * 0.85, 0.0058, 0.0, 0.0102, 0.0106, "M_WatchGold", F)                         # triangle at 12...
    disc(0.0011, 8, 0.0106, 0.0108, "M_WatchLume", F, cx=0.0, cy=R * 0.855)                   # ...with lume pip
    ring(R * 0.73, R * 0.76, 24, 0.0084, 0.0098, "M_WatchSteel", F)                           # rehaut (inner wall)
    disc(R * 0.73, 32, 0.0080, 0.0084, "M_WatchDial", F)                                      # sunken green dial
    for m_ in range(60):                                                                     # minute track
        if m_ % 5 == 0: continue
        a = math.pi / 2 - m_ * math.pi / 30
        rect(R * 0.685 * math.cos(a), R * 0.685 * math.sin(a), 0.0004, 0.0014, a + math.pi / 2, 0.0084, 0.0086, "M_WatchWhite", F)
    for h in range(12):                                                                      # applied markers: gold frame + lume
        a = math.pi / 2 - h * math.pi / 6; rr = R * 0.56; mx, my = rr * math.cos(a), rr * math.sin(a)
        if h == 3:                                                                          # date window at 3 (gold frame)
            rect(R * 0.58, 0.0, 0.0062, 0.0050, 0.0, 0.0084, 0.0089, "M_WatchGold", F)
            rect(R * 0.58, 0.0, 0.0050, 0.0040, 0.0, 0.0086, 0.0090, "M_WatchWhite", F)
            for dx in (-0.0008, 0.0008):
                rect(R * 0.58 + dx, 0.0, 0.0005, 0.0024, 0.0, 0.0090, 0.0091, "M_WatchBlack", F)
        elif h == 0:
            tri(mx, my, 0.0062, 0.0, 0.0084, 0.0090, "M_WatchGold", F)
            tri(mx, my, 0.0046, 0.0, 0.0090, 0.0093, "M_WatchLume", F)
        elif h in (6, 9):
            rect(mx, my, 0.0026, 0.0062, a + math.pi / 2, 0.0084, 0.0090, "M_WatchGold", F)
            rect(mx, my, 0.0016, 0.0050, a + math.pi / 2, 0.0090, 0.0093, "M_WatchLume", F)
        else:
            disc(0.0024, 10, 0.0084, 0.0090, "M_WatchGold", F, cx=mx, cy=my)
            disc(0.0018, 10, 0.0090, 0.0093, "M_WatchLume", F, cx=mx, cy=my)
    # --- hands (rest pose = 12), gold edge under lume, each on its own bone
    def hand_shape(length, width, bone, z, circle=None, lume=True):
        rect(0.0, length / 2 - 0.002, width, length + 0.004, 0.0, z, z + 0.0004, "M_WatchGold", bone)
        if lume: rect(0.0, length / 2, width * 0.55, length * 0.75, 0.0, z + 0.0004, z + 0.0006, "M_WatchLume", bone)
        if circle:
            disc(circle[1], 12, z, z + 0.0004, "M_WatchGold", bone, cx=0.0, cy=circle[0])
            disc(circle[1] * 0.7, 12, z + 0.0004, z + 0.0006, "M_WatchLume", bone, cx=0.0, cy=circle[0])
    hand_shape(0.0110, 0.0030, "watch_hour_" + side, 0.0094, circle=(0.0080, 0.0028))       # Mercedes-style hour hand
    hand_shape(0.0158, 0.0022, "watch_min_" + side, 0.0101)
    hand_shape(0.0168, 0.0008, "watch_sec_" + side, 0.0108, circle=(0.0122, 0.0013), lume=False)
    disc(0.0015, 10, 0.0094, 0.0114, "M_WatchGold", F)                                        # centre pin
    # --- crystal: domed glass over the dial, cyclops magnifier over the date
    dome = lambda x, y: 0.0118 + 0.0012 * max(0.0, 1.0 - (x * x + y * y) / (R * 0.74) ** 2)
    prism(ngon(R * 0.75, 32), 0.0114, 0.0118, "M_WatchGlass", F, ztop=dome)
    rect(R * 0.58, 0.0, 0.0072, 0.0060, 0.0, 0.0120, 0.0134, "M_WatchGlass", F)
    # --- crown (fluted gold, along X at 3) + steel crown guards
    crown = ngon(0.0034, 12, rfun=lambda i: 0.0034 if i % 2 else 0.0030)
    c0 = [wb.verts.new(L(R * 0.95, y_, z_ - 0.001)) for y_, z_ in crown]; c1 = [wb.verts.new(L(R * 1.17, y_, z_ - 0.001)) for y_, z_ in crown]
    cf = [wb.faces.new(list(reversed(c0))), wb.faces.new(c1)] + [wb.faces.new((c0[i], c0[(i + 1) % 12], c1[(i + 1) % 12], c1[i])) for i in range(12)]
    finish(c0 + c1, cf, "M_WatchGold", F)
    for sy in (-1, 1):
        rect(R * 1.0, sy * 0.0050, 0.0075, 0.0026, 0.0, -0.0040, 0.0035, "M_WatchSteel", F)
    # --- lugs: from the case side down to where the bracelet sits on the arm at 12 and 6
    LUG_IN, LUG_OUT = R * 0.86, R * 1.22
    for sy in (-1, 1):
        for sx in (-1, 1):
            x0, x1 = sx * R * 0.46, sx * R * 0.70
            ze = hz(sy * LUG_OUT) + 0.0060
            pts_ = [(min(x0, x1), sy * LUG_IN, 0.0040), (max(x0, x1), sy * LUG_IN, 0.0040),
                    (max(x0, x1), sy * LUG_OUT, ze), (min(x0, x1), sy * LUG_OUT, ze)]
            top_ = [wb.verts.new(L(x, y, z)) for x, y, z in pts_]
            bot_ = [wb.verts.new(L(x, y, min(z - 0.0045, hz(y) - 0.002))) for x, y, z in pts_]
            fs = [wb.faces.new(top_), wb.faces.new(list(reversed(bot_)))] + [wb.faces.new((bot_[i], bot_[(i + 1) % 4], top_[(i + 1) % 4], top_[i])) for i in range(4)]
            finish(top_ + bot_, fs, "M_WatchSteel", F)
    for sy in (-1, 1):                                  # end link between the lugs, sitting on the arm
        y_ = sy * (LUG_OUT - 0.0015)
        rect(0.0, y_, R * 1.36, 0.0040, 0.0, hz(y_) + 0.0015, hz(y_) + 0.0062, "M_WatchSteel", F)
    # --- bracelet: separate links following the arm cross-section (outer rows brushed steel, centre row gold)
    perim = [(poly[i], poly[(i + 1) % len(poly)]) for i in range(len(poly))]
    total = sum(math.dist(a_, b_) for a_, b_ in perim)
    def at(sd):                                     # point + outward normal at arc length sd around the outline
        sd %= total
        for (x0, y0), (x1, y1) in perim:
            l_ = math.dist((x0, y0), (x1, y1))
            if sd <= l_:
                t_ = sd / l_ if l_ else 0.0
                nx, ny = (y1 - y0), -(x1 - x0); nl = math.hypot(nx, ny) or 1.0
                cx_, cy_ = (x0 + x1) / 2, (y0 + y1) / 2
                if nx * cx_ + ny * cy_ < 0: nx, ny = -nx, -ny
                return x0 + (x1 - x0) * t_, y0 + (y1 - y0) * t_, nx / nl, ny / nl
            sd -= l_
        return poly[0][0], poly[0][1], 0.0, 1.0
    lat_case = LUG_OUT - 0.002
    LINK = 0.0115; GAP = 0.0012
    nlinks = int(total / LINK)
    for li in range(nlinks):
        s0, s1 = li * total / nlinks + GAP / 2, (li + 1) * total / nlinks - GAP / 2
        mid = at((s0 + s1) / 2)
        ml, mh = loc2((mid[0], mid[1]))
        if mh > -LIFT - 0.004 and abs(ml) < lat_case: continue                # hidden under the case: skip
        for (y0, y1, mat, th) in ((-0.0115, -0.0040, "M_WatchSteelDark", 0.0048), (-0.0037, 0.0037, "M_WatchGold", 0.0056), (0.0040, 0.0115, "M_WatchSteelDark", 0.0048)):
            v = []
            for sd in (s0, s1):
                px, py, nx, ny = at(sd)
                for off in (0.0012, th):
                    for yy in (y0, y1):
                        v.append(wb.verts.new(origin + k * (px + nx * off) + up * (py + ny * off) + d * yy))
            box = [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]
            fs = [wb.faces.new([v[a_] for a_ in f_]) for f_ in box]
            finish(v, fs, mat, F)
    # clasp under the wrist: brushed plate with a gold bar
    low = min(range(1000), key=lambda q: loc2(at(q * total / 1000)[:2])[1])   # opposite the watch face
    bx, by, bnx, bny = at(low * total / 1000)
    # (wa = across the bracelet = along the arm; wb_ = along the bracelet, around the arm)
    for (wa, wb_, mat, th0, th1) in ((0.0236, 0.034, "M_WatchSteel", 0.0042, 0.0072), (0.0045, 0.028, "M_WatchGold", 0.0072, 0.0082)):
        base = origin + k * bx + up * by
        nn = (k * bnx + up * bny).normalized(); tt = d; ss = nn.cross(tt).normalized()
        corners = [(-wb_ / 2, -wa / 2), (wb_ / 2, -wa / 2), (wb_ / 2, wa / 2), (-wb_ / 2, wa / 2)]
        b0 = [wb.verts.new(base + ss * cx_ + tt * cy_ + nn * th0) for cx_, cy_ in corners]
        b1 = [wb.verts.new(base + ss * cx_ + tt * cy_ + nn * th1) for cx_, cy_ in corners]
        fs = [wb.faces.new(b1), wb.faces.new(list(reversed(b0)))] + [wb.faces.new((b0[i], b0[(i + 1) % 4], b1[(i + 1) % 4], b1[i])) for i in range(4)]
        finish(b0 + b1, fs, mat, F)
    bmesh.ops.recalc_face_normals(wb, faces=wb.faces[:])
    wme = bpy.data.meshes.new("watch_" + side); wb.to_mesh(wme); wb.free()
    wo = bpy.data.objects.new("watch_" + side, wme); bpy.context.scene.collection.objects.link(wo)
    for m in mats: wme.materials.append(watch_mat(m))
    for p in wme.polygons: p.use_smooth = False
    for name, i in sorted(gidx.items(), key=lambda x: x[1]): wo.vertex_groups.new(name=name)
    bpy.context.view_layer.objects.active = rig; bpy.ops.object.mode_set(mode='EDIT')
    for hb_name in ("watch_hour_", "watch_min_", "watch_sec_"):
        b = ad.edit_bones.new(hb_name + side); b.head = centre; b.tail = centre + Z * 0.01
        b.align_roll(Y); b.parent = ad.edit_bones[F]
    bpy.ops.object.mode_set(mode='OBJECT')
    print("WATCH face width", round(FACE_W, 4), "R", round(R, 4), "face normal", tuple(round(x, 2) for x in nf))
    print("WATCH", side, "centre", tuple(round(x, 3) for x in centre), "section pts", len(poly), "faces", len(wme.polygons),
          "lug end z", [round(hz(sy * LUG_OUT) + 0.006, 4) for sy in (-1, 1)], "links", nlinks)
    wo.parent = rig; wo.modifiers.new("Armature", 'ARMATURE').object = rig
    return wo, centre, X, Y, Z



watch, centre, X, Y, Z = build_watch("l")
# ---- export: the watch alone on the player skeleton
bpy.ops.object.select_all(action='DESELECT'); rig.select_set(True); watch.select_set(True)
bpy.context.view_layer.objects.active = rig
bpy.ops.export_scene.fbx(filepath=os.path.join(OUT, "SK_Watch.fbx"), use_selection=True, object_types={'MESH', 'ARMATURE'},
                         mesh_smooth_type='FACE', apply_unit_scale=True, apply_scale_options='FBX_SCALE_UNITS', axis_forward='-Y',
                         axis_up='Z', add_leaf_bones=False, primary_bone_axis='Y', secondary_bone_axis='X',
                         use_armature_deform_only=False, bake_anim=False)
bpy.ops.wm.save_as_mainfile(filepath=os.path.join(OUT, "watch_cosmetic.blend"))
# ---- preview renders (workbench, material colours, no shadows), worn on the arm and on its own
sc = bpy.context.scene
for eng in ('BLENDER_EEVEE', 'BLENDER_EEVEE_NEXT'):
    try: sc.render.engine = eng; break
    except TypeError: pass
# studio-like lighting: a sky world + a key light (metal needs something to reflect)
world = bpy.data.worlds.new("PreviewWorld"); sc.world = world; world.use_nodes = True
bg = world.node_tree.nodes.get("Background"); bg.inputs[0].default_value = (0.32, 0.36, 0.42, 1); bg.inputs[1].default_value = 0.9
key = bpy.data.objects.new("Key", bpy.data.lights.new("Key", 'SUN')); sc.collection.objects.link(key)
key.data.energy = 4.5; key.rotation_euler = (0.7, 0.2, 0.6)
fill = bpy.data.objects.new("Fill", bpy.data.lights.new("Fill", 'SUN')); sc.collection.objects.link(fill)
fill.data.energy = 1.2; fill.rotation_euler = (1.9, 0.0, 3.6)
for o in bpy.data.objects:
    if o.type == 'LIGHT' and o.name not in ('Key', 'Fill'): o.hide_render = True
sc.render.resolution_x, sc.render.resolution_y = 900, 700
sc.render.film_transparent = False
cam = bpy.data.objects.new("PreviewCam", bpy.data.cameras.new("PreviewCam")); sc.collection.objects.link(cam); sc.camera = cam
cam.data.lens = 60
cam.data.clip_start = 0.002   # close-ups: don't clip into the watch
def shot(name, dirv, dist):
    v = Vector(dirv).normalized()
    cam.location = centre + v * dist
    cam.rotation_euler = (-v).to_track_quat('-Z', 'Y').to_euler()
    sc.render.filepath = os.path.join(OUT, "preview", name + ".png")
    bpy.ops.render.render(write_still=True)
views = {"top": (Z, 0.16), "top_close": (Z, 0.10), "three_q": (Z + Y * 0.7 + X * 0.5, 0.17),
         "side_12": (Y + Z * 0.15, 0.15), "side_6": (-Y + Z * 0.15, 0.15), "along_from_hand": (X + Z * 0.12, 0.15),
         "along_from_elbow": (-X + Z * 0.12, 0.15), "under": (-Z + Y * 0.35, 0.17)}
for nme, (v, dd) in views.items(): shot("worn_" + nme, v, dd)
# debug: same close-up with the glass removed, to check the glass isn't hiding the dial colour
_gi = [i for i, m in enumerate(watch.data.materials) if m.name == "M_WatchGlass"][0]
_bm = bmesh.new(); _bm.from_mesh(watch.data); _keep = watch.data.copy()
bmesh.ops.delete(_bm, geom=[f for f in _bm.faces if f.material_index == _gi], context='FACES'); _bm.to_mesh(watch.data); _bm.free()
shot("worn_top_close_noglass", views["top_close"][0], views["top_close"][1])
_old = watch.data; watch.data = _keep; bpy.data.meshes.remove(_old)
body.hide_render = True
for nme in ("top_close", "three_q", "side_12", "under"): shot("alone_" + nme, views[nme][0], views[nme][1])
print("COSMETIC done", os.path.join(OUT, "SK_Watch.fbx"))
