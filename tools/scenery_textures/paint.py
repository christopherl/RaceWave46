#!/usr/bin/env python3
"""Repaints the natural materials of the courses at 16x the native size.

paint.py PACK_DIR OUT_DIR [HASH...]

The bundled HD picture of each texture stays the template for color, light and
shapes. Blades, leaves, grain, pores and cracks that never existed at its size
are painted on top. Signs, logos and people are left to the bundled pack.
"""
import json, os, struct, sys, zlib
from multiprocessing import Pool
import numpy as np
from PIL import Image, ImageDraw

MATERIALS = {
 'grass': '21e6e9de7d8c918e 34e857c6baf74bd0 5874861f9c9ef5c1 d3a0f383be5a1178 000ec2eb100ad843',
 'leaves': '20fc2a639ad088a5 d37bcb3d6aa3fcd4 f3a21a80a5afe442 61b7c50372b46280 059e53e10b555eb5 e9fe5d4e20bad0eb 154e094cccfef4b4 2f13f63d7b04587d 854e4a1eb0849af9 508a87849c630f1f f8b217b671594baf',
 'ground': '3e7615a34239a376 4ef618ac5d67e828 f419e9bcb45a3df8 f8049245f0bdfc26',
 'thatch': '6e872f8da8c7927b 9df4ebdde5e7f80b 5ac741b809d90aa3',
 'sand': '590027fa2ccd5aed 6f00b349febca65c 03b4e6ac255a9afe 69de662798a50f78 891884735de53000 f575de14464318cc 2f322c208b5587c0 f9170961e4646ad8 f8556182867821a9',
 'rock': 'f90d0bdcbe7cd648 eb255a76dd7880ba 1fb2ba2bee840825 197cd62c364b43c6 ef391d52a27a82c5 8d480ba0068337be 61f022b47cbf0aad a9468de189c66dd2 7c71b102822c2dcd 48d2b6e6e904e192 091f189272a70a21 96c28727430ba56d 8b3f0b40cda4b93f 106efe2c77ddcfa1 5ddc10604cd116f6 333abc7caef4fbee 8ed391f61e79143f 50a87760155877ba dde6b70aa538ff59 be57201d015f0e1c df989a2e6a09f105 40a94240f32d78b0 a39bbc635eb5e7c8 bfea80205cd49c69 317a8bc47cda3119',
 'concrete': '527857fe08ef69cb 899900971984b88e 52d73b8d4fb26cc8 1f26c4530c35d5b7 2a7d2d6197172974 5f83c612ce081866 4a3f84c0af513c82 9330b94e0abde36b',
 'wood_x': '21cad012d8776b3b ebbf635fddd116ed b104a053e7f3d7cb f09ca1d7960330fc 8af438aedad40a9e cf0e94c8345cf0e1 40f20c676a27eb85 20a248d23f39d505 6493b424f21b2a50',
 'wood_y': '5bc8af98b00be5c5 db9631f9819db576 9ecc8133ddf5fad8 6072c232398e6938',
 'hull': '0391e74f637ffc4e',
 'metal': '4ae04fd361a0aa8f 37237e9f59eaf29c 6b3d0398ff39734a f10721c45eca5c44 34293796a8d57454 33ab20ac04995144 515fefe7470ca62b 3784adb744c2b46d afd75317a7ca2089 65d381ddd89a3105 3b0cdac22e6d20d5 c453c125dea0e972',
 'snow': 'bea1f09c69189a83 63bde34844a21272',
 'ice': '02c7cb908039dd6a 055631d1dd3104a1 a22ebaf43dab1d3e c72ee457edd27e46',
 'plain': '0039f8b230327e9d e2a46c529e9b06f9 cdb49e539b6b7184 3f46cf65c3a90935 da37deb74b7634de',
}
# Woods painted on walls. Holes among the trunks would let the bright sky through.
WOODS = ('2f13f63d7b04587d',)
SCALE = 4  # Over the bundled pack, itself 4x native.

def load(path):
    if path.endswith('.png'):
        return np.asarray(Image.open(path).convert('RGBA'), np.float32) / 255
    d = open(path, 'rb').read()
    h, w = struct.unpack('<II', d[12:20])
    return np.frombuffer(d, np.uint8, w * h * 4, 148).reshape(h, w, 4).astype(np.float32) / 255

def tiles(a):
    """Whether opposite edges fit together, for y and x."""
    out = []
    for axis in (0, 1):
        b = np.moveaxis(a, axis, 0)
        inside = np.abs(np.diff(b, axis=0)).mean() + 1e-3
        out.append(bool(np.abs(b[0] - b[-1]).mean() < 4.0 * inside))
    return out

def pad(a, n, wrap):
    for axis in (0, 1):
        width = [(0, 0)] * a.ndim
        width[axis] = (n, n)
        a = np.pad(a, width, 'wrap' if wrap[axis] else 'edge')
    return a

def blur(a, sigma, wrap):
    if sigma <= 0: return a
    n = max(1, int(sigma * 3 + 0.5))
    k = np.exp(-0.5 * (np.arange(-n, n + 1) / sigma) ** 2); k /= k.sum()
    p = pad(a, n, wrap)
    p = sum(w * p[i:p.shape[0] - 2 * n + i] for i, w in enumerate(k))
    return sum(w * p[:, i:p.shape[1] - 2 * n + i] for i, w in enumerate(k)).astype(np.float32)

def enlarge(a, wrap):
    n = 8
    p = pad(a, n, wrap)
    size = (p.shape[1] * SCALE, p.shape[0] * SCALE)
    q = np.stack([np.asarray(Image.fromarray(p[..., c]).resize(size, Image.BICUBIC)) for c in range(p.shape[2])], -1)
    return q[n * SCALE:-n * SCALE, n * SCALE:-n * SCALE]

def crispen(a, wrap, steps=14):
    """Shock filter: soft steps become edges, without halos."""
    for _ in range(steps):
        p = pad(a, 1, wrap)
        c = p[1:-1, 1:-1]
        l, r, u, d = p[1:-1, :-2], p[1:-1, 2:], p[:-2, 1:-1], p[2:, 1:-1]
        smooth = pad(blur(c.mean(-1, keepdims=True), 1.6, wrap), 1, wrap)
        lap = smooth[1:-1, :-2] + smooth[1:-1, 2:] + smooth[:-2, 1:-1] + smooth[2:, 1:-1] - 4 * smooth[1:-1, 1:-1]
        def minmod(x, y): return np.where(x * y > 0, np.sign(x) * np.minimum(np.abs(x), np.abs(y)), 0)
        grad = np.sqrt(minmod(r - c, c - l) ** 2 + minmod(d - c, c - u) ** 2)
        a = c - np.tanh(lap * 60) * grad * 0.45
    return a

def noise(rng, h, w, cy, cx):
    """Smooth periodic noise with cy by cx cells, zero mean, about unit range."""
    cy, cx = max(1, min(int(cy), h)), max(1, min(int(cx), w))
    g = rng.uniform(-1, 1, (cy, cx)).astype(np.float32)
    def axis(n, c):
        t = np.arange(n) * c / n
        i = t.astype(int); f = (t - i).astype(np.float32); f = f * f * (3 - 2 * f)
        return i % c, (i + 1) % c, f
    y0, y1, fy = axis(h, cy); x0, x1, fx = axis(w, cx); fy = fy[:, None]
    return (g[y0][:, x0] * (1 - fx) + g[y0][:, x1] * fx) * (1 - fy) + (g[y1][:, x0] * (1 - fx) + g[y1][:, x1] * fx) * fy

def fbm(rng, h, w, cells, octaves, sy=1.0, sx=1.0, gain=0.55, ridged=False):
    out = np.zeros((h, w), np.float32); amp = 1.0; total = 0.0
    unit = min(h, w)
    for o in range(octaves):
        c = cells * 2 ** o
        n = noise(rng, h, w, c * h / unit * sy, c * w / unit * sx)
        out += amp * (1 - 2 * np.abs(n) if ridged else n); total += amp; amp *= gain
    return out / total

def relief(height, wrap, strength):
    """Light from the upper left on a height field."""
    p = pad(height, 1, wrap)
    dx = (p[1:-1, 2:] - p[1:-1, :-2]) * 0.5; dy = (p[2:, 1:-1] - p[:-2, 1:-1]) * 0.5
    return np.tanh((dx + dy) * -strength)

def strokes(base, rng, wrap, count, length, width, lean, spread, shade, down=False):
    """Thin overlapping blades in the local color, the nearer over the farther."""
    h, w = base.shape[:2]; q = 2  # Drawn at double size for soft edges.
    im = Image.fromarray((np.clip(base * 0.72, 0, 1) * 255).astype(np.uint8), 'RGB').resize((w * q, h * q), Image.BILINEAR)
    d = ImageDraw.Draw(im)
    ys = np.sort(rng.uniform(-0.05, 1.12, count)) * h; xs = rng.uniform(0, w, count)
    if down: ys = ys[::-1]
    size = rng.uniform(0.55, 1.35, count) * length; angle = lean + rng.normal(0, spread, count); bend = rng.normal(0, 0.35, count)
    light = rng.normal(1.0, shade, count); hue = rng.normal(0, 0.035, count)
    for x, y, s, a, b, g, t in zip(xs, ys, size, angle, bend, light, hue):
        sample = base[int(np.clip(y - s * 0.4, 0, h - 1)) if not wrap[0] else int(y - s * 0.4) % h, int(x) % w]
        path = []
        px, py = x, y
        for k in range(4):
            path.append((px, py)); r = a + b * k / 3
            px += np.sin(r) * s / 3; py -= np.cos(r) * s / 3
        for k in range(3):
            c = np.clip(sample * g * (0.78 + 0.22 * k) * np.array([1 + t, 1, 1 - t]), 0, 1) * 255
            for ox in ((-w, 0, w) if x < s or x > w - s else (0,)):
                for oy in ((-h, 0, h) if wrap[0] and (y < s or y > h - s) else (0,)):
                    d.line([((path[k][0] + ox) * q, (path[k][1] + oy) * q), ((path[k + 1][0] + ox) * q, (path[k + 1][1] + oy) * q)],
                        fill=tuple(int(v) for v in c), width=max(1, int(round(width * q * (1 - 0.28 * k)))))
    return np.asarray(im.resize((w, h), Image.BOX), np.float32) / 255

def foliage(base, rng, wrap, count, size, shade):
    """Clusters of small lit leaves in the local color."""
    h, w = base.shape[:2]; q = 2
    im = Image.fromarray((np.clip(base * 0.55, 0, 1) * 255).astype(np.uint8), 'RGB').resize((w * q, h * q), Image.BILINEAR)
    d = ImageDraw.Draw(im)
    order = np.linspace(0, 1, count)  # Deep leaves first and darker.
    for depth in order:
        x, y = rng.uniform(0, w), rng.uniform(0, h); s = size * rng.uniform(0.6, 1.4); a = rng.uniform(0, 6.283)
        c = base[int(y), int(x)] * (0.62 + 0.55 * depth) * rng.normal(1.0, shade) * np.array([1 + rng.normal(0, .05), 1, 1 + rng.normal(0, .05)])
        ca, sa = np.cos(a), np.sin(a)
        leaf = [(-1, 0), (-.3, -.42), (.45, -.34), (1, 0), (.45, .34), (-.3, .42)]
        lit = [(-1, 0), (-.3, -.42), (.45, -.34), (1, 0)]
        for ox in ((-w, 0, w) if x < s * 2 or x > w - s * 2 else (0,)):
            for oy in ((-h, 0, h) if wrap[0] and (y < s * 2 or y > h - s * 2) else (0,)):
                for shape, gain in ((leaf, 0.86), (lit, 1.16)):
                    d.polygon([((x + ox + (u * ca - v * sa) * s) * q, (y + oy + (u * sa + v * ca) * s) * q) for u, v in shape],
                        fill=tuple(int(v) for v in np.clip(c * gain, 0, 1) * 255))
    return np.asarray(im.resize((w, h), Image.BOX), np.float32) / 255

def lum(c): return c @ np.array([0.299, 0.587, 0.114], np.float32)

def keep_tone(new, base, wrap, sigma=14):
    """The picture's own light and color survive at a distance."""
    return np.clip(new * (blur(base, sigma, wrap) + 0.01) / (blur(new, sigma, wrap) + 0.01), 0, 1)

# The tanker's side as drawn: a lapped joint down the plate between two staggered
# rows of rivets, one along it above the red, and a few rivets on their own.
# Traced from the original at 512 by 1024, where they are only smudges.
HULL_RIVETS = [(35, 54), (186, 54), (62, 190), (152, 190), (63, 303), (151, 306), (62, 418), (148, 420), (30, 554), (180, 552),
    (129, 99), (125, 461), (135, 612), (316, 303), (444, 303), (441, 662), (387, 722), (35, 724), (341, 773)]
HULL_DOWN, HULL_ALONG, HULL_RED = 104, 689, 813

def hull_marks(h, w):
    """Distances to the marks, across the repeating edges: rivet offsets, joints."""
    y, x = np.mgrid[0:h, 0:w].astype(np.float32) + 0.5
    best = np.full((h, w), 1e9, np.float32); ox, oy = np.zeros((h, w), np.float32), np.zeros((h, w), np.float32)
    for cx, cy in HULL_RIVETS:
        dx = (x - cx + w / 2) % w - w / 2; dy = y - cy; d = np.hypot(dx, dy); near = d < best
        best = np.where(near, d, best); ox = np.where(near, dx, ox); oy = np.where(near, dy, oy)
    return best, ox, oy, np.where(y < HULL_ALONG, x - HULL_DOWN, 1e3), y - HULL_ALONG, y - HULL_RED

def hull_clean(base, rng, wrap):
    """The plate without its smudged marks, which are drawn anew."""
    d, ox, oy, down, along, red = hull_marks(*base.shape[:2])
    hide = np.maximum.reduce([np.clip((34 - np.hypot(ox, oy * 0.8)) / 8, 0, 1), np.clip((17 - np.abs(down)) / 5, 0, 1), np.clip((9 - np.abs(along)) / 4, 0, 1)])
    hide = (hide * (red < -14))[..., None]; keep = (1 - hide) * (red < -8)[..., None]
    fill, weight = np.zeros_like(base), np.zeros_like(keep)
    for sigma, share in ((9, 1.0), (22, 0.05), (45, 0.002)):
        fill += share * blur(base * keep, sigma, wrap); weight += share * blur(keep, sigma, wrap)
    fill = fill / np.maximum(weight, 1e-6)
    grain = fbm(rng, *base.shape[:2], 22, 4)[..., None] * np.array([0.30, 0.20, 0.24], np.float32)
    return np.clip(base * (1 - hide) + fill * (1 + grain) * hide, 0, 1).astype(np.float32)

def hull_draw(new, rng, wrap):
    d, ox, oy, down, along, red = hull_marks(*new.shape[:2]); shade = np.ones(d.shape, np.float32)
    line = lambda v, at, width: np.exp(-((v - at) / width) ** 2)
    for v in (down, along):  # The nearer plate ends in a lit edge and throws a thin shadow.
        shade *= (1 + 0.34 * line(v, -3.0, 1.6)) * (1 - 0.72 * line(v, 0.6, 1.9)) * (1 - 0.16 * line(v, 5.0, 4.0))
    size = 10.5; inside = np.clip(size - d + 0.5, 0, 1); lean = np.clip(-(ox * 0.45 + oy * 0.9) / size, -1, 1)
    head = 1 + 0.52 * np.clip(lean, 0, 1) - 0.42 * np.clip(-lean, 0, 1) + 0.50 * np.exp(-((ox + 3.2) ** 2 + (oy + 4.2) ** 2) / 7.0)
    around = (1 - 0.50 * np.exp(-(np.clip(d - size, 0, 99) / 2.6) ** 1.5)) * (1 - 0.30 * np.exp(-((ox - 2.5) ** 2 + (oy - size - 2) ** 2) / 60.0))
    shade *= around * (1 - inside) + head * inside
    # A little rust bleeds from under each head.
    run = np.exp(-(ox / 3.2) ** 2) * np.clip(oy / size - 0.8, 0, 1) * np.exp(-np.clip(oy - size, 0, 999) / 24.0) * (red < -4)
    run = 0.30 * run[..., None]; new = new * (1 - run) + run * np.array([0.36, 0.19, 0.11], np.float32) * (0.5 + 1.5 * lum(new)[..., None])
    return new * shade[..., None]

def hull_height(h, w, rng):
    d, ox, oy, down, along, red = hull_marks(h, w)
    lap = lambda v: np.where(v < 0, np.exp(np.clip(v, -999, 0) / 45.0), 0)
    height = 0.10 * np.maximum(lap(down), lap(along)) - 0.05 * np.exp(-((down - 2) / 2.5) ** 2) - 0.05 * np.exp(-((along - 2) / 2.5) ** 2)
    dome = np.sqrt(np.clip(1 - (d / 11.0) ** 2, 0, 1)); height = height + 0.30 * blur(dome.astype(np.float32), 0.8, (True, True))
    return height + 0.06 * fbm(rng, h, w, 3, 2) + 0.02 * (red > 0)

def heights(kind, base, rng, wrap):
    """Relief of a painted surface, 0 to 1: what stands out and what is sunken."""
    l = lum(base); h, w = l.shape; soft = blur(l, 2.5, wrap)
    p = pad(soft, 1, wrap); c = p[1:-1, 1:-1]
    xx = p[1:-1, 2:] + p[1:-1, :-2] - 2 * c; yy = p[2:, 1:-1] + p[:-2, 1:-1] - 2 * c
    xy = (p[2:, 2:] + p[:-2, :-2] - p[2:, :-2] - p[:-2, 2:]) / 4
    # Round spots are rivets, light or dark. They are painted about 20 texels wide.
    p = blur(l, 5.0, wrap); q = pad(p, 1, wrap); c = q[1:-1, 1:-1]
    rx = q[1:-1, 2:] + q[1:-1, :-2] - 2 * c; ry = q[2:, 1:-1] + q[:-2, 1:-1] - 2 * c
    rxy = (q[2:, 2:] + q[:-2, :-2] - q[2:, :-2] - q[:-2, 2:]) / 4
    round_ = np.sqrt(np.maximum(rx * ry - rxy * rxy, 0)); round_ *= np.minimum(np.abs(rx), np.abs(ry)) / np.maximum(np.maximum(np.abs(rx), np.abs(ry)), 1e-6)
    rivet = blur(np.clip(round_ / 0.0008 - 0.40, 0, 1), 1.8, wrap)
    # Dark lines are seams.
    seam = np.clip(np.maximum(xx, yy) / 0.004 - 0.35, 0, 1) * (1 - np.clip(rivet * 1.5, 0, 1))
    # Paint lies on the metal, rust has eaten into it.
    r, g, b = (blur(base[..., i], 1.5, wrap) for i in range(3))
    hue = (g - b) / np.maximum(r - b, 0.02)  # Zero is red, one is yellow; rust lies between.
    rust = np.clip((r - b) * 5 - 0.5, 0, 1) * np.clip((hue - 0.10) * 10, 0, 1) * np.clip((0.68 - hue) * 8, 0, 1)
    pits = fbm(rng, h, w, 40, 3, gain=0.7)
    dents = fbm(rng, h, w, 2, 2)
    out = 0.45 + 0.34 * rivet - 0.22 * blur(seam, 1.2, wrap) - 0.07 * rust + 0.055 * pits * (0.25 + rust) + 0.10 * dents
    if kind == 'hull': return np.clip(0.42 + hull_height(h, w, rng) + 0.05 * pits * (0.4 + rust) + 0.35 * (blur(l, 1.5, wrap) - blur(l, 14, wrap)), 0, 1)
    out = out + 0.55 * (blur(l, 1.5, wrap) - blur(l, 14, wrap)) * (1 - np.clip(rivet * 2, 0, 1))
    return np.clip(out, 0, 1)

def masonry(base, bumps, wrap, light_joints):
    """Relief of stone and boards: joints and gaps are dark, unless told otherwise."""
    l = lum(base)
    if light_joints:  # Joints are pale, their stones have a dark outline.
        joint = blur(np.clip((blur(l, 3, wrap) - 0.52) / 0.10, 0, 1), 3, wrap)
        body = 0.26 * (1 - np.clip(joint * 1.6, 0, 1))
    else:
        body = 0.13 * (1 + np.tanh((blur(l, 2.5, wrap) - blur(l, 38, wrap)) / 0.09))
    fine = 0.05 * np.tanh((blur(l, 1.2, wrap) - blur(l, 9, wrap)) / 0.05)
    return np.clip(0.30 + body + fine + bumps, 0, 1)

def paint(kind, a, rng, light_joints=False):
    wrap = tiles(a[..., :3])
    solid = a[..., 3:] > 0.5
    c = a[..., :3]
    if not solid.all():  # Grow colors into the transparent parts.
        m = solid.astype(np.float32); f = c * m
        for _ in range(6):
            n = blur(m, 2, wrap); g = blur(f, 2, wrap) / np.maximum(n, 1e-4)
            f = np.where(m > 0.5, f, g); m = np.where(n > 1e-3, 1.0, m).astype(np.float32); f = f * (m > 0)
        c = np.where(solid, c, f)
    alpha = enlarge(blur(a[..., 3:], 0.9, wrap), wrap)
    alpha = np.clip((alpha - 0.5) * 3.0 + 0.5, 0, 1)
    soft = np.clip(enlarge(blur(c, 1.0 if kind != 'plain' else 0.7, wrap), wrap), 0, 1)
    base = np.clip(crispen(soft, wrap), 0, 1)
    if kind == 'hull': base = hull_clean(base, rng, wrap)
    h, w = base.shape[:2]; area = h * w
    bumps = 0
    if kind == 'grass':
        new = keep_tone(strokes(base, rng, wrap, area // 26, 20, 1.5, 0.0, 0.42, 0.24), base, wrap, 9)
    elif kind == 'leaves':
        new = keep_tone(foliage(base, rng, wrap, area // 24, 5.2, 0.20), base, wrap, 7)
    elif kind == 'thatch':
        new = keep_tone(strokes(base, rng, wrap, area // 40, 60, 1.6, 3.1416, 0.07, 0.20, True), base, wrap, 9)
    elif kind in ('sand', 'ground'):
        grains = noise(rng, h, w, h / 1.5, w / 1.5) * 0.6 + noise(rng, h, w, h / 3, w / 3) * 0.4
        ripple = fbm(rng, h, w, 10, 3, sy=2.2, sx=0.7)
        new = base * (1 + 0.13 * grains[..., None] + 0.16 * relief(ripple, wrap, 9)[..., None])
        specks = blur(noise(rng, h, w, h / 3, w / 3), 0.9, wrap)[..., None]
        new = new * (1 - 0.9 * np.clip(specks - 0.44, 0, 0.2) + 0.6 * np.clip(-specks - 0.46, 0, 0.2))
        if kind == 'ground':
            green = np.clip((base[..., 1] - base[..., 0]) * 14 + 0.6, 0, 1)[..., None]
            new = new * (1 - green) + strokes(base, rng, wrap, area // 30, 18, 1.5, 0, 0.42, 0.22) * green
        new = keep_tone(new, base, wrap)
    elif kind in ('rock', 'concrete'):
        rough = 1.0 if kind == 'rock' else 0.55
        height = lum(base) * 2.2 + rough * (0.42 * fbm(rng, h, w, 8, 6, gain=0.62) + 0.20 * fbm(rng, h, w, 10, 4, ridged=True))
        crack = np.abs(fbm(rng, h, w, 4, 5, gain=0.6)); vein = np.clip(1 - crack / 0.012, 0, 1) * np.clip(fbm(rng, h, w, 3, 2) * 3, 0, 1)
        pores = np.clip(noise(rng, h, w, h / 5, w / 5) - 0.72, 0, 1) * 3.0
        tint = fbm(rng, h, w, 5, 4)[..., None] * np.array([0.06, 0.02, -0.05], np.float32) * rough
        new = base * (1 + 0.34 * rough ** 0.5 * relief(height, wrap, 6.5)[..., None] + 0.05 * noise(rng, h, w, h / 2, w / 2)[..., None] + tint)
        new = keep_tone(new * (1 - (0.42 * vein * np.clip(rough * 1.6 - 0.7, 0, 1) + 0.32 * pores * (1.3 - 0.5 * rough))[..., None]), base, wrap)
        bumps = 0.045 * (height - lum(base) * 2.2) - 0.07 * vein * rough - 0.06 * pores
    elif kind.startswith('wood'):
        sy, sx = (9.0, 0.55) if kind == 'wood_x' else (0.55, 9.0)
        warp = fbm(rng, h, w, 3, 3)
        fibre = fbm(rng, h, w, 6, 4, sy=sy, sx=sx, gain=0.7)
        ring = np.sin((np.arange(h)[:, None] if kind == 'wood_x' else np.arange(w)[None, :]) * 2 * np.pi * 22 / (h if kind == 'wood_x' else w) + warp * 7)
        dark = np.clip(fbm(rng, h, w, 9, 2, sy=sy, sx=sx * 0.7) - 0.42, 0, 1) * 1.6
        new = keep_tone(base * (1 + 0.30 * fibre + 0.09 * ring + 0.14 * relief(fibre, wrap, 5) - dark)[..., None], base, wrap)
        bumps = 0.07 * fibre - 0.10 * dark
    elif kind in ('metal', 'hull'):
        blotch = fbm(rng, h, w, 6, 6, gain=0.62)
        rust = np.clip(blotch * 2.2 - 0.15, 0, 1)[..., None] * np.clip((base[..., :1] - base[..., 2:]) * 4 + 0.25, 0, 1)
        scratch = np.clip(fbm(rng, h, w, 5, 3, sy=0.35, sx=11, gain=0.8) - 0.40, 0, 1) * 1.3
        height = lum(base) * 2.0 + 0.24 * blotch
        new = base * (1 + 0.24 * relief(height, wrap, 6)[..., None] + 0.14 * blotch[..., None] + 0.06 * noise(rng, h, w, h / 2, w / 2)[..., None])
        new = new * (1 - rust * 0.34) + rust * 0.34 * np.array([0.47, 0.24, 0.12], np.float32) * (lum(base)[..., None] * 1.3 + 0.35)
        new = keep_tone(new * (1 + scratch[..., None] * 0.55), base, wrap)
        if kind == 'hull': new = hull_draw(new, rng, wrap)
    elif kind == 'snow':
        drift = fbm(rng, h, w, 6, 5, sy=1.5)
        new = keep_tone(base * (1 + 0.16 * relief(drift, wrap, 14) + 0.045 * noise(rng, h, w, h / 1.5, w / 1.5))[..., None], base, wrap)
        new = np.where(noise(rng, h, w, h / 3, w / 3)[..., None] > 0.9, 1.0, new)
    elif kind == 'ice':
        run = fbm(rng, h, w, 5, 5, sy=0.5, sx=4.0, gain=0.62)
        new = keep_tone(base * (1 + 0.26 * relief(run + lum(base) * 1.4, wrap, 8) + 0.10 * run)[..., None], base, wrap)
    else:
        new = base * (1 + 0.10 * fbm(rng, h, w, 40, 3))[..., None]
    if kind in RELIEF and solid.all():
        shape = heights(kind, base, rng, wrap) if kind in ('metal', 'hull') else masonry(base, bumps, wrap, light_joints)
        alpha = ((0.6 + 0.4 * shape) if kind in ('metal', 'hull') else (0.5 + 0.5 * shape))[..., None]
    return np.concatenate([np.clip(new, 0, 1), alpha], -1)

RELIEF = ('metal', 'hull', 'rock', 'concrete', 'wood_x', 'wood_y')
# Alphas no other texture has in its smallest level: shiny and dull. See Wr64Relief.hlsli.
RELIEF_MARK, RELIEF_DULL = 0.7321, 182 / 255
# No height, but close up the shader continues their grain.
GROUND, GROUND_MARK = ('sand', 'ground', 'snow', 'ice', 'grass'), 190
# Walls whose joints are lighter than their stones.
LIGHT_JOINTS = ('dde6b70aa538ff59', 'f90d0bdcbe7cd648')

def dds_dull(image, path, mark=182):
    """Eight bits are enough for rough surfaces and faster to draw. Grain hides their steps."""
    a = image.astype(np.float32); levels = []; h, w = a.shape[:2]; rng = np.random.default_rng(7)
    while True:
        size = max(a.shape[:2]); b = np.clip(a, 0, 1) * 255; grain = 0.5
        if size <= 2: b[..., 3] = mark
        elif size > 64: grain = np.dstack([np.full(a.shape[:2] + (3,), 0.5), rng.uniform(0, 1, a.shape[:2])])
        levels.append(np.floor(np.minimum(b + grain, 255)).astype(np.uint8).tobytes())
        if size == 1: break
        if a.shape[0] > 1: a = (a[0::2] + a[1::2]) / 2
        if a.shape[1] > 1: a = (a[:, 0::2] + a[:, 1::2]) / 2
    dds(image, path, levels)

def dds_relief(image, path, mark):
    """Sixteen bits, so that the height in alpha has smooth slopes."""
    a = image.astype(np.float32); levels = []; h, w = a.shape[:2]
    while True:
        last = a.shape[0] == 1 and a.shape[1] == 1
        if last: a = a.copy(); a[..., 3] = mark
        texels = (np.clip(a, 0, 1) * 65535 + 0.5).astype('<u2')
        # Colors keep eight bits, which pack far better.
        texels[..., :3] = (np.clip(a[..., :3], 0, 1) * 255 + 0.5).astype('<u2') * 257
        levels.append(texels.tobytes())
        if last: break
        if a.shape[0] > 1: a = (a[0::2] + a[1::2]) / 2
        if a.shape[1] > 1: a = (a[:, 0::2] + a[:, 1::2]) / 2
    head = struct.pack('<4s7I44x', b'DDS ', 124, 0x2100F, h, w, w * 8, 0, len(levels))
    head += struct.pack('<2I4s5I', 32, 4, b'DX10', 0, 0, 0, 0, 0) + struct.pack('<5I', 0x401008, 0, 0, 0, 0)
    head += struct.pack('<5I', 11, 3, 0, 1, 0)
    open(path, 'wb').write(head + b''.join(levels))

def dds(image, path, levels=None, mark=None):
    a = image.astype(np.float32); ready = levels is not None; levels = levels or []
    while not ready:
        b = (np.clip(a, 0, 1) * 255 + 0.5).astype(np.uint8)
        if mark and max(a.shape[:2]) <= 2: b[..., 3] = mark  # Too small to ever be seen.
        levels.append(b.tobytes())
        h, w = a.shape[:2]
        if h == 1 and w == 1: break
        # Average colors by coverage so cut-outs get no dark rims.
        p = np.concatenate([a[..., :3] * (a[..., 3:] + 1e-3), a[..., 3:] + 1e-3], -1)
        if h > 1: p = (p[0::2] + p[1::2]) / 2
        if w > 1: p = (p[:, 0::2] + p[:, 1::2]) / 2
        a = np.concatenate([p[..., :3] / p[..., 3:], p[..., 3:] - 1e-3], -1)
    h, w = image.shape[:2]
    head = struct.pack('<4s7I44x', b'DDS ', 124, 0x2100F, h, w, w * 4, 0, len(levels))
    head += struct.pack('<2I4s5I', 32, 4, b'DX10', 0, 0, 0, 0, 0) + struct.pack('<5I', 0x401008, 0, 0, 0, 0)
    head += struct.pack('<5I', 28, 3, 0, 1, 0)
    assert len(head) == 148
    open(path, 'wb').write(head + b''.join(levels))

# Buoys are two half balls that end right at the edge of their texture. The game
# draws them on a larger square and repeats that edge outward, which shows as a
# cross once the small versions for the distance have color there. Draw every
# size with a round outline that stays one texel clear of it.
def half_ball(a):
    if a.shape[:2] != (128, 256): return 0
    solid = a[..., 3] > 0.5; top, bottom = solid[0].mean(), solid[-1].mean()
    if min(top, bottom) > 0.03 or not 0.9 < max(top, bottom) < 0.99: return 0
    return 1 if bottom > top else -1

def ball_levels(a, side):
    if side < 0: a = a[::-1]
    weight = np.where(a[..., 3:] > 0.9, 1.0, 0.0); color = a[..., :3] * weight
    # Color of the rim beyond the outline, for the texels that share it.
    for _ in range(12):
        grown = [pad(np.concatenate([color, weight], -1), 1, (False, False))[y:y + 128, x:x + 256] for y in range(3) for x in range(3)]
        spread = np.mean(grown, 0); empty = weight[..., 0] < 1e-3
        color[empty], weight[empty] = spread[empty][:, :3], spread[empty][:, 3:]
    color = color / np.maximum(weight, 1e-3)
    levels, w = [], 256
    while w >= 16:
        h, step = w // 2, 256 // w
        small = color.reshape(h, step, w, step, 3).mean((1, 3))
        y, x = np.mgrid[0:h, 0:w] + 0.5
        radius = min(0.972 * w / 2, w / 2 - 1.5)
        cover = np.clip(radius - np.hypot(x - w / 2, h - y) + 0.5, 0, 1)
        cover[0] = 0; cover[:, 0] = 0; cover[:, -1] = 0
        level = np.concatenate([small, cover[..., None]], -1)
        levels.append((np.clip(level[::side], 0, 1) * 255 + 0.5).astype(np.uint8).tobytes()); w //= 2
    return levels

def close_holes(a):
    """Clear spots below the tree tops become the dark between the trunks."""
    a = a.copy(); a[:a.shape[0] // 20, :, 3] = 0  # Stray texels of the wall below.
    top = a.shape[0] // 5; inside = np.zeros(a.shape[:2] + (1,), np.float32)
    inside[top:] = 1.0
    holes = inside * (a[..., 3:] < 0.9)
    near = np.clip(blur(holes, 1.6, (False, True)) * 6, 0, 1)
    dark = np.quantile(a[top:, :, :3].reshape(-1, 3), 0.3, axis=0)
    color = a[..., :3] * (1 - near) + dark * near
    return np.concatenate([color, np.maximum(a[..., 3:], inside)], -1).astype(np.float32)

def work(job):
    global SCALE
    kind, name, source, out = job
    a = load(source)
    SCALE = 2 if a.shape[0] * a.shape[1] > 128 * 256 else 4  # Some are larger to begin with.
    if kind == 'ball':
        side = half_ball(a)
        if not side: return None
        dds(a, os.path.join(out, 'textures', name + '.dds'), ball_levels(a, side))
        return name
    if name in WOODS: a = close_holes(a)
    r = paint(kind, a, np.random.default_rng(zlib.crc32(name.encode())), name in LIGHT_JOINTS)
    path = os.path.join(out, 'textures', name + '.dds')
    if kind in RELIEF and (a[..., 3] > 0.5).all():
        if kind in ('metal', 'hull'): dds_relief(r, path, RELIEF_MARK)
        else: dds_dull(r, path)
    elif kind in GROUND or kind == 'rock' or (kind in ('leaves', 'thatch') and (a[..., 3] > 0.5).all()):
        if (a[..., 3] > 0.5).all(): r[..., 3] = 1; dds_dull(r, path, GROUND_MARK)
        else: dds(r, path, mark=GROUND_MARK)  # Keeps its ragged edge.
    else: dds(r, path)
    return name

def main():
    pack, out, only = sys.argv[1], sys.argv[2], set(sys.argv[3:])
    data = json.load(open(os.path.join(pack, 'rt64.json')))
    where = {t['hashes']['rt64']: t['path'] for t in data['textures']}
    jobs = [(k, n, os.path.join(pack, where[n]), out) for k, v in MATERIALS.items() for n in v.split() if not only or n in only]
    painted = {j[1] for j in jobs}
    jobs += [('ball', n, os.path.join(pack, p), out) for n, p in where.items()
        if p.endswith('.dds') and n not in painted and (not only or n in only)]
    os.makedirs(os.path.join(out, 'textures'), exist_ok=True)
    with Pool(min(10, os.cpu_count() or 1)) as pool: done = [n for n in pool.map(work, jobs, 4) if n]
    json.dump({'configuration': data['configuration'], 'textures': [{'hashes': {'rt64': n}, 'path': f'textures/{n}.dds'} for n in done]},
        open(os.path.join(out, 'rt64.json'), 'w'), indent=1)
    print(len(done), 'textures')

if __name__ == '__main__': main()
