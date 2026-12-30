#!/usr/bin/env python3
"""palm.py OUT_DIR HEADER [HASH]: paints the frond and bark of the modeled palms.

An original picture, 64 by 32 texels in the game: above a frond from its stem on
the left to its tip, below the ringed bark of the trunk, which also runs from
left to right. HEADER gets that size as a table for the game, OUT_DIR the large
one for the texture pack under HASH.
"""
import json, os, sys
import numpy as np
from PIL import Image, ImageDraw
from paint import dds, fbm
from tree import bleed

W, H, FROND = 1024, 512, 336

def frond(rng):
    q = 2; im = Image.new('RGBA', (W * q, FROND * q)); d = ImageDraw.Draw(im); mid = FROND / 2 - 8
    count = 46
    for i in range(count):
        for side in (-1, 1):
            t = (i + (0.5 if side > 0 else 0)) / count; x = 44 + t * (W - 130)
            # Short at the stem, longest before the middle, short again at the tip.
            length = 215 * min(1, 0.55 + 2.2 * t) * (1 - 0.66 * max(t - 0.35, 0) / 0.65) * rng.uniform(0.90, 1.05)
            lean = 1.22 - 0.45 * t + rng.normal(0, 0.05); wide = rng.uniform(9.5, 11.5) * (1 - 0.30 * t)
            pts = []
            for k in range(7):
                s = k / 6; turn = lean - 0.42 * s  # They bend toward the tip.
                pts.append((x + np.cos(turn) * length * s, mid + side * min(np.sin(turn) * length * s, FROND / 2 - 14), wide * (1 - s ** 2.2) * (0.6 + 0.4 * min(1, 4 * s))))
            tone = rng.normal(1, 0.12); warm = np.clip(0.35 + 0.45 * t + rng.normal(0, 0.12), 0, 1)
            color = (np.array([0.17, 0.33, 0.12]) * (1 - warm) + np.array([0.45, 0.58, 0.20]) * warm) * tone
            for a, b in zip(pts, pts[1:]):
                for (o0, o1), gain in (((-1, 0), 0.80), ((0, 1), 1.12)):  # Folded along its middle.
                    d.polygon([((a[0] - side * a[2] * o0 * 0.6) * q, (a[1] + a[2] * o0 * 0.8) * q), ((b[0] - side * b[2] * o0 * 0.6) * q, (b[1] + b[2] * o0 * 0.8) * q),
                        ((b[0] - side * b[2] * o1 * 0.6) * q, (b[1] + b[2] * o1 * 0.8) * q), ((a[0] - side * a[2] * o1 * 0.6) * q, (a[1] + a[2] * o1 * 0.8) * q)],
                        fill=tuple(int(k) for k in np.clip(color * gain, 0, 1) * 255) + (255,))
    for w, c in ((9, (120, 128, 58)), (4, (178, 178, 96))):
        d.polygon([(0, (mid - w) * q), (0, (mid + w) * q), ((W - 60) * q, (mid + 2) * q), ((W - 60) * q, (mid - 2) * q)], fill=c + (255,))
    a = np.asarray(im, np.float32) / 255
    p = np.concatenate([a[..., :3] * a[..., 3:], a[..., 3:]], -1).reshape(FROND, q, W, q, 4).mean((1, 3))
    return np.concatenate([p[..., :3] / np.maximum(p[..., 3:], 1e-3), p[..., 3:]], -1)

def bark(rng):
    h = H - FROND; x = np.arange(W)[None, :]; y = np.arange(h)[:, None]
    # Scars of old fronds: a dark notch with a light lip, twelve to the picture.
    wave = x / W * 12 + 0.10 * np.sin(y / h * 2 * np.pi) + 0.10 * fbm(rng, h, W, 6, 3)
    ring = wave % 1.0
    light = 0.60 + 0.34 * ring - 0.42 * np.exp(-(ring / 0.10) ** 2) + 0.20 * fbm(rng, h, W, 22, 4, sx=0.35) + 0.14 * fbm(rng, h, W, 5, 3)
    c = np.array([0.62, 0.52, 0.40])[None, None] * np.clip(light, 0.12, 1.15)[..., None]
    return np.concatenate([np.clip(c, 0, 1), np.ones((h, W, 1))], -1)

def main():
    out, header = sys.argv[1:3]; rng = np.random.default_rng(64)
    big = np.concatenate([bleed(frond(rng)), bark(rng)], 0)
    small = big.reshape(32, 16, 64, 16, 4).mean((1, 3))
    c = (np.clip(small[..., :3], 0, 1) * 31 + 0.5).astype(int)
    texels = (c[..., 0] << 11 | c[..., 1] << 6 | c[..., 2] << 1 | (small[..., 3] > 0.45)).ravel()
    with open(header, 'w') as f:
        f.write('#pragma once\n#include <array>\n#include <cstdint>\n\n// Frond and bark of the modeled palms, 64 by 32 texels of 5551 color.\n'
            '// Painted by tools/scenery_textures/palm.py; no game assets.\nnamespace wr64::scenery_geometry {\n'
            'inline constexpr std::array<uint16_t, 2048> PalmTexels = {\n')
        for i in range(0, 2048, 16): f.write('    ' + ', '.join(f'0x{v:04X}' for v in texels[i:i + 16]) + ',\n')
        f.write('};\n}\n')
    Image.fromarray((np.clip(big, 0, 1) * 255).astype(np.uint8)).save(os.path.join(out, 'palm.png'))
    if len(sys.argv) > 3:
        name = sys.argv[3]; os.makedirs(os.path.join(out, 'textures'), exist_ok=True)
        dds(big, os.path.join(out, 'textures', name + '.dds'))
        path = os.path.join(out, 'rt64.json'); data = json.load(open(path))
        data['textures'] = [t for t in data['textures'] if t['hashes']['rt64'] != name] + [{'hashes': {'rt64': name}, 'path': f'textures/{name}.dds'}]
        json.dump(data, open(path, 'w'), indent=1)

if __name__ == '__main__': main()
