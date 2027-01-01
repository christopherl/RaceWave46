#!/usr/bin/env python3
"""basalt.py OUT_DIR HEADER [HASH]: paints the cold lava of the volcanic crater.

An original picture that repeats, 64 by 32 texels in the game: tongues of
lava that froze in folds like coiled rope, one over the other. Arguments and output
as in harbor.py. The height in alpha gives it relief and a wet gloss.
"""
import json, os, sys
import numpy as np
from PIL import Image
from paint import dds_relief, fbm, blur, cells, relief

H, W, WRAP = 1024, 2048, (True, True)

def ropes(phase):
    """Round ridges with narrow grooves."""
    d = np.abs((phase % 1) - 0.5) * 2
    return np.sqrt(np.clip(1 - d * d, 0, 1))

def paint(rng):
    y, x = np.mgrid[0:H, 0:W].astype(np.float32); y /= H; x /= H  # Two wide, one high.
    broad = fbm(rng, H, W, 2, 4, gain=0.45); side = fbm(rng, H, W, 2, 4, gain=0.45)
    fine = fbm(rng, H, W, 12, 5, gain=0.6)
    # Tongues that flowed over each other: each ends in a steep, round edge.
    level = np.zeros((H, W), np.float32); edge = level.copy(); order = level.copy()
    for k, (rows, warp) in enumerate(((3, 0.75), (5, 0.55))):
        t = y * rows + broad * warp * rows * 0.62 + 0.10 * fine + 0.4 * k
        f = t % 1; level += (0.62, 0.34)[k] * np.sqrt(np.clip(f, 0, 1)) * (1 - np.clip((f - 0.93) / 0.07, 0, 1) ** 2)
        edge = np.maximum(edge, (1.0, 0.7)[k] * np.clip(1 - np.minimum(f, 1 - f) / 0.045, 0, 1))
    # Ropes lie across the flow and are dragged into bows by it.
    bow = side * 3.2 + broad * 2.4
    ropy = ropes(y * 17 + bow * 2.6 + 0.55 * fine); thin = ropes(y * 46 + bow * 7.0 + 1.3 * fine)
    calm = np.clip(0.50 + 1.7 * fbm(rng, H, W, 3, 3), 0.12, 1.0)
    height = level + (0.42 * ropy + 0.13 * thin) * calm + 0.20 * fbm(rng, H, W, 7, 6, gain=0.62)
    # Where it broke, only here and there.
    a, b, _ = cells(rng, H, W, 6, 11, 1.0, 0.75)
    split = np.clip(1 - (b - a) / 0.035, 0, 1) * np.clip(3.0 * fbm(rng, H, W, 4, 3) - 0.15, 0, 1)
    grain = fbm(rng, H, W, 70, 4, gain=0.85); pit = np.clip(fbm(rng, H, W, 48, 4, gain=0.8) * 4.0 - 1.5, 0, 1)
    height = blur(height, 1.2, WRAP) + 0.07 * grain - 0.12 * pit - 0.45 * split
    low, high = np.quantile(height, (0.004, 0.996)); height = np.clip((height - low) / (high - low), 0, 1)
    light = relief(blur(height, 1.2, WRAP), WRAP, 26.0)
    hollow = np.clip((blur(height, 14, WRAP) - height) * 2.6, 0, 1)
    tone = (0.27 + 0.30 * (height - 0.45) + 0.13 * light + 0.04 * grain) * (1 - 0.70 * hollow) * (1 - 0.7 * split) * (1 - 0.45 * edge)
    # Glassy and cool on the ropes, a breath of rust in the hollows.
    rust = np.clip(fbm(rng, H, W, 4, 5) * 2.2 - 0.5, 0, 1)[..., None] * 0.8
    color = tone[..., None] * (np.array([0.93, 0.97, 1.05]) * (1 - rust) + np.array([1.12, 0.95, 0.84]) * rust)
    return np.clip(color * 1.45, 0.012, 1), height

def main():
    out, header = sys.argv[1:3]
    c, h = paint(np.random.default_rng(1996))
    small = c.reshape(32, H // 32, 64, W // 64, 3).mean((1, 3)); q = (np.clip(small, 0, 1) * 31 + 0.5).astype(int)
    texels = (q[..., 0] << 11 | q[..., 1] << 6 | q[..., 2] << 1 | 1).ravel()
    with open(header, 'w') as f:
        f.write('#pragma once\n#include <array>\n#include <cstdint>\n\n// Cold lava that repeats, 64 by 32 texels of 5551 color.\n'
            '// Painted by tools/scenery_textures/basalt.py; no game assets.\nnamespace wr64::crater {\n'
            'inline constexpr std::array<uint16_t, 2048> BasaltTexels = {\n')
        for i in range(0, 2048, 16): f.write('    ' + ', '.join(f'0x{v:04X}' for v in texels[i:i + 16]) + ',\n')
        f.write('};\n}\n')
    Image.fromarray((c * 255).astype(np.uint8)).save(os.path.join(out, 'basalt.png'))
    if len(sys.argv) > 3:
        name = sys.argv[3]; os.makedirs(os.path.join(out, 'textures'), exist_ok=True)
        dds_relief(np.dstack([c, 0.6 + 0.4 * h]), os.path.join(out, 'textures', name + '.dds'), 0.7321)
        path = os.path.join(out, 'rt64.json'); data = json.load(open(path))
        data['textures'] = [t for t in data['textures'] if t['hashes']['rt64'] != name] + [{'hashes': {'rt64': name}, 'path': f'textures/{name}.dds'}]
        json.dump(data, open(path, 'w'), indent=1)

if __name__ == '__main__': main()
