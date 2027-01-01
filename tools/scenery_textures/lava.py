#!/usr/bin/env python3
"""lava.py OUT_DIR HEADER [HASH]: paints the running lava of the volcanic crater.

An original picture that repeats along the flow, 64 by 32 texels in the game: a
hot core with plates of cooling crust adrift on it, a dark rim where it froze,
and a soft glow on the rock beyond, which is clear. Arguments and output as in
harbor.py.
"""
import json, os, sys
import numpy as np
from PIL import Image
from paint import dds, fbm, blur, cells, relief

H, W, WRAP = 512, 1024, (True, True)

def ramp(t):
    """The color of heat, from crust to core."""
    at = [0, 0.22, 0.42, 0.62, 0.82, 1]
    stops = [(0.055, 0.035, 0.034), (0.22, 0.030, 0.012), (0.70, 0.095, 0.015), (0.98, 0.31, 0.035), (1.0, 0.62, 0.13), (1.0, 0.90, 0.52)]
    return np.stack([np.interp(t, at, [s[k] for s in stops]) for k in range(3)], -1)

def smooth(a, b, x):
    x = np.clip((x - a) / (b - a), 0, 1); return x * x * (3 - 2 * x)

def paint(rng):
    y = np.mgrid[0:H, 0:W][0].astype(np.float32) / H
    broad = fbm(rng, H, W, 2, 4, gain=0.5); fine = fbm(rng, H, W, 10, 5, gain=0.6)
    away = np.abs(y - 0.5) * 2  # Zero in the core, one at the edge.
    wild = away + (0.17 * broad + 0.07 * fine) * smooth(1.0, 0.72, away)
    # Streaks drawn out along the flow.
    streak = fbm(rng, H, W, 3, 5, sy=3.0, sx=0.7, gain=0.55)
    heat = 0.84 - 0.85 * np.clip(wild / 0.52, 0, 1) ** 1.7 + 0.75 * streak + 0.16 * fine
    # Plates: small and few in the core, close together toward the rim.
    a, b, _ = cells(rng, H, W, 7, 11, 1.0, 0.8)
    seam = np.clip((b - a) / 0.16, 0, 1)
    plate = smooth(0.10, 0.75, seam + 0.25 * fine) * smooth(0.02, 0.36, wild + 0.30 * broad)
    heat = heat * (1 - 0.80 * plate) + 0.10 * (1 - seam) * smooth(0.60, 0.40, wild)
    body = smooth(0.60, 0.50, wild)
    grain = fbm(rng, H, W, 40, 4, gain=0.8)
    light = relief(blur(plate + 0.35 * fine + 0.12 * grain, 1.0, WRAP), WRAP, 9.0)
    color = ramp(np.clip(heat * body, 0, 1))
    cold = np.clip(1 - heat * 2.4, 0, 1)[..., None]
    color = color * (1 + cold * (0.55 * light + 0.25 * grain)[..., None])
    # The rock beyond is lit, more the nearer it is.
    glow = smooth(0.50, 0.66, wild)[..., None]
    color = color * (1 - glow) + np.array([1.0, 0.24, 0.035]) * glow
    rim = 1 - smooth(0.54, 0.68, wild)
    halo = 0.46 * np.clip(1 - away, 0, 1) ** 1.25 / 0.40 ** 1.25 * smooth(1.0, 0.86, away)
    return np.clip(color, 0, 1), np.clip(np.maximum(rim, np.minimum(halo, 0.40)), 0, 1)

def main():
    out, header = sys.argv[1:3]
    c, alpha = paint(np.random.default_rng(1883))
    small = c.reshape(32, H // 32, 64, W // 64, 3).mean((1, 3)); q = (np.clip(small, 0, 1) * 31 + 0.5).astype(int)
    solid = (alpha.reshape(32, H // 32, 64, W // 64).mean((1, 3)) > 0.5).astype(int)
    texels = (q[..., 0] << 11 | q[..., 1] << 6 | q[..., 2] << 1 | solid).ravel()
    with open(header, 'w') as f:
        f.write('#pragma once\n#include <array>\n#include <cstdint>\n\n// Running lava that repeats along the flow, 64 by 32 texels of 5551 color.\n'
            '// Painted by tools/scenery_textures/lava.py; no game assets.\nnamespace wr64::crater {\n'
            'inline constexpr std::array<uint16_t, 2048> LavaTexels = {\n')
        for i in range(0, 2048, 16): f.write('    ' + ', '.join(f'0x{v:04X}' for v in texels[i:i + 16]) + ',\n')
        f.write('};\n}\n')
    picture = np.dstack([c, alpha]); os.makedirs(out, exist_ok=True)
    Image.fromarray((picture * 255).astype(np.uint8)).save(os.path.join(out, 'lava.png'))
    if len(sys.argv) > 3:
        name = sys.argv[3]; os.makedirs(os.path.join(out, 'textures'), exist_ok=True)
        dds(picture, os.path.join(out, 'textures', name + '.dds'))
        path = os.path.join(out, 'rt64.json'); data = json.load(open(path))
        data['textures'] = [t for t in data['textures'] if t['hashes']['rt64'] != name] + [{'hashes': {'rt64': name}, 'path': f'textures/{name}.dds'}]
        json.dump(data, open(path, 'w'), indent=1)

if __name__ == '__main__': main()
