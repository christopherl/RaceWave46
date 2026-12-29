//
// RT64
//
// Four small steps make the glow: bright places at a quarter of the size, the
// same again, then a blur along each axis.
struct GlowCB {
    float2 texel;  // Of the source.
    float2 limit;  // Part of the source that holds the picture.
    float gamma;
    uint step;
};
[[vk::push_constant]] ConstantBuffer<GlowCB> gConstants : register(b0);
Texture2D<float4> gInput : register(t1);
SamplerState gSampler : register(s2);

float3 at(float2 uv) {
    return gInput.SampleLevel(gSampler, clamp(uv, gConstants.texel * 0.5f, gConstants.limit - gConstants.texel * 0.5f), 0).rgb;
}

float3 bright(float3 color) {
    color = pow(max(color, 0.0f), gConstants.gamma);
    // White light glows, plain strong color (the display) hardly does.
    const float level = dot(color, float3(0.2f, 0.4f, 0.1f)) + 0.3f * min(color.r, min(color.g, color.b));
    const float over = saturate((level - 0.62f) / 0.38f);
    return color * over * over;
}

float4 PSMain(in float4 pos : SV_Position, in float2 uv : TEXCOORD0) : SV_TARGET {
    const float2 middle = uv * gConstants.limit, t = gConstants.texel;
    float3 sum = 0.0f;
    if (gConstants.step < 2) {
        const float2 corners[4] = { float2(-1, -1), float2(1, -1), float2(-1, 1), float2(1, 1) };
        for (uint i = 0; i < 4; ++i) {
            const float3 color = at(middle + corners[i] * t);
            sum += gConstants.step == 0 ? bright(color) : color;
        }
        return float4(sum * 0.25f, 1.0f);
    }
    const float2 along = gConstants.step == 2 ? float2(t.x, 0.0f) : float2(0.0f, t.y);
    float total = 0.0f;
    for (int i = -6; i <= 6; ++i) {
        // A narrow core inside a wide halo.
        const float weight = exp(-i * i / 14.0f) + 0.9f * exp(-i * i / 1.6f);
        sum += at(middle + along * i) * weight;
        total += weight;
    }
    return float4(sum / total, 1.0f);
}
