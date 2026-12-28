#pragma once

// The boot logo is a small image the CPU writes straight into the framebuffer,
// so no texture replacement can reach it. Rebuild smooth contours from it: flat
// colored faces by weighted majority, the gray lettering by a cubic threshold.

float3 wr64LogoTexel(int2 position) {
    const int2 last = int2(gConstants.videoResolution) - 1;
    if (any(position < 0) || any(position > last)) return 0.0f;
    return gInput.Load(int3(position, 0)).rgb;
}

float4 wr64LogoCubic(float f) {
    // Mitchell-Netravali weights for the texels at -1, 0, 1 and 2.
    const float4 v = float4(1.0f + f, f, 1.0f - f, 2.0f - f);
    const float4 inner = (7.0f * v * v * v - 12.0f * v * v + 16.0f / 3.0f) / 6.0f;
    const float4 outer = (-7.0f / 3.0f * v * v * v + 12.0f * v * v - 20.0f * v + 32.0f / 3.0f) / 6.0f;
    return float4(outer.x, inner.y, inner.z, outer.w);
}

float3 wr64LogoSample(float2 position) {
    const int2 nearest = int2(floor(position));
    const float2 texelPosition = position - 0.5f;

    float3 colors[25];
    float weights[25];
    float3 highest = 0.0f, lowest = 1.0f;
    float saturation = 0.0f;
    int i;
    [unroll]
    for (i = 0; i < 25; i++) {
        const int2 texel = nearest + int2(i % 5, i / 5) - 2;
        const float2 delta = float2(texel) - texelPosition;
        const float3 color = wr64LogoTexel(texel);
        colors[i] = color;
        weights[i] = exp(-dot(delta, delta) / (2.0f * 0.8f * 0.8f));
        highest = max(highest, color);
        lowest = min(lowest, color);
        saturation = max(saturation, max(color.r, max(color.g, color.b)) - min(color.r, min(color.g, color.b)));
    }

    if (all(highest == lowest)) {
        return highest;
    }

    if (saturation < 24.0f / 255.0f) {
        const float peak = max(highest.r, max(highest.g, highest.b));
        const int2 base = int2(floor(texelPosition));
        const float2 fraction = texelPosition - float2(base);
        const float4 weightX = wr64LogoCubic(fraction.x);
        const float4 weightY = wr64LogoCubic(fraction.y);
        float luma = 0.0f;
        [unroll]
        for (i = 0; i < 16; i++) {
            luma += wr64LogoTexel(base + int2(i % 4, i / 4) - 1).g * weightX[i % 4] * weightY[i / 4];
        }
        // "NINTENDO" is mid gray and "64" white, both antialiased to black.
        const float level = (peak > 200.0f / 255.0f) ? peak : min(peak, 172.0f / 255.0f);
        return smoothstep(0.28f, 0.72f, luma / max(peak, 1.0f / 255.0f)) * level;
    }

    float bestWeight = -1.0f;
    float3 bestColor = 0.0f;
    [loop]
    for (i = 0; i < 25; i++) {
        float total = 0.0f;
        float3 sum = 0.0f;
        [unroll]
        for (int j = 0; j < 25; j++) {
            const float3 difference = abs(colors[j] - colors[i]);
            const float similarity = saturate(1.0f - max(difference.r, max(difference.g, difference.b)) * (255.0f / 60.0f));
            const float weight = weights[j] * similarity;
            total += weight;
            sum += colors[j] * weight;
        }
        if (total > bestWeight) {
            bestWeight = total;
            bestColor = sum / total;
        }
    }
    return bestColor;
}

float4 wr64BootLogo(float2 position) {
    // Four samples per output pixel antialias the rebuilt contours.
    const float2 dx = ddx(position) * 0.25f;
    const float2 dy = ddy(position) * 0.25f;
    const float3 color = (wr64LogoSample(position - dx - dy) + wr64LogoSample(position + dx - dy) +
        wr64LogoSample(position - dx + dy) + wr64LogoSample(position + dx + dy)) * 0.25f;
    return float4(pow(color, gConstants.gamma), 1.0f);
}
