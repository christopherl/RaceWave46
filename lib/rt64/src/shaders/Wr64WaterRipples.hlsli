#ifndef WR64_WATER_RIPPLES_INCLUDED
#define WR64_WATER_RIPPLES_INCLUDED
// Wind ripples from Wr64RippleSpectrum: slope x, slope z, and half the mean
// squared slope. Trilinear filtering keeps all three correct averages.
Texture2D<float4> wr64RippleLarge : register(t77, space0);
Texture2D<float4> wr64RippleMedium : register(t78, space0);
Texture2D<float4> wr64RippleSmall : register(t79, space0);

// Patch size and rotation; must match Wr64RippleSpectrum::Layout. The turned,
// unrelated patches hide each other's repetition.
static const float2 wr64RippleLayout[3] = { float2(610.0f, 0.00f), float2(137.0f, 0.65f), float2(31.0f, 1.32f) };

// Half the mean squared slope of each whole patch (Layout::rms squared / 2).
static const float wr64RippleRoughness[3] = { 0.00151f, 0.00281f, 0.00245f };

// The mip level is chosen here. The shared sampler filters anisotropically,
// which at a flat viewing angle would take many times the samples; what the
// chosen level averages out returns as roughness instead.
void wr64AddRipples(Texture2D<float4> map, int index, float2 p, float footprint, inout float2 slope, inout float roughness) {
    const float2 layout = wr64RippleLayout[index];
    const float level = log2(max(footprint * 128.0f / layout.x, 1.0f));
    [branch] if (level > 5.5f) {
        roughness += wr64RippleRoughness[index];
        return;
    }
    float s, c;
    sincos(layout.y, s, c);
    const float2 local = float2(c * p.x + s * p.y, c * p.y - s * p.x);
    const float4 texel = map.SampleLevel(gLinearWrapWrapSampler, local / layout.x, level);
    slope += float2(c * texel.x - s * texel.y, s * texel.x + c * texel.y);
    roughness += max(texel.z - dot(texel.xy, texel.xy) * 0.5f, 0.0f);
}

// Slope in xy; in z the variance per axis of everything below pixel size.
float3 wr64WaterRipples(float2 p, float footprint, float wind) {
    float2 slope = 0;
    float roughness = 0;
    wr64AddRipples(wr64RippleLarge, 0, p, footprint, slope, roughness);
    wr64AddRipples(wr64RippleMedium, 1, p, footprint, slope, roughness);
    wr64AddRipples(wr64RippleSmall, 2, p, footprint, slope, roughness);
    // Broad calm and lively patches, as gusts leave on real water.
    const float gust = wind * (0.8f + 0.3f * sin(p.x * 0.0047f + 1.3f * sin(p.y * 0.0031f)) * sin(p.y * 0.0059f));
    return float3(slope * gust, roughness * gust * gust);
}
#endif
