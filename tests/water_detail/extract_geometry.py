"""Turn the production geometry shader into C++ so its real body can be run."""
from pathlib import Path
import re
import sys

shaders, output = map(Path, sys.argv[1:3])
detail = (shaders / "Wr64WaterDetail.hlsli").read_text()
curve = (shaders / "Wr64WaterCurve.hlsli").read_text()
geometry = (shaders / "Wr64WaterCurveGS.hlsl").read_text()

# Only the constants of the detail header are needed here.
defines = "\n".join(re.findall(r"^#define WR64_WATER_(?:SLOPE|GLARE)\w* .*$", detail, re.M))
assert defines.count("#define") == 3
curve = curve.replace('#include "Wr64WaterDetail.hlsli"', defines)
body = geometry[geometry.index("struct Wr64WaterVertexData"):]
for name in ("SV_POSITION", "TEXCOORD0", "COLOR0", "COLOR1", "TEXCOORD1", "TEXCOORD2"):
    body, count = re.subn(r" : " + name + ";", ";", body)
    assert count == 1, name
for old, new in (("nointerpolation ", ""), ("[maxvertexcount(24)]\n", ""),
                 ("triangle Wr64WaterVertexData v[3]", "Wr64WaterVertexData v[3]"),
                 ("inout TriangleStream<Wr64WaterVertexData> stream", "TriangleStream &stream")):
    assert body.count(old) == 1, old
    body = body.replace(old, new)
body = body.replace("\n#define WR64_WATER_CURVE_STEPS",
                    "\nstruct TriangleStream { std::vector<std::vector<Wr64WaterVertexData>> strips{1};\n"
                    "    void Append(const Wr64WaterVertexData &v) { strips.back().push_back(v); }\n"
                    "    void RestartStrip() { strips.emplace_back(); } };\n#define WR64_WATER_CURVE_STEPS")
text = (curve + "\n" + body).replace("out bool ", "bool &").replace("out float2 ", "float2 &")
text = re.sub(r"^(bool|float|float2|void) (\w+\()", r"static \1 \2", text, flags=re.M)
# hlslpp has its own overloads; the shader only uses these on scalars.
text = re.sub(r"\b(saturate|clamp|rsqrt|max|abs)\(", r"scalar_\1(", text)
text, count = re.subn(r"(v\[i\]\.surfaceNormalCrest\.w) > ", r"float(\1) > ", text)
assert count == 1
output.write_text(text)
