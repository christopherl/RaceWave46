#!/usr/bin/env python3
"""Repaints the suits, skin and helmets of the riders at 16x the native size.

riders.py PACK_DIR OUT_DIR [HASH...]

The bundled HD picture of each texture stays the template. What it only hints
at - folds, padded panels, seams, straps, muscles - becomes a height that the
renderer lights; see Wr64GlossPS.hlsl. Colors, logos and shapes stay.
"""
import json, os, sys, zlib
from multiprocessing import Pool
import numpy as np
from PIL import Image
from paint import load, blur as fine_blur, enlarge, crispen, fbm, noise, lum, dds, pad

MATERIALS = {
 'skin': '28aa6d297ebe6925 08b22c87b7db402a c6a47a096c7a82ae 8c8e88d16c2ca1c8 8e8a3b5586687acd a8b412b477ae6a6c a6422b7468d42ccc 3dd34cc3eef4698f 10225b36a26a165e',
 'cloth': '3165b7b0a1484087 24a6b867272bd882 07607e8b8fe11565 077819469715f6b2 33067fdd3487aac4 c6eaae59b6df829a f17b4d4b2b1ce10d a5b9756c6611b7d4 8e19641640967b92 82ac62d48c170dbf 8c6a017d105f9d95 4c8caf37f6ac3eef c03e69e9ce01a33e ed1713efef17564d 698a93332d460fb3 e4f26081e5166ef7 fe8fbd9df1378321 d17ede9b2cca1865 2ceb6da51829f5af 069c72f8b0e8f408 a43dd81d93df0a95 8172129a01ce664b 1d9386ac3e4ffac6 4d00efd8f3903a89 f93a214f1e27073a 76ef6ccee66e5458 5b23c915984289d6 ddb663ebeed85c8e bd0f5153c4bd4661 45a92a395395c3ee 98df593dac258c15 506d0ba1e85f7774 09ecef0eb77240af a5e518566a61d203 4525b5b2347f0430 cf37fb1b757bfb76 95a82114c6745605 6374f149e489c7f8 e9191d616338f09d d7b3703aca85b1f4 9789b1c1b83ca528 82275a820e864096 ca2d410640834a73 a28682d59f28315c 0ad3a7d75980be4c 4bf266a917cff3fd bc91b430b60e2341 906e9675e26e7908 f5024f324722abce aae26184bed85cbf fb8c30dac5e6270f 78aa5c6b96117d50 1577cb3c0364b1a5 8272705bd0cea19f af081dfd32a43b4a 5dfdcbed4a6bbed2 d043c8fba91a5e1f',
 'hard': '2d760b6dca5b795e 4b64382edd573e4c bcac3a8e14457df1 de7156a27aa0808b cde6003cbfeb96f3 2f66c39d005e3a52 0594ea40ee3ea7d2 1da20d435d09da5f 751d9a2158f8f16b becbc5959e449431 07f3d2391ecc91ed a440803dfbd878a4 db3601567f7f3ee2 f686e7daa6c54b87 56a74da366d330e6 32280ea7087a3516 2016a5e7f37854cf 918298e8ceeced71 35d785cd568375fe 615618d5f5111081 1ab28e17a83b3e8b a5dcd244826b15d8 06cde7e2f2e61e91 65b2fa99ee9a733d 8597eab0c6802dd5 38de90f7899333df',
 'cloth_limb': 'e7c1090e34e8e870 7472ca4bd784585a dacd000ad738a957 3330db07835772ac 26be8f8bece142ed 679e150deac9ab8b 97bc9ef140a123aa bf1c15c6db998c6a 8d7ecb51ae0e1a8a 7cf20dcdb0b5afbb 1eb3daee6ecb4efb fd52adf1ced41ed8 bd49b759f9e61b72 557a0041da19b5a2 f92d7497372ca165 4236f3696a087850 9f4962feb9513154 377b0e582f1cda9a 4d501ce90ed4d0b0 b4bc04035f45fffa 834cb40d4bd1ce33',
}
# Alphas no other texture has in its two smallest levels. See Wr64Relief.hlsli.
MARKS = {'cloth': 174, 'cloth_limb': 174, 'skin': 166, 'hard': 158}

def blur(a, sigma, wrap):
    """Wide ones work on a small copy."""
    step = 8 if sigma >= 20 else 4 if sigma >= 8 else 2 if sigma >= 3 else 1
    if step == 1 or a.ndim > 2 or min(a.shape) < 8 * step: return fine_blur(a, sigma, wrap)
    h, w = a.shape
    small = fine_blur(a.reshape(h // step, step, w // step, step).mean((1, 3)), sigma / step, wrap)
    return np.asarray(Image.fromarray(small).resize((w, h), Image.BICUBIC))

def regions(a):
    """Pieces of one color, as an index per texel. Light and shade do not count."""
    c = blur(a, 1.0, (False, False)); total = c.sum(-1, keepdims=True)
    rich = np.clip((c.max(-1, keepdims=True) - c.min(-1, keepdims=True)) / (c.max(-1, keepdims=True) + 0.05) * 1.6, 0, 1)
    f = np.concatenate([c / (total + 0.05) * rich, lum(c)[..., None] * (1 - rich) * 0.7], -1).reshape(-1, 4)
    centers = f[:1]
    for _ in range(5):
        d = ((f[:, None] - centers[None]) ** 2).sum(-1).min(1)
        if d.max() < 0.085: break
        centers = np.concatenate([centers, f[d.argmax()][None]])
    for _ in range(8):
        near = ((f[:, None] - centers[None]) ** 2).sum(-1).argmin(1)
        centers = np.stack([f[near == i].mean(0) if (near == i).any() else centers[i] for i in range(len(centers))])
    return near.reshape(a.shape[:2])

def joined(index, sharp):
    """Pieces that mostly fade into each other are one, only lit differently."""
    index = index.copy()
    while True:
        best = None
        for i in np.unique(index):
            for k in np.unique(index[index > i]):
                a, b = index == i, index == k
                border = np.zeros(index.shape, bool)
                border[:, 1:] |= (a[:, 1:] & b[:, :-1]) | (b[:, 1:] & a[:, :-1])
                border[1:] |= (a[1:] & b[:-1]) | (b[1:] & a[:-1])
                if border.sum() < 8: continue
                hard = sharp[border].mean()
                if hard < 0.6 and (best is None or hard < best[0]): best = (hard, i, k)
        if best is None: return index
        index[index == best[2]] = best[1]

def inside(index, sharp, most, wrap):
    """Texels to the nearest border between pieces, up to most."""
    p = pad(index, 1, wrap); c = p[1:-1, 1:-1]
    edge = (p[1:-1, 2:] != c) | (p[1:-1, :-2] != c) | (p[2:, 1:-1] != c) | (p[:-2, 1:-1] != c)
    edge &= sharp  # Soft changes are shading.
    d = np.where(edge, 0.0, float(most)).astype(np.float32)
    for _ in range(most):
        q = pad(d, 1, wrap)
        straight = np.minimum(np.minimum(q[1:-1, 2:], q[1:-1, :-2]), np.minimum(q[2:, 1:-1], q[:-2, 1:-1])) + 1
        slant = np.minimum(np.minimum(q[2:, 2:], q[:-2, :-2]), np.minimum(q[2:, :-2], q[:-2, 2:])) + 1.414
        d = np.minimum(d, np.minimum(straight, slant))
    return d

def within(value, index, sigma, wrap):
    """Blur that does not reach into other pieces."""
    out = np.zeros_like(value)
    for i in np.unique(index):
        m = (index == i).astype(np.float32)
        out += m * blur(value * m, sigma, wrap) / np.maximum(blur(m, sigma, wrap), 1e-3)
    return out

def paint(kind, a, rng):
    # Few of these repeat; treating edges as edges keeps their seams quiet.
    wrap = (False, False)
    source = a[..., :3]
    grain = 2.4 if kind == 'skin' else 0.7
    base = crispen(enlarge(blur(source, grain, wrap), wrap), wrap, 10)
    h, w = base.shape[:2]; l = lum(base)
    index = np.kron(regions(source), np.ones((4, 4), int)); index = blur_index(index, wrap)
    p = pad(fine_blur(base, 1.5, wrap), 2, wrap)
    step = np.abs(p[2:-2, 4:] - p[2:-2, :-4]).sum(-1) + np.abs(p[4:, 2:-2] - p[:-4, 2:-2]).sum(-1)
    sharp = step > 0.30
    index = joined(index, sharp)
    light = within(l, index, 3.0, wrap) - within(l, index, 34.0, wrap)
    dark = 0.10 + within(l, index, 34.0, wrap)
    folds = np.tanh(light / dark * 3.2)  # What the painter shaded.
    d = inside(index, sharp, 26, wrap)
    calm = np.clip((blur(d, 10, wrap) - 5) / 6, 0, 1)  # Logos and laces are no panels.
    if kind == 'skin':
        broad = within(l, index, 9.0, wrap) - within(l, index, 60.0, wrap)
        muscle = np.tanh(broad / dark * 2.4)
        pores = fbm(rng, h, w, 70, 2)
        height = 0.5 + 0.34 * muscle + 0.05 * folds + 0.030 * pores
        tone = 1 + 0.10 * muscle + 0.05 * fbm(rng, h, w, 3, 3) + 0.03 * pores
        blood = 0.04 * fbm(rng, h, w, 4, 2)
        color = base * tone[..., None] * np.stack([1 + blood, 1 - blood * 0.5, 1 - blood], -1)
    elif kind == 'hard':
        height = 0.55 - 0.10 * calm * np.exp(-d / 5) + 0.03 * folds
        color = base
    else:
        y, x = np.mgrid[0:h, 0:w].astype(np.float32)
        # Creases of a tight suit run around the limb and gather at its joints.
        bend = 26 * noise(rng, h, w, 3, 3) + 9 * noise(rng, h, w, 9, 7)
        across = (y + bend) / h * (13 if kind == 'cloth_limb' else 8) + 0.9 * noise(rng, h, w, 2, 5)
        crease = 1 - np.abs(np.sin(across * np.pi)) ** 0.7
        gather = np.clip(0.25 + 1.1 * noise(rng, h, w, 3, 4), 0, 1)
        if kind == 'cloth_limb': gather = np.maximum(gather, np.clip(1 - np.minimum(y, h - y) / (0.26 * h), 0, 1) * 0.8)
        crease = blur((crease * gather).astype(np.float32), 1.6, wrap)
        puff = 1 - calm * np.exp(-d / 9)
        seam = calm * np.exp(-(d / 2.0) ** 2)
        # Stitches follow the seams at a small distance.
        q = pad(blur(d, 2.0, wrap), 1, wrap)
        gx, gy = (q[1:-1, 2:] - q[1:-1, :-2]), (q[2:, 1:-1] - q[:-2, 1:-1]); size = np.sqrt(gx * gx + gy * gy) + 1e-3
        along = (x * -gy + y * gx) / size
        stitch = calm * np.exp(-((d - 7.5) / 1.3) ** 2) * (np.sin(along * 2 * np.pi / 11) > -0.25)
        knit = np.sin((x + y) * np.pi / 2.5) * np.sin((x - y) * np.pi / 2.5)
        height = 0.40 + 0.17 * folds + 0.18 * puff - 0.16 * crease + 0.05 * blur(stitch.astype(np.float32), 0.7, wrap) - 0.10 * seam + 0.012 * knit + 0.05 * fbm(rng, h, w, 3, 2)
        hollow = np.clip(blur(height.astype(np.float32), 9, wrap) - height, 0, 1)
        tone = (1 - 1.5 * hollow) * (1 - 0.25 * seam) * (1 + 0.035 * knit + 0.05 * fbm(rng, h, w, 4, 4)) * (0.90 + 0.10 * puff)
        thread = lum(base)[..., None] * 0.35 + base * 0.55 + 0.12
        color = base * tone[..., None] + (thread - base) * (0.45 * stitch)[..., None]
        # Worn neoprene is a little less pure than plastic.
        color = color * 0.90 + lum(color)[..., None] * 0.10
    alpha = 0.5 + 0.5 * np.clip(height, 0, 1)
    return np.concatenate([np.clip(color, 0, 1), alpha[..., None]], -1).astype(np.float32)

def blur_index(index, wrap):
    """Rounds the stairs of enlarged borders."""
    votes = np.stack([blur((index == i).astype(np.float32), 3.0, wrap) for i in range(index.max() + 1)])
    return votes.argmax(0)

def write(image, path, mark):
    a = image; levels = []; rng = np.random.default_rng(7)
    while True:
        b = np.clip(a, 0, 1) * 255; size = max(a.shape[:2]); grain = 0.5
        if size <= 2: b[..., 3] = mark
        elif size > 64: grain = np.dstack([np.full(a.shape[:2] + (3,), 0.5), rng.uniform(0, 1, a.shape[:2])])
        levels.append(np.floor(np.minimum(b + grain, 255)).astype(np.uint8).tobytes())
        if size == 1: break
        if a.shape[0] > 1: a = (a[0::2] + a[1::2]) / 2
        if a.shape[1] > 1: a = (a[:, 0::2] + a[:, 1::2]) / 2
    dds(image, path, levels)

def work(job):
    kind, name, source, out = job
    a = load(source)
    if not (a[..., 3] > 0.5).all(): return None  # Cutouts keep their alpha.
    write(paint(kind, a, np.random.default_rng(zlib.crc32(name.encode()))), os.path.join(out, 'textures', name + '.dds'), MARKS[kind])
    return name

def main():
    pack, out, only = sys.argv[1], sys.argv[2], set(sys.argv[3:])
    data = json.load(open(os.path.join(pack, 'rt64.json')))
    where = {t['hashes']['rt64']: t['path'] for t in data['textures']}
    jobs = [(k, n, os.path.join(pack, where[n]), out) for k, v in MATERIALS.items() for n in v.split() if not only or n in only]
    os.makedirs(os.path.join(out, 'textures'), exist_ok=True)
    with Pool(min(10, os.cpu_count() or 1)) as pool: done = [n for n in pool.map(work, jobs, 4) if n]
    json.dump({'configuration': data['configuration'], 'textures': [{'hashes': {'rt64': n}, 'path': f'textures/{n}.dds'} for n in done]},
        open(os.path.join(out, 'rt64.json'), 'w'), indent=1)
    print(len(done), 'of', len(jobs), 'textures')

if __name__ == '__main__': main()
