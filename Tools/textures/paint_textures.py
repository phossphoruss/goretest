"""Paints BLOODBATH's hand-made style textures (deterministic). Run: python3 Tools/textures/paint_textures.py <out_dir>
T_LeafSpray  - leafy twig spray on transparent background (foliage cards, alpha masked)
T_NeedleSpray- conifer needle spray (dark trees)
T_Bark       - tileable vertical bark fissures
T_StoneWorn  - tileable weathered stone: pits, cracks, stains
"""
import math, os, random, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

OUT = sys.argv[1] if len(sys.argv) > 1 else "Art/Textures"
os.makedirs(OUT, exist_ok=True)
R = random.Random(7)

def leaf_poly(cx, cy, length, width, ang, n=10):
    """Pointed oval leaf outline."""
    pts = []
    for i in range(n + 1):
        t = i / n
        w = math.sin(math.pi * t) ** 0.8 * width
        pts.append((t * length, w))
    for i in range(n, -1, -1):
        t = i / n
        w = math.sin(math.pi * t) ** 0.8 * width
        pts.append((t * length, -w))
    ca, sa = math.cos(ang), math.sin(ang)
    return [(cx + x * ca - y * sa, cy + x * sa + y * ca) for x, y in pts]

def spray(size=1024, needles=False):
    """Dense round cluster of leaves (or needle tufts) filling the card, edge leaves pointing outward."""
    S = size * 2                                   # supersample
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    cx, cy = S / 2, S / 2
    # a few twigs under the leaves
    for k in range(7):
        a = R.uniform(0, 6.28)
        d.line([(cx, cy), (cx + math.cos(a) * S * 0.4, cy + math.sin(a) * S * 0.4)], fill=(52, 36, 22, 255), width=int(S * 0.006))
    n = 520 if not needles else 420
    for i in range(n):
        rad = S * 0.40 * math.sqrt(R.random())
        a = R.uniform(0, 6.28)
        px, py = cx + math.cos(rad and a) * rad, cy + math.sin(a) * rad
        out = a + R.uniform(-0.9, 0.9)               # point roughly away from the centre
        depth = i / n                                # later leaves sit on top: lighter
        shade = (0.62 + 0.5 * depth) * R.uniform(0.85, 1.12) * (1.08 - 0.35 * (py / S))
        if needles:
            g = 70 * shade
            for j in range(9):
                na = out + (j - 4) * 0.16 + R.uniform(-0.05, 0.05)
                nl = S * R.uniform(0.04, 0.06)
                d.line([(px, py), (px + math.cos(na) * nl, py + math.sin(na) * nl)],
                       fill=(int(g * 0.42), int(g), int(g * 0.55), 255), width=int(S * 0.0035))
        else:
            ll = S * R.uniform(0.055, 0.085)
            base = (78 * shade, 108 * shade, 38 * shade)
            if R.random() < 0.1: base = (100 * shade, 108 * shade, 40 * shade)
            base = tuple(int(min(255, c)) for c in base)
            d.polygon(leaf_poly(px, py, ll, ll * 0.33, out), fill=base + (255,))
            tip = (px + math.cos(out) * ll * 0.9, py + math.sin(out) * ll * 0.9)
            d.line([(px, py), tip], fill=tuple(min(255, c + 26) for c in base) + (255,), width=max(2, int(S * 0.002)))
    img = img.filter(ImageFilter.GaussianBlur(0.8)).resize((size, size), Image.LANCZOS)
    a = np.array(img).astype(np.float32)
    a[..., 3] = np.where(a[..., 3] > 110, 255, 0)
    return Image.fromarray(np.clip(a, 0, 255).astype(np.uint8))

def tile_noise(size, scale, rng, octaves=4):
    """Tileable value noise via FFT-free bilinear on wrapped grids."""
    out = np.zeros((size, size), np.float32)
    amp, tot = 1.0, 0.0
    for o in range(octaves):
        n = scale * (2 ** o)
        g = rng.random((n, n)).astype(np.float32)
        xs = np.arange(size) * n / size
        i0 = np.floor(xs).astype(int); f = xs - i0; i1 = (i0 + 1) % n
        f = f * f * (3 - 2 * f)
        rows = g[i0][:, i0] * (1 - f)[None, :] + g[i0][:, i1] * f[None, :]
        rows2 = g[i1][:, i0] * (1 - f)[None, :] + g[i1][:, i1] * f[None, :]
        out += amp * (rows * (1 - f)[:, None] + rows2 * f[:, None])
        tot += amp; amp *= 0.5
    return out / tot

def bark(size=512):
    rng = np.random.default_rng(3)
    x = np.arange(size)[None, :] / size
    warp = tile_noise(size, 4, rng) * 0.25
    ridges = np.abs(np.sin((x + warp) * math.pi * 10))          # vertical fissures
    ridges = ridges ** 0.35
    fine = tile_noise(size, 32, rng, 3)
    v = 0.35 + 0.65 * ridges * (0.7 + 0.3 * fine)
    col = np.stack([v * 92, v * 66, v * 46], -1)
    lich = (tile_noise(size, 6, rng) > 0.66).astype(np.float32) * tile_noise(size, 40, rng)
    col = col * (1 - lich[..., None] * 0.5) + lich[..., None] * np.array([70, 82, 52]) * 0.5
    return Image.fromarray(np.clip(col, 0, 255).astype(np.uint8))

def stone(size=128):
    """Low-detail painted stone: a few soft light/dark patches only, small texture stretched over the wall."""
    rng = np.random.default_rng(11)
    v = 0.62 + 0.38 * (tile_noise(size, 2, rng, 1) - 0.5) + 0.22 * (tile_noise(size, 5, rng, 1) - 0.5)
    img = np.stack([v * 128, v * 123, v * 114], -1)
    im = Image.fromarray(np.clip(img, 0, 255).astype(np.uint8))
    return im.filter(ImageFilter.GaussianBlur(2))

def ground_detail(size=1024):
    """Soft painted ground, meant to be stretched over ~40 m of land: big light/dark patches and loose
    brush dabs, no fine noise. Neutral grey, multiplied over the biome colour."""
    rng = np.random.default_rng(21)
    v = 0.5 + 0.30 * (tile_noise(size, 3, rng, 2) - 0.5) + 0.16 * (tile_noise(size, 9, rng, 1) - 0.5)
    img = Image.fromarray(np.clip(v * 255, 0, 255).astype(np.uint8)).convert("RGB")
    d = ImageDraw.Draw(img, "RGBA")
    rr = random.Random(9)
    for _ in range(900):                                  # loose brush dabs, wrapped so it tiles
        x, y = rr.uniform(0, size), rr.uniform(0, size)
        w, h = rr.uniform(14, 40), rr.uniform(6, 16)
        g = rr.randint(95, 165); a = rr.randint(25, 60)
        for ox in (-size, 0, size):
            for oy in (-size, 0, size):
                d.ellipse([x + ox - w, y + oy - h, x + ox + w, y + oy + h], fill=(g, g, g, a))
    return img.filter(ImageFilter.GaussianBlur(3.5))

ground_detail().save(os.path.join(OUT, "T_GroundDetail.png"))
spray(1024).save(os.path.join(OUT, "T_LeafSpray.png"))
spray(1024, needles=True).save(os.path.join(OUT, "T_NeedleSpray.png"))
bark().save(os.path.join(OUT, "T_Bark.png"))
stone().save(os.path.join(OUT, "T_StoneWorn.png"))
print("ok")
