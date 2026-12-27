"""Extract the native rider loader and prove the rider-detail hook is its only edit."""
from pathlib import Path
import sys
import tomllib

root, output, generated = map(Path, sys.argv[1:4])


def extract(file, name):
    text = (generated / 'RecompiledFuncsPoint0' / file).read_text()
    start = text.index('RECOMP_FUNC void ' + name + '(')
    return text[start:text.index('\n;}', start) + 3]


hooks = [h for h in tomllib.loads((root / 'config/us.rev1.toml').read_text())['patches']['hook']
         if 'wr64_rider_detail_' in h['text']]
assert [(h['func'], h['before_vram']) for h in hooks] == [('func_80095CE8', 0x80096018)]
loader = extract('funcs_6.c', 'func_80095CE8')
line = '    ' + hooks[0]['text'] + '\n'
# After the label, so both the empty and the normal path reach it.
assert loader.count('L_80096018:\n' + line + '    // 0x80096018:') == 1
output.write_text('\n'.join(['#include "recomp.h"\n#include "funcs.h"', loader,
    loader.replace(line, '').replace('void func_80095CE8(', 'void baseline_func_80095CE8('),
    extract('funcs_6.c', 'func_800967EC'), extract('funcs_10.c', 'Mio0_Decompress')]))
