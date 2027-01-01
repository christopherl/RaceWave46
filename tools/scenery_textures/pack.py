#!/usr/bin/env python3
"""pack.py DIR OUT.rtz: wraps painted textures as a mod for Settings > Mods."""
import json, os, sys, zipfile
src, out = sys.argv[1:3]
mod = {"id": "racewave_scenery_textures", "game_id": "waverace64", "version": "1.0.0", "minimum_recomp_version": "1.0.0",
    "display_name": "Wave Race Scenery Textures", "authors": ["RaceWave46 contributors"],
    "short_description": "Grass, sand, stone, wood and metal of the courses, repainted at 16x.",
    "description": "Painted over the bundled HD textures, which stay the template for color and shape. Place it above Wave Race HD Textures. Original designs by Nintendo; see the credits of the HD pack."}
with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED, compresslevel=6) as z:
    z.writestr('mod.json', json.dumps(mod, indent=2))
    for base, _, names in os.walk(src):
        for n in sorted(names):
            if n.endswith('.png'): continue  # Previews.
            p = os.path.join(base, n); z.write(p, os.path.relpath(p, src))
