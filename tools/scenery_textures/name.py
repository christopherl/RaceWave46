#!/usr/bin/env python3
"""name.py OUT_DIR HEADER FONT [HASH HASH]: writes the name of the volcanic
crater for the menus, white letters as the game has them, small for lists and
large for a title: texels of eight bits, light and alpha, and sixteen times that
for the pack. FONT is Adwaita Sans or another open sans serif; it is set bold
and narrow."""
import json, os, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFont
from paint import dds

UP, TEXT = 16, 'VOLCANIC CRATER'
# Name, width, height, and where the letters begin and end.
SIZES = [('CraterName', 96, 10, 0.7, 9.3), ('CraterTitle', 216, 18, 0.9, 16.9)]

def write(font, width, height, top, bottom):
    box = font.getbbox(TEXT); big = Image.new('L', (box[2] - box[0] + 8, box[3] - box[1] + 8), 0)
    ImageDraw.Draw(big).text((4 - box[0], 4 - box[1]), TEXT, 255, font=font)
    big = big.crop(big.getbbox()).resize((width * UP - 2 * UP, int((bottom - top) * UP)), Image.LANCZOS)
    page = Image.new('L', (width * UP, height * UP), 0); page.paste(big, (UP, int(top * UP)))
    return np.asarray(page, np.float32) / 255

def main():
    out, header, path = sys.argv[1:4]
    font = ImageFont.truetype(path, 400)
    try: font.set_variation_by_axes([{b'Weight': 700, b'Optical Size': 32}.get(a['name'], a['default']) for a in font.get_variation_axes()])
    except OSError: pass
    code = ('#pragma once\n#include <array>\n#include <cstdint>\n\n// The name of the volcanic crater, small and large: light and alpha, ten and eighteen high.\n'
        '// Written by tools/scenery_textures/name.py; no game assets.\nnamespace wr64::crater {\n')
    for k, (what, width, height, top, bottom) in enumerate(SIZES):
        alpha = write(font, width, height, top, bottom)
        small = alpha.reshape(height, UP, width, UP).mean((1, 3))
        texels = (0xF0 | (small * 15 + 0.5).astype(int)).ravel()
        code += f'inline constexpr uint32_t {what}Width = {width};\ninline constexpr std::array<uint8_t, {width * height}> {what} = {{\n'
        for i in range(0, len(texels), 24): code += '    ' + ','.join(f'0x{t:02X}' for t in texels[i:i + 24]) + ',\n'
        code += '};\n'
        Image.fromarray((alpha * 255).astype(np.uint8)).save(os.path.join(out, what + '.png'))
        if len(sys.argv) < 6: continue
        name = sys.argv[4 + k]; os.makedirs(os.path.join(out, 'textures'), exist_ok=True)
        levels, level = [], alpha
        while True:
            levels.append(np.dstack([np.full(level.shape + (3,), 255), level * 255 + 0.5]).astype(np.uint8).tobytes())
            if level.shape[0] % 2 or level.shape[1] % 2: break
            level = level.reshape(level.shape[0] // 2, 2, level.shape[1] // 2, 2).mean((1, 3))
        dds(np.dstack([np.ones(alpha.shape + (3,)), alpha]), os.path.join(out, 'textures', name + '.dds'), levels)
        path = os.path.join(out, 'rt64.json'); data = json.load(open(path))
        data['textures'] = [t for t in data['textures'] if t['hashes']['rt64'] != name] + [{'hashes': {'rt64': name}, 'path': f'textures/{name}.dds'}]
        json.dump(data, open(path, 'w'), indent=1)
    with open(header, 'w') as f: f.write(code + '}\n')

if __name__ == '__main__': main()
