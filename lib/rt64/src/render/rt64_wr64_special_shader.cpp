#include "xxHash/xxh3.h"
#include "rt64_wr64_special_shader.h"

#ifdef _WIN32
#include "rt64_shader_compiler.h"
#include "shaders/RenderParams.hlsli.rw.h"
#endif

namespace RT64 {
    std::unique_ptr<RenderShader> wr64SpecialPixelShader(RenderDevice *device, Wr64SpecialKind kind,
        const void *library, size_t librarySize, const ShaderDescription &desc, uint32_t variant) {
#ifndef _WIN32
        return nullptr;
#else
        const bool water = kind == Wr64SpecialKind::Water, depth = kind == Wr64SpecialKind::WorldDepth;
        std::string text(RenderParamsText, sizeof(RenderParamsText));
        text += "export RenderParams getRenderParams() {" + desc.toShader() + " return rp; }\n";
        text += "void Wr64Surface(float4, float2, float4, float4, float3, ";
        text += water ? "float4, bool, out float4, out float4);\n" : depth ? "bool);\n" : "bool, uint, out float4, out float4);\n";
        text += "[shader(\"pixel\")] void PSMain(float4 position : SV_POSITION, float2 uv : TEXCOORD0, float4 smoothColor : COLOR0,"
            " nointerpolation float4 flatColor : COLOR1, float3 worldPosition : TEXCOORD1, ";
        if (water) text += "float4 surfaceNormalCrest : TEXCOORD2, ";
        text += "uint frontFace : SV_IsFrontFace"; // A library does not take bool here.
        if (!water && !depth) text += ", uint primitiveId : SV_PrimitiveID";
        if (!depth) text += ", out float4 pixelColor : SV_TARGET0, out float4 pixelAlpha : SV_TARGET1";
        text += ") { Wr64Surface(position, uv, smoothColor, flatColor, worldPosition, ";
        text += water ? "surfaceNormalCrest, frontFace != 0, pixelColor, pixelAlpha); }" : depth ? "frontFace != 0); }" : "frontFace != 0, primitiveId, pixelColor, pixelAlpha); }";

        const auto stored = water ? Wr64ProgramStore::Kind::Water : depth ? Wr64ProgramStore::Kind::WorldDepth : Wr64ProgramStore::Kind::World;
        const uint64_t source = XXH3_64bits_withSeed(text.data(), text.size(), XXH3_64bits(library, librarySize));
        Wr64ProgramStore::Programs programs;
        if (wr64ProgramStore.find(stored, variant, desc, source, programs))
            return device->createShader(programs[1].data(), programs[1].size(), "PSMain", RenderShaderFormat::DXIL);

        // Both throw on errors; the caller keeps the general program then.
        const ShaderCompiler compiler;
        if (!compiler.dxcCompiler || !compiler.dxcUtils) return nullptr;
        const wchar_t *names[] = { L"Wr64Entry", L"Wr64Library" };
        IDxcBlob *parts[] = { nullptr, nullptr }, *linked = nullptr;
        std::unique_ptr<RenderShader> shader;
        const auto release = [&] { for (IDxcBlob *blob : { parts[0], parts[1], linked }) if (blob) blob->Release(); };
        try {
            compiler.dxcUtils->CreateBlobFromPinned(library, uint32_t(librarySize), DXC_CP_ACP, reinterpret_cast<IDxcBlobEncoding **>(&parts[1]));
            compiler.compile(text, L"PSMain", L"lib_6_3", RenderShaderFormat::DXIL, &parts[0]);
            if (parts[0] && parts[1]) compiler.link(L"PSMain", L"ps_6_3", parts, names, 2, &linked);
            if (linked) {
                shader = device->createShader(linked->GetBufferPointer(), linked->GetBufferSize(), "PSMain", RenderShaderFormat::DXIL);
                const auto *p = static_cast<const uint8_t *>(linked->GetBufferPointer());
                programs[1].assign(p, p + linked->GetBufferSize());
                wr64ProgramStore.add(stored, variant, desc, source, std::move(programs));
            }
        } catch (...) { release(); throw; }
        release();
        return shader;
#endif
    }
}
