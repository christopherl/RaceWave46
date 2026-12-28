#pragma once

// Edge smoothing for the final image, following the FXAA 3.11 quality approach:
// find the local edge, walk along it to both ends and shift the sample position
// across the edge according to the distance to the nearest end.

static const float Wr64FxaaThreshold = 0.10f;
static const float Wr64FxaaThresholdMin = 0.03f;
static const float Wr64FxaaSubpixel = 0.5f;
static const int Wr64FxaaSteps = 8;
static const float Wr64FxaaStepSize[Wr64FxaaSteps] = { 1.0f, 1.5f, 2.0f, 2.0f, 2.0f, 2.0f, 4.0f, 8.0f };

float wr64FxaaLuma(float2 uv) {
    const float2 HalfPixel = 0.5f / gConstants.textureResolution;
    const float2 LowerRight = gConstants.videoResolution / gConstants.textureResolution;
    return dot(gInput.SampleLevel(gSampler, clamp(uv, HalfPixel, LowerRight - HalfPixel), 0).rgb, float3(0.299f, 0.587f, 0.114f));
}

float4 wr64Fxaa(float2 uv) {
    const float2 texel = 1.0f / gConstants.textureResolution;

    // Analyze the source pixel, then move this output pixel's own position.
    const float2 center = (floor(uv * gConstants.textureResolution) + 0.5f) * texel;
    const float M = wr64FxaaLuma(center);
    const float N = wr64FxaaLuma(center + float2(0.0f, -texel.y));
    const float S = wr64FxaaLuma(center + float2(0.0f, texel.y));
    const float W = wr64FxaaLuma(center + float2(-texel.x, 0.0f));
    const float E = wr64FxaaLuma(center + float2(texel.x, 0.0f));
    const float highest = max(M, max(max(N, S), max(W, E)));
    const float lowest = min(M, min(min(N, S), min(W, E)));
    const float range = highest - lowest;
    if (range < max(Wr64FxaaThresholdMin, highest * Wr64FxaaThreshold)) {
        return SampleInput(uv);
    }

    const float NW = wr64FxaaLuma(center + float2(-texel.x, -texel.y));
    const float NE = wr64FxaaLuma(center + float2(texel.x, -texel.y));
    const float SW = wr64FxaaLuma(center + float2(-texel.x, texel.y));
    const float SE = wr64FxaaLuma(center + float2(texel.x, texel.y));
    const float edgeHorizontal = abs(NW + SW - 2.0f * W) + 2.0f * abs(N + S - 2.0f * M) + abs(NE + SE - 2.0f * E);
    const float edgeVertical = abs(NW + NE - 2.0f * N) + 2.0f * abs(W + E - 2.0f * M) + abs(SW + SE - 2.0f * S);
    const bool horizontal = edgeHorizontal >= edgeVertical;

    // Choose the steeper side of the edge.
    const float side1 = horizontal ? N : W;
    const float side2 = horizontal ? S : E;
    const float gradient1 = abs(side1 - M);
    const float gradient2 = abs(side2 - M);
    const bool first = gradient1 >= gradient2;
    const float gradientLimit = 0.25f * max(gradient1, gradient2);
    const float edgeLuma = 0.5f * ((first ? side1 : side2) + M);
    const float sideStep = (horizontal ? texel.y : texel.x) * (first ? -1.0f : 1.0f);
    const float2 across = horizontal ? float2(0.0f, sideStep) : float2(sideStep, 0.0f);
    const float2 along = horizontal ? float2(texel.x, 0.0f) : float2(0.0f, texel.y);

    // Walk along the edge until its luma changes on both ends.
    const float2 start = center + across * 0.5f;
    float distanceN = 0.0f, distanceP = 0.0f;
    float deltaN = 0.0f, deltaP = 0.0f;
    bool doneN = false, doneP = false;
    [loop]
    for (int i = 0; i < Wr64FxaaSteps && !(doneN && doneP); i++) {
        if (!doneN) {
            distanceN += Wr64FxaaStepSize[i];
            deltaN = wr64FxaaLuma(start - along * distanceN) - edgeLuma;
            doneN = abs(deltaN) >= gradientLimit;
        }
        if (!doneP) {
            distanceP += Wr64FxaaStepSize[i];
            deltaP = wr64FxaaLuma(start + along * distanceP) - edgeLuma;
            doneP = abs(deltaP) >= gradientLimit;
        }
    }

    const float nearest = min(distanceN, distanceP);
    const float nearestDelta = (distanceN < distanceP) ? deltaN : deltaP;
    const bool correctSide = (nearestDelta < 0.0f) != (M < edgeLuma);
    const float edgeOffset = correctSide ? max(0.5f - nearest / (distanceN + distanceP), 0.0f) : 0.0f;

    // Single pixel details have no edge to walk, so blend by local contrast.
    const float average = (2.0f * (N + S + W + E) + NW + NE + SW + SE) / 12.0f;
    const float contrast = smoothstep(0.0f, 1.0f, saturate(abs(average - M) / range));
    const float subpixelOffset = contrast * contrast * Wr64FxaaSubpixel;
    return SampleInput(uv + across * max(edgeOffset, subpixelOffset));
}
