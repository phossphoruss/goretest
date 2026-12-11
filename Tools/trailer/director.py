"""BLOODBATH documentary trailer director. Runs inside the Unreal editor (via Tools/ue_mcp.py).

Workflow per shot:  prepare(shot) in the editor world -> start Simulate -> run(shot) drives cameras and
puppets from a Slate tick callback in real time while ffmpeg records the viewport. Puppets are ABBPuppet actors
(the real injury + gore components), so every hit, splat and torn limb comes from the game's gore system.
"""
import math, time
import unreal

FIGHT = unreal.Vector(11250, -8250, 0)     # meadow by the ruined wall
WALK = unreal.Vector(9000, -6200, 0)
L1, L2 = 41.7, 38.0                          # upper arm, forearm+hand (cm)

ues = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
V = unreal.Vector


# ------------------------------------------------------------------ maths helpers
def lerp(a, b, t): return a + (b - a) * t
def vlerp(a, b, t): return V(lerp(a.x, b.x, t), lerp(a.y, b.y, t), lerp(a.z, b.z, t))
def clamp(x, a=0.0, b=1.0): return max(a, min(b, x))
def smooth(t): t = clamp(t); return t * t * (3 - 2 * t)
def seg(t, a, b): return smooth((t - a) / (b - a)) if b > a else float(t >= a)
def length(v): return math.sqrt(v.x * v.x + v.y * v.y + v.z * v.z)
def norm(v):
    l = length(v); return V(v.x / l, v.y / l, v.z / l) if l > 1e-4 else V(0, 0, 1)
def cross(a, b): return V(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x)
def dot(a, b): return a.x * b.x + a.y * b.y + a.z * b.z
def yaw_to_face(d): return math.degrees(math.atan2(d.y, d.x)) - 90.0   # puppets face local +Y


def world():
    w = ues.get_game_world()
    return w if w else ues.get_editor_world()

def ground(x, y, w=None):
    w = w or world()
    h = unreal.SystemLibrary.line_trace_single(w, V(x, y, 30000), V(x, y, -5000), unreal.TraceTypeQuery.TRACE_TYPE_QUERY1,
                                               True, [], unreal.DrawDebugTrace.NONE, True)
    t = h.to_tuple()
    return t[4].z if t[0] else 0.0


def look(cam, target):
    d = target - cam
    ues.set_level_viewport_camera_info(cam, unreal.Rotator(0, math.degrees(math.atan2(d.z, math.hypot(d.x, d.y))),
                                                           math.degrees(math.atan2(d.y, d.x))))


# ------------------------------------------------------------------ puppet control
class Pup:
    def __init__(self, actor):
        self.a = actor
        self.home = actor.get_actor_location()

    def place(self, pos, face_dir, lean=0.0, roll=0.0, bob=0.0):
        """pos: ground position (z = ground); face_dir: horizontal facing; lean: forward pitch deg."""
        yaw = yaw_to_face(face_dir)
        self.a.set_actor_location_and_rotation(V(pos.x, pos.y, pos.z + bob), unreal.Rotator(lean, roll, yaw), False, True)
        self.pos, self.face = pos, norm(V(face_dir.x, face_dir.y, 0))

    def local(self, left, fwd, up):
        """Point relative to the puppet: left/forward/up in cm (forward = facing)."""
        f = self.face
        l = V(f.y, -f.x, 0)                           # a +Y-facing body has its left hand on +X
        return V(self.pos.x + l.x * left + f.x * fwd, self.pos.y + l.y * left + f.y * fwd, self.pos.z + up)

    def bone(self, n): return self.a.get_bone_world_location(n)

    def arm(self, side, target, hint=None):
        """Two-bone IK: shoulder -> elbow -> hand at target. hint: world direction the elbow bends toward."""
        s = self.bone("upperarm_" + side)
        d = target - s
        D = clamp(length(d), 5.0, L1 + L2 - 0.5)
        dn = norm(d)
        hint = hint or V(0, 0, -1)
        perp = hint - dn * dot(hint, dn)
        perp = norm(perp) if length(perp) > 1e-3 else norm(cross(dn, V(0, 0, 1)))
        a = (L1 * L1 - L2 * L2 + D * D) / (2 * D)
        h = math.sqrt(max(L1 * L1 - a * a, 0.0))
        elbow = s + dn * a + perp * h
        hand = s + dn * D
        self.a.aim_bone("upperarm_" + side, elbow)
        self.a.aim_bone("forearm_" + side, hand)
        self.a.aim_bone("hand_" + side, hand + dn * 10)

    def head(self, target): self.a.aim_bone("head", target)


def puppets():
    w = world()
    acts = unreal.GameplayStatics.get_all_actors_of_class(w, unreal.BBPuppet)
    return {a.get_actor_label(): Pup(a) for a in acts}


# ------------------------------------------------------------------ shot setup (editor world, before Simulate)
def clear():
    for a in eas.get_all_level_actors():
        if a.get_actor_label().startswith("TR_"): a.destroy_actor()

def spawn(label, x, y, face_deg=0.0, z=None):
    w = ues.get_editor_world()
    z = ground(x, y, w) if z is None else z
    a = eas.spawn_actor_from_class(unreal.BBPuppet, V(x, y, z), unreal.Rotator(0, 0, face_deg - 90))
    a.set_actor_label(label)
    return a

def plinth_spots(n):
    w = ues.get_editor_world()
    gen = [a for a in eas.get_all_level_actors() if isinstance(a, unreal.BBArenaGenerator)][0]
    spots = []
    for c in gen.get_components_by_class(unreal.HierarchicalInstancedStaticMeshComponent):
        if c.static_mesh and c.static_mesh.get_name() == "SM_Plinth":
            for i in range(c.get_instance_count()):
                t = c.get_instance_transform(i, True); spots.append(t.translation)
    spots.sort(key=lambda p: math.atan2(p.y, p.x))
    return spots[:n] if n else spots

def prepare(shot):
    clear()
    if shot == "plinths":
        for i, p in enumerate(plinth_spots(0)):
            ang = math.degrees(math.atan2(-p.y, -p.x))
            spawn("TR_P%02d" % i, p.x, p.y, ang, p.z + 41)
    elif shot == "walk":
        spawn("TR_A", WALK.x, WALK.y, 30)
    elif shot in ("faceoff", "fight", "rip", "after"):
        spawn("TR_A", FIGHT.x - 60, FIGHT.y, 0)
        spawn("TR_V", FIGHT.x + 60, FIGHT.y, 180)
    return shot


# ------------------------------------------------------------------ shots (t in seconds since start)
def shot_establish(t, s):
    u = smooth(t / 9.0)
    cam = vlerp(V(-14000, -15000, 7500), V(-6500, -6500, 2600), u)
    look(cam, vlerp(V(0, 0, 0), V(0, 0, 300), u))

def shot_plinths(t, s):
    if "init" not in s:
        s["init"] = 1; s["p"] = puppets()
        for k, p in s["p"].items():
            p.base = p.a.get_actor_location(); p.phase = hash(k) % 100 / 15.0
    for k, p in s["p"].items():
        d = V(-p.base.x, -p.base.y, 0)
        sway = math.sin(t * 1.3 + p.phase)
        p.place(p.base, d, lean=sway * 2.0, bob=0)
        p.arm("l", p.local(32 + sway * 4, 8, 40), V(0, 0, -1))
        p.arm("r", p.local(-32 - sway * 4, 8, 40), V(0, 0, -1))
        p.head(p.local(math.sin(t * 0.7 + p.phase) * 60, 300, 110))
    a = math.radians(-120 + t * 7)
    cam = V(math.cos(a) * 3000, math.sin(a) * 3000, 230)
    look(cam, V(math.cos(a + 0.5) * 1600, math.sin(a + 0.5) * 1600, 80))

def stride(p, start, direction, t, speed=170.0, period=0.62):
    """Arm-walk: both hands plant ahead, the body vaults over them, hands swing forward again."""
    f = norm(direction)
    dist = speed * t
    pos = V(start.x + f.x * dist, start.y + f.y * dist, 0)
    pos.z = ground(pos.x, pos.y)
    ph = (t / period) % 1.0
    k = int(t / period)
    bob = 18 * math.sin(ph * math.pi) + 6
    p.place(pos, f, lean=18 - 10 * math.sin(ph * math.pi), bob=bob)
    plant_d = speed * period * (k + 0.35) + 45           # hands land ahead and stay put while planted
    for side, sgn in (("l", 1), ("r", -1)):
        left = V(f.y, -f.x, 0)
        plant = V(start.x + f.x * plant_d + left.x * 30 * sgn, start.y + f.y * plant_d + left.y * 30 * sgn, 0)
        plant.z = ground(plant.x, plant.y) + 4
        if ph < 0.55:
            target = plant
        else:                                              # swinging forward through the air
            u = (ph - 0.55) / 0.45
            nxt = V(plant.x + f.x * speed * period, plant.y + f.y * speed * period, plant.z)
            target = vlerp(plant, nxt, smooth(u)) + V(0, 0, 45 * math.sin(u * math.pi))
        p.arm(side, target, V(left.x * sgn, left.y * sgn, 0.3))
    return pos

def shot_walk(t, s):
    if "init" not in s: s["init"] = 1; s["p"] = puppets()
    p = s["p"]["TR_A"]
    d = V(math.cos(math.radians(30)), math.sin(math.radians(30)), 0)
    pos = stride(p, WALK, d, t)
    p.head(pos + d * 500 + V(0, 0, 90))
    side = V(-d.y, d.x, 0)
    cam = pos + side * (420 - t * 12) + d * (120 - t * 10) + V(0, 0, 70)
    look(cam, pos + V(0, 0, 60) + d * 40)

def face_pair(s):
    A, Vp = s["p"]["TR_A"], s["p"]["TR_V"]
    return A, Vp

def guard(p, t, ph=0.0):
    p.arm("l", p.local(22, 38 + 6 * math.sin(t * 5 + ph), 85), V(0, 0, -1))
    p.arm("r", p.local(-22, 38 + 6 * math.sin(t * 5 + ph + 1), 85), V(0, 0, -1))

def shot_faceoff(t, s):
    if "init" not in s: s["init"] = 1; s["p"] = puppets()
    A, Vp = face_pair(s)
    ang = t * 0.35
    r = 70 - 8 * seg(t, 0, 6)
    c = FIGHT
    pa = V(c.x - math.cos(ang) * r, c.y - math.sin(ang) * r, 0); pa.z = ground(pa.x, pa.y)
    pv = V(c.x + math.cos(ang) * r, c.y + math.sin(ang) * r, 0); pv.z = ground(pv.x, pv.y)
    A.place(pa, pv - pa, lean=10, bob=4 * math.sin(t * 6))
    Vp.place(pv, pa - pv, lean=8, bob=4 * math.sin(t * 6 + 2))
    guard(A, t); guard(Vp, t, 1.7)
    A.head(Vp.bone("head")); Vp.head(A.bone("head"))
    cam = V(c.x + 40 + t * 10, c.y - 330 + t * 25, ground(c.x, c.y - 330) + 75)
    look(cam, V(c.x, c.y, ground(c.x, c.y) + 75))

def punch(p, side, target, u):
    """u 0..1: wind back, strike, recover."""
    sgn = 1 if side == "l" else -1
    rest = p.local(22 * sgn, 38, 85)
    back = p.local(28 * sgn, 5, 95)
    if u < 0.35: tgt = vlerp(rest, back, smooth(u / 0.35))
    elif u < 0.55: tgt = vlerp(back, target, smooth((u - 0.35) / 0.2))
    else: tgt = vlerp(target, rest, smooth((u - 0.55) / 0.45))
    p.arm(side, tgt, V(0, 0, -1))

def shot_fight(t, s):
    if "init" not in s: s["init"] = 1; s["p"] = puppets(); s["hits"] = set()
    A, Vp = face_pair(s)
    c = FIGHT
    pa = V(c.x - 62, c.y, 0); pa.z = ground(pa.x, pa.y)
    pv = V(c.x + 62, c.y, 0); pv.z = ground(pv.x, pv.y)
    # exchanges: (start, attacker, side, target part)
    plan = [(0.4, "A", "r", "head"), (1.5, "V", "l", "spine"), (2.4, "A", "l", "head"), (3.3, "A", "r", "head"), (4.4, "V", "r", "head")]
    knockA = knockV = 0.0
    for (st, who, side, part) in plan:
        if st <= t < st + 0.8:
            atk, dfn = (A, Vp) if who == "A" else (Vp, A)
            tgt = dfn.bone(part) + V(0, 0, 8 if part == "head" else 25)
            u = (t - st) / 0.8
            key = (st, who)
            if u >= 0.48 and key not in s["hits"]:
                s["hits"].add(key)
                d = norm(tgt - atk.bone("upperarm_" + side))
                dfn.a.hit(unreal.BBBodyPart.HEAD if part == "head" else unreal.BBBodyPart.TORSO, unreal.BBDamageKind.BLUNT,
                          650.0, 1.0, tgt, d)
                dfn.a.get_gore().burst(tgt, d, 14)
        if st + 0.38 <= t < st + 0.9:
            k = math.sin(clamp((t - st - 0.38) / 0.5) * math.pi)
            if who == "A": knockV = max(knockV, k)
            else: knockA = max(knockA, k)
    A.place(pa + V(-knockA * 14, 0, 0), pv - pa, lean=10 - knockA * 18, roll=knockA * 6, bob=3 * math.sin(t * 7))
    Vp.place(pv + V(knockV * 14, 0, 0), pa - pv, lean=10 - knockV * 18, roll=-knockV * 8, bob=3 * math.sin(t * 7 + 1))
    guard(A, t); guard(Vp, t, 2)
    for (st, who, side, part) in plan:
        if st <= t < st + 0.8:
            atk, dfn = (A, Vp) if who == "A" else (Vp, A)
            punch(atk, side, dfn.bone(part) + V(0, 0, 8 if part == "head" else 25), (t - st) / 0.8)
    A.head(Vp.bone("head")); Vp.head(A.bone("head"))
    cam = V(c.x - 30 + t * 8, c.y + 300 - t * 10, ground(c.x, c.y + 300) + 85)
    look(cam, V(c.x, c.y, ground(c.x, c.y) + 80))

def shot_rip(t, s):
    if "init" not in s: s["init"] = 1; s["p"] = puppets(); s["limb"] = None
    A, Vp = face_pair(s)
    c = FIGHT
    pull = seg(t, 1.5, 2.6)
    pa = V(c.x - 58 - 30 * pull, c.y, 0); pa.z = ground(pa.x, pa.y)
    stagger = seg(t, 2.6, 4.2)
    pv = V(c.x + 58 - 24 * pull + 75 * stagger, c.y + 40 * stagger, 0); pv.z = ground(pv.x, pv.y)
    A.place(pa, pv - pa, lean=8 - 22 * pull + 14 * seg(t, 2.6, 3.2), bob=2)
    Vp.place(pv, pa - pv, lean=14 * pull - 20 * stagger, roll=-12 * stagger, bob=2)
    Vp.arm("r", Vp.local(-24, 34 - 20 * stagger, 80 + 20 * stagger), V(0, 0, -1))
    if s["limb"] is None:
        # victim's left arm raised to guard; attacker grabs the forearm and hauls on it
        reach = seg(t, 0.3, 1.3)
        grab_pt = Vp.bone("forearm_l") * 0.5 + Vp.bone("hand_l") * 0.5
        Vp.arm("l", vlerp(Vp.local(22, 38, 88), A.local(0, 70, 92) + V(0, 0, 0), pull), V(0, 0, -1))
        A.arm("r", vlerp(A.local(-22, 38, 85), grab_pt, reach), V(0, 0, -1))
        A.arm("l", A.local(26, 20, 70), V(0, 0, -1))
        if t >= 2.6:
            d = norm(pa - pv)
            limb = Vp.a.rip_off(unreal.BBBodyPart.UPPER_ARM_L, V(d.x, d.y, 0.35))
            if limb:
                limb.hold_in(A.a.get_body(), "hand_r")
            s["limb"] = limb or "none"
    else:
        lift = seg(t, 2.8, 3.8)
        A.arm("r", vlerp(A.local(-30, 40, 80), A.local(-35, 15, 175), lift), V(0, -1, 0))
        A.arm("l", A.local(26, 20, 70), V(0, 0, -1))
    A.head(Vp.bone("head")); Vp.head(vlerp(A.bone("head"), Vp.local(80, 40, 60), stagger))
    cam = vlerp(V(c.x - 20, c.y + 330, ground(c.x, c.y + 330) + 105), V(c.x + 30, c.y + 290, ground(c.x, c.y + 290) + 95), seg(t, 0, 4))
    look(cam, V(c.x + 20, c.y, ground(c.x, c.y) + 85))

def shot_after(t, s):
    """Rip again off-camera at t=0, then the finishing blow with the arm and the fall."""
    if "init" not in s:
        s["init"] = 1; s["p"] = puppets()
        A, Vp = face_pair(s)
        c = FIGHT
        pa = V(c.x - 90, c.y, 0); pa.z = ground(pa.x, pa.y)
        pv = V(c.x + 120, c.y + 40, 0); pv.z = ground(pv.x, pv.y)
        A.place(pa, pv - pa); Vp.place(pv, pa - pv)
        A.arm("r", A.local(-30, 40, 80))
        limb = Vp.a.rip_off(unreal.BBBodyPart.UPPER_ARM_L, V(-1, 0, 0.3))
        if limb: limb.hold_in(A.a.get_body(), "hand_r")
        s["hit"] = False
    A, Vp = face_pair(s)
    c = FIGHT
    step = seg(t, 0.3, 1.6)
    pv0 = V(c.x + 120, c.y + 40, 0)
    pa = vlerp(V(c.x - 90, c.y, 0), V(c.x + 40, c.y + 20, 0), step); pa.z = ground(pa.x, pa.y)
    pv = V(pv0.x, pv0.y, ground(pv0.x, pv0.y))
    A.place(pa, pv - pa, lean=12, bob=10 * abs(math.sin(t * 5)) * (1 - seg(t, 1.6, 1.8)))
    swing = seg(t, 1.7, 2.15)
    raise_ = seg(t, 1.0, 1.6)
    up = A.local(-30, 10, 180); down = Vp.bone("head") + V(0, 0, 5)
    A.arm("r", vlerp(vlerp(A.local(-30, 40, 80), up, raise_), down, swing), V(0, -1, 0))
    A.arm("l", A.local(26, 20, 70))
    if swing >= 1.0 and not s["hit"]:
        s["hit"] = True
        d = norm(pv - pa)
        Vp.a.hit(unreal.BBBodyPart.HEAD, unreal.BBDamageKind.BLUNT, 1100.0, 1.2, Vp.bone("head"), d)
        Vp.a.get_gore().burst(Vp.bone("head"), d, 30)
    fall = seg(t, 2.2, 3.0)
    Vp.place(V(pv.x + 40 * fall, pv.y + 10 * fall, pv.z - 22 * fall), pa - pv, lean=-80 * fall, roll=-10 * fall)
    Vp.arm("r", Vp.local(-30, 20 + 30 * fall, 60 - 40 * fall))
    Vp.head(Vp.local(0, 100, 150))
    A.head(Vp.bone("spine"))
    u = seg(t, 2.8, 8.0)
    cam = vlerp(V(c.x + 20, c.y - 260, ground(c.x, c.y - 260) + 90), V(c.x - 150, c.y - 500, ground(c.x, c.y - 500) + 420), u)
    look(cam, V(c.x + 60, c.y + 20, ground(c.x, c.y) + 40))

SHOTS = {"establish": shot_establish, "plinths": shot_plinths, "walk": shot_walk, "faceoff": shot_faceoff,
         "fight": shot_fight, "rip": shot_rip, "after": shot_after}

_state = {}

def run(shot, duration, hold=0.8):
    """Drives `shot` for duration seconds after a short hold (so the recorder can start)."""
    stop()
    for g in unreal.GameplayStatics.get_all_actors_of_class(world(), unreal.BBGoreManager):
        g.set_editor_property("drop_scale", 1.3)
    fn = SHOTS[shot]
    st = {"t0": time.time() + hold, "s": {}, "fn": fn, "dur": duration}
    fn(0.0, st["s"])
    def tick(dt):
        t = time.time() - st["t0"]
        if t > st["dur"] + 0.5:
            stop(); return
        try:
            fn(max(t, 0.0), st["s"])
        except Exception as e:
            unreal.log_error("director: %s" % e); stop()
    st["h"] = unreal.register_slate_post_tick_callback(tick)
    _state["cur"] = st
    return "running " + shot

def stop():
    st = _state.pop("cur", None)
    if st and "h" in st:
        unreal.unregister_slate_post_tick_callback(st["h"])
