#!/usr/bin/env python3
"""harbor.py OUT_DIR HEADER [HASH]: paints what containers, cranes and rocks are made of.

An original picture, 64 by 32 texels in the game: corrugated steel, the doors of
a container, riveted plate and stone, side by side. HEADER gets that size as a
table for the game, OUT_DIR the large one for the texture pack under HASH.
Colors are pale; the models tint them.
"""
import json, os, sys
import numpy as np
from PIL import Image
from paint import dds_dull, fbm, blur, cells

H = 512
def smooth(a, b, x): return np.clip((x - a) / (b - a), 0, 1) ** 2 * (3 - 2 * np.clip((x - a) / (b - a), 0, 1))

def worn(rng, h, w, height, streak=1.0):
    """Paint on steel: grime runs down, rust starts at the lower edge."""
    y = np.linspace(0, 1, h)[:, None]
    run = fbm(rng, h, w, 4, 4, sy=0.25, sx=5, gain=0.6); blot = fbm(rng, h, w, 6, 5, gain=0.6)
    light = 0.80 + 0.05 * blot - 0.10 * streak * np.clip(run, 0, 1) - 0.10 * smooth(0.75, 1.0, y)
    rust = np.clip((blot * 0.9 + 0.5 * run + 0.55 * smooth(0.7, 1.0, y) + 0.35 * smooth(0.12, 0.0, y) - 0.62) * 5, 0, 1)[..., None]
    c = np.repeat(light[..., None], 3, 2) * np.array([1.0, 0.99, 0.97])
    c = c * (1 - 0.72 * rust) + 0.72 * rust * np.array([0.40, 0.21, 0.12]) * (0.8 + 0.5 * blot[..., None])
    return c, height - 0.05 * rust[..., 0]

def side(rng, w):
    x = np.arange(w) / w * 24
    f = np.abs((x % 1) - 0.5) * 2  # Flat ridges, sloping sides, flat grooves.
    rib = smooth(0.30, 0.62, f)[None, :].repeat(H, 0); y = np.linspace(0, 1, H)[:, None]
    frame = np.maximum(smooth(0.045, 0.035, y), smooth(0.950, 0.960, y)).repeat(w, 1)
    height = 0.25 + 0.5 * rib * (1 - frame) + 0.55 * frame
    c, height = worn(rng, H, w, height)
    return c * (0.72 + 0.28 * np.maximum(rib, frame))[..., None], height

def doors(rng, w):
    y, x = np.mgrid[0:H, 0:w].astype(np.float32); y /= H; x /= w
    height = np.full((H, w), 0.35, np.float32); shade = np.ones((H, w), np.float32)
    frame = (x < .05) | (x > .95) | (y < .05) | (y > .95); height[frame] = 0.75
    gap = (np.abs(x - .5) < .008) | (np.abs(x - .055) < .006) | (np.abs(x - .945) < .006); height[gap] = 0.1; shade[gap] = 0.45
    for k in range(1, 5): height += 0.12 * (np.abs(y - k / 5) < .035) * ~frame * ~gap
    for bar in (.17, .36, .64, .83):
        d = np.abs(x - bar) / .016; height = np.where(d < 1, 0.72 + 0.25 * np.sqrt(np.clip(1 - d * d, 0, 1)), height)
        for clamp in (.10, .36, .62, .90): height[(np.abs(x - bar) < .035) & (np.abs(y - clamp) < .013)] = 0.95
    for a, b in ((.17, .36), (.64, .83)): height[(x > a - .05) & (x < b) & (np.abs(y - .55) < .012)] = 0.98
    c, height = worn(rng, H, w, height, 0.6)
    # Plates with small print, no letters one could read.
    for px, py, ph in ((.56, .09, .10), (.56, .24, .05)):
        m = (x > px) & (x < px + .32) & (y > py) & (y < py + ph) & (np.floor(y * 70) % 2 == 0) & (np.sin(x * 260 + np.floor(y * 70) * 3) > -.2)
        shade[m] *= 0.55
    return c * shade[..., None], height

def plate(rng, w):
    y, x = np.mgrid[0:H, 0:w].astype(np.float32)
    height = np.full((H, w), 0.4, np.float32)
    seam = (np.minimum(y % 128, 128 - y % 128) < 2.5) | (np.minimum(x, w - 1 - x) < 3); height[seam] = 0.15
    for dy in (14, 114):
        d = np.hypot((y % 128) - dy, (x % 24) - 12) / 5.0; height = np.where(d < 1, 0.4 + 0.5 * np.sqrt(np.clip(1 - d * d, 0, 1)), height)
    c, height = worn(rng, H, w, height, 0.8)
    return c * (0.55 + 0.45 * ~seam)[..., None], height

def stone(rng, w):
    height = np.zeros((H, w), np.float32); crack = height.copy()
    for rows, gain in ((5, 1.0), (13, 0.42)):
        first, second, which = cells(rng, H, w, rows, max(2, rows // 2), 1.0, 0.5); tilt = rng.normal(0, 1, which.max() + 1)
        height += gain * (0.3 * tilt[which] - 0.8 * first); crack = np.maximum(crack, gain * np.clip(1 - (second - first) / 0.07, 0, 1))
    height += 0.5 * fbm(rng, H, w, 9, 6, gain=0.62); height = (height - height.min()) / np.ptp(height)
    grain = fbm(rng, H, w, 60, 3, gain=0.8); tone = fbm(rng, H, w, 3, 3)[..., None]
    c = (0.60 + 0.30 * (height - 0.5) + 0.10 * grain - 0.24 * crack)[..., None] * (np.array([1.0, 0.95, 0.86]) + tone * np.array([0.05, 0.02, -0.05]))
    return c, np.clip(0.75 * height + 0.1 * grain - 0.15 * crack + 0.15, 0, 1)

def main():
    out, header = sys.argv[1:3]; rng = np.random.default_rng(64)
    parts = [side(rng, 384), doors(rng, 256), plate(rng, 128), stone(rng, 256)]
    c = np.clip(np.concatenate([p[0] for p in parts], 1), 0, 1); h = np.clip(np.concatenate([p[1] for p in parts], 1), 0, 1)
    small = c.reshape(32, 16, 64, 16, 3).mean((1, 3)); q = (small * 31 + 0.5).astype(int)
    texels = (q[..., 0] << 11 | q[..., 1] << 6 | q[..., 2] << 1 | 1).ravel()
    with open(header, 'w') as f:
        f.write('#pragma once\n#include <array>\n#include <cstdint>\n\n// Corrugated steel, container doors, plate and stone, 64 by 32 texels of 5551 color.\n'
            '// Painted by tools/scenery_textures/harbor.py; no game assets.\nnamespace wr64::scenery_geometry {\n'
            'inline constexpr std::array<uint16_t, 2048> HarborTexels = {\n')
        for i in range(0, 2048, 16): f.write('    ' + ', '.join(f'0x{v:04X}' for v in texels[i:i + 16]) + ',\n')
        f.write('};\n}\n')
    Image.fromarray((c * 255).astype(np.uint8)).save(os.path.join(out, 'harbor.png'))
    if len(sys.argv) > 3:
        name = sys.argv[3]; os.makedirs(os.path.join(out, 'textures'), exist_ok=True)
        dds_dull(np.dstack([c, 0.5 + 0.5 * h]), os.path.join(out, 'textures', name + '.dds'))
        path = os.path.join(out, 'rt64.json'); data = json.load(open(path))
        data['textures'] = [t for t in data['textures'] if t['hashes']['rt64'] != name] + [{'hashes': {'rt64': name}, 'path': f'textures/{name}.dds'}]
        json.dump(data, open(path, 'w'), indent=1)

if __name__ == '__main__': main()
