"""Gore kit (low-poly, deterministic): blood drop, splats, pool, stump cap. Run headless:
  blender -b --factory-startup --python Tools/blender/build_gore_kit.py -- <Art/Export dir>"""
import bpy, bmesh, math, os, random, sys
from mathutils import Vector
OUT = sys.argv[sys.argv.index("--") + 1]
r = random.Random(4)
def mat(n, c):
    m = bpy.data.materials.get(n) or bpy.data.materials.new(n); m.diffuse_color = (*c, 1); return m
def finish(name, bm, mats):
    me = bpy.data.meshes.new(name); bm.to_mesh(me); bm.free()
    for m in mats: me.materials.append(m)
    ob = bpy.data.objects.new(name, me); bpy.context.scene.collection.objects.link(ob)
    bpy.ops.object.select_all(action='DESELECT'); ob.select_set(True); bpy.context.view_layer.objects.active = ob
    bpy.ops.export_scene.fbx(filepath=os.path.join(OUT, name + ".fbx"), use_selection=True, object_types={'MESH'},
                             mesh_smooth_type='FACE', apply_unit_scale=True, apply_scale_options='FBX_SCALE_UNITS',
                             axis_forward='-Y', axis_up='Z')
    print("GORE", name, len(me.polygons))
blood = mat("M_Blood", (0.25, 0.0, 0.0)); flesh = mat("M_Flesh", (0.45, 0.05, 0.04)); bone = mat("M_Bone", (0.8, 0.75, 0.6))

# drop: 1 cm radius, slightly stretched (scaled along velocity in Unreal)
bm = bmesh.new(); bmesh.ops.create_icosphere(bm, subdivisions=1, radius=0.01); finish("SM_BloodDrop", bm, [blood])

def blob(name, lobes, rough, thick, satellites):
    """Flat irregular splat, 1 m across, top at z=thick (sits on the ground)."""
    bm = bmesh.new()
    def disc(cx, cy, rad, n, rough):
        ring = []
        for i in range(n):
            a = 2 * math.pi * i / n
            rr = rad * (1 + rough * (math.sin(a * lobes + r.uniform(0, 6)) * 0.5 + r.uniform(-0.5, 0.5)))
            ring.append(bm.verts.new((cx + math.cos(a) * rr, cy + math.sin(a) * rr, thick)))
        bm.faces.new(ring)
    disc(0, 0, 0.4, 14, rough)
    for _ in range(satellites):
        a = r.uniform(0, 6.28); d = r.uniform(0.45, 0.62)
        disc(math.cos(a) * d, math.sin(a) * d, r.uniform(0.03, 0.08), 6, 0.2)
    finish(name, bm, [blood])
blob("SM_BloodSplat_A", 5, 0.35, 0.004, 6)
blob("SM_BloodSplat_B", 3, 0.5, 0.004, 9)
blob("SM_BloodPool", 4, 0.15, 0.006, 0)

# stump cap: flesh disc with a bone core, 10 cm radius, faces +Z (Unreal aligns it to the joint)
bm = bmesh.new()
ring = [bm.verts.new((math.cos(2 * math.pi * i / 8) * 0.1, math.sin(2 * math.pi * i / 8) * 0.1, 0)) for i in range(8)]
inner = [bm.verts.new((math.cos(2 * math.pi * i / 8) * 0.035, math.sin(2 * math.pi * i / 8) * 0.035, 0.012)) for i in range(8)]
for i in range(8):
    f = bm.faces.new((ring[i], ring[(i + 1) % 8], inner[(i + 1) % 8], inner[i])); f.material_index = 0
core = bm.faces.new(inner); core.material_index = 1
finish("SM_StumpCap", bm, [flesh, bone])
