#!/usr/bin/env python3
"""city.py OUT_DIR HEADER [HASH HASH]: paints the windows and far towers of a city at night.

An original picture, 64 by 32 texels in the game: two windows with light behind
them, a dark one, plain masonry, and on the right half a front of eight by eight
small windows. Arguments and output as in harbor.py; the second hash is that of the
game's own far towers, which take four by four of the small windows.
"""
import json, os, sys
import numpy as np
from PIL import Image
from paint import dds_dull, fbm, blur

H, W = 512, 1024
WARM, COOL = np.array([1.0, 0.72, 0.36]), np.array([0.72, 0.88, 1.0])

def grid(n):
    y, x = np.mgrid[0:n, 0:n].astype(np.float32)
    return (x + .5) / n, (y + .5) / n

def inside(x, y, a, b, c, d): return (x > a) & (x < b) & (y > c) & (y < d)

def window(rng, kind):
    x, y = grid(256); wall = np.array([0.13, 0.12, 0.19])
    c = np.tile(wall, (256, 256, 1)) * (1 + 0.12 * fbm(rng, 256, 256, 8, 4))[..., None]; h = np.full((256, 256), 0.35, np.float32)
    frame = inside(x, y, .05, .95, .05, .95); c[frame] = [0.20, 0.19, 0.26]; h[frame] = 0.75
    glass = inside(x, y, .11, .89, .11, .89)
    if kind == 'dark':
        sky = np.array([0.10, 0.10, 0.22]) + (1 - y)[..., None] * np.array([0.10, 0.09, 0.20]); gleam = np.clip(1 - np.abs(x + y * .6 - .85) * 7, 0, 1)[..., None]
        view = sky + 0.10 * gleam
    else:
        lamp = np.exp(-(((x - .5) / .42) ** 2 + ((y - .30) / .50) ** 2))
        view = (0.50 + 0.62 * lamp)[..., None] * np.array([1.0, 0.76, 0.42])
        view = view * (1 - 0.22 * (y > .66))[..., None]
        if kind == 'curtain':
            fold = 0.78 + 0.22 * np.sin(x * 95 + 2 * np.sin(y * 5)); side = (x < .30 + .05 * y) | (x > .70 - .05 * y)
            view = np.where(side[..., None], view * fold[..., None] * np.array([0.92, 0.66, 0.60]), view)
            shelf = inside(x, y, .40, .60, .58, .89); view[shelf] *= 0.42
        else:
            slat = (y < .52) & (np.sin(y * 150) > -.1); view[slat] *= 0.62
            person = (np.hypot((x - .62) / .06, (y - .62) / .075) < 1) | inside(x, y, .53, .71, .70, .89); view[person] *= 0.30
    c[glass] = view[glass]; h[glass] = 0.2
    bar = glass & ((np.abs(x - .5) < .022) | (np.abs(y - .36) < .018)); c[bar] = [0.17, 0.16, 0.22]; h[bar] = 0.7
    return c, h

def masonry(rng):
    h = 0.5 + 0.12 * fbm(rng, 256, 256, 20, 4); tone = 0.74 + 0.07 * fbm(rng, 256, 256, 5, 5)
    return np.repeat(tone[..., None], 3, 2), h

def front(rng):
    c = np.tile(np.array([0.055, 0.055, 0.115]), (H, H, 1)) * (1 + 0.15 * fbm(rng, H, H, 6, 4))[..., None]; h = np.full((H, H), 0.5, np.float32)
    x, y = grid(64); lit = rng.uniform(0, 1, (8, 8)) < 0.46
    for k in range(8):
        if rng.uniform() < 0.3: lit[k, rng.integers(0, 4):rng.integers(4, 9)] = True  # An office where they work late.
    for r in range(8):
        for q in range(8):
            pane = inside(x, y, .16, .84, .18, .80); tile = c[r * 64:r * 64 + 64, q * 64:q * 64 + 64]
            if lit[r, q]:
                tint = WARM if rng.uniform() < .68 else COOL; bright = rng.uniform(.55, 1.08)
                tile[pane] = (bright * (0.80 + 0.25 * (1 - y))[..., None] * tint)[pane]
                if rng.uniform() < .4: tile[pane & (y < rng.uniform(.3, .6))] *= 0.6
            else: tile[pane] = np.array([0.075, 0.075, 0.16]) * rng.uniform(.8, 1.4)
            tile[pane & (np.abs(x - .5) < .03)] *= 0.4
            h[r * 64:r * 64 + 64, q * 64:q * 64 + 64][pane] = 0.35
    return c, h

def main():
    out, header = sys.argv[1:3]; rng = np.random.default_rng(1996)
    A, B, D, M, F = window(rng, 'curtain'), window(rng, 'blind'), window(rng, 'dark'), masonry(rng), front(rng)
    join = lambda i: np.concatenate([np.concatenate([A[i], B[i]], 0), np.concatenate([D[i], M[i]], 0), F[i]], 1)
    c = np.clip(join(0), 0, 1); h = np.clip(join(1), 0, 1)
    small = c.reshape(32, 16, 64, 16, 3).mean((1, 3)); q = (small * 31 + 0.5).astype(int)
    texels = (q[..., 0] << 11 | q[..., 1] << 6 | q[..., 2] << 1 | 1).ravel()
    with open(header, 'w') as f:
        f.write('#pragma once\n#include <array>\n#include <cstdint>\n\n// Windows, masonry and the front of a far tower, 64 by 32 texels of 5551 color.\n'
            '// Painted by tools/scenery_textures/city.py; no game assets.\nnamespace wr64::scenery_geometry {\n'
            'inline constexpr std::array<uint16_t, 2048> CityTexels = {\n')
        for i in range(0, 2048, 16): f.write('    ' + ', '.join(f'0x{v:04X}' for v in texels[i:i + 16]) + ',\n')
        f.write('};\n}\n')
    Image.fromarray((c * 255).astype(np.uint8)).save(os.path.join(out, 'city.png'))
    if len(sys.argv) > 3:
        os.makedirs(os.path.join(out, 'textures'), exist_ok=True)
        whole = np.dstack([c, 0.5 + 0.5 * h]); part = whole[256:512, 512:768].repeat(2, 0).repeat(2, 1)
        path = os.path.join(out, 'rt64.json'); data = json.load(open(path))
        for name, picture in zip(sys.argv[3:5], (whole, part)):
            dds_dull(picture, os.path.join(out, 'textures', name + '.dds'))
            data['textures'] = [t for t in data['textures'] if t['hashes']['rt64'] != name] + [{'hashes': {'rt64': name}, 'path': f'textures/{name}.dds'}]
        json.dump(data, open(path, 'w'), indent=1)

if __name__ == '__main__': main()
