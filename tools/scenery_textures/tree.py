#!/usr/bin/env python3
"""tree.py OUT_DIR HEADER [HASH]: paints the leaves and bark of the modeled trees.

An original picture, 64 by 32 texels in the game: a bunch of leaves on the left
three quarters, bark on the right. HEADER gets that size as a table for the
game, OUT_DIR the large one for the texture pack under HASH.
"""
import json, os, sys
import numpy as np
from PIL import Image, ImageDraw
from paint import dds, fbm

W, H, LEAVES = 1024, 512, 736

def bunch(rng):
    q = 2; im = Image.new('RGBA', (LEAVES * q, H * q)); d = ImageDraw.Draw(im)
    cx, cy = LEAVES / 2, H / 2
    leaf = [(-1, 0), (-.55, -.40), (.1, -.50), (.65, -.27), (1, 0), (.65, .27), (.1, .50), (-.55, .40)]
    count = 1500
    for i in range(count):
        near = i / count  # The deep ones first and darker.
        a, r = rng.uniform(0, 2 * np.pi), np.sqrt(rng.uniform(0, 1)) * (1.0 - 0.10 * near)
        ragged = 0.86 + 0.09 * np.sin(5 * a + 1) + 0.05 * np.sin(11 * a + 2)
        x, y = cx + np.cos(a) * r * ragged * (cx - 26), cy + np.sin(a) * r * ragged * (cy - 26)
        s = rng.uniform(15, 25); turn = a + rng.normal(0, 0.8)
        high = 1 - (y - 0) / H
        light = (0.30 + 0.50 * near + 0.30 * high) * rng.normal(1, 0.13)
        warm = np.clip(near * 0.6 + high * 0.4 + rng.normal(0, 0.15), 0, 1)
        color = (np.array([0.13, 0.27, 0.13]) * (1 - warm) + np.array([0.47, 0.60, 0.20]) * warm) * light * 1.25
        c, sn = np.cos(turn), np.sin(turn)
        for shape, gain in ((leaf, 0.84), (leaf[:5], 1.12)):
            d.polygon([((x + (u * c - v * sn) * s) * q, (y + (u * sn + v * c) * s) * q) for u, v in shape],
                fill=tuple(int(k) for k in np.clip(color * gain, 0, 1) * 255) + (255,))
    a = np.asarray(im, np.float32) / 255
    p = np.concatenate([a[..., :3] * a[..., 3:], a[..., 3:]], -1).reshape(H, q, LEAVES, q, 4).mean((1, 3))
    return np.concatenate([p[..., :3] / np.maximum(p[..., 3:], 1e-3), p[..., 3:]], -1)

def bark(rng):
    w = W - LEAVES
    ridge = fbm(rng, H, w, 5, 5, sy=0.22, sx=1.6, ridged=True); fine = fbm(rng, H, w, 24, 3, sy=0.3)
    light = np.clip(0.62 + 0.55 * ridge + 0.16 * fine, 0.12, 1.1)[..., None]
    moss = np.clip(fbm(rng, H, w, 3, 3) * 1.6, 0, 0.5)[..., None]
    c = np.array([0.50, 0.43, 0.34]) * (1 - moss) + np.array([0.36, 0.42, 0.22]) * moss
    return np.concatenate([np.clip(c * light, 0, 1), np.ones((H, w, 1))], -1)

def bleed(a):
    """Leaf color under the clear parts, so that edges get no dark rim."""
    mean = (a[..., :3] * a[..., 3:]).sum((0, 1)) / a[..., 3].sum()
    return np.concatenate([a[..., :3] * a[..., 3:] + mean * (1 - a[..., 3:]), a[..., 3:]], -1)

def main():
    out, header = sys.argv[1:3]; rng = np.random.default_rng(46)
    big = np.concatenate([bleed(bunch(rng)), bark(rng)], 1)
    small = big.reshape(32, 16, 64, 16, 4).mean((1, 3))
    c = (np.clip(small[..., :3], 0, 1) * 31 + 0.5).astype(int)
    texels = (c[..., 0] << 11 | c[..., 1] << 6 | c[..., 2] << 1 | (small[..., 3] > 0.45)).ravel()
    with open(header, 'w') as f:
        f.write('#pragma once\n#include <array>\n#include <cstdint>\n\n// Leaves and bark of the modeled trees, 64 by 32 texels of 5551 color.\n'
            '// Painted by tools/scenery_textures/tree.py; no game assets.\nnamespace wr64::scenery_geometry {\n'
            'inline constexpr std::array<uint16_t, 2048> TreeTexels = {\n')
        for i in range(0, 2048, 16): f.write('    ' + ', '.join(f'0x{v:04X}' for v in texels[i:i + 16]) + ',\n')
        f.write('};\n}\n')
    Image.fromarray((np.clip(big, 0, 1) * 255).astype(np.uint8)).save(os.path.join(out, 'tree.png'))
    if len(sys.argv) > 3:
        name = sys.argv[3]; os.makedirs(os.path.join(out, 'textures'), exist_ok=True)
        dds(big, os.path.join(out, 'textures', name + '.dds'))
        path = os.path.join(out, 'rt64.json'); data = json.load(open(path))
        data['textures'] = [t for t in data['textures'] if t['hashes']['rt64'] != name] + [{'hashes': {'rt64': name}, 'path': f'textures/{name}.dds'}]
        json.dump(data, open(path, 'w'), indent=1)

if __name__ == '__main__': main()
