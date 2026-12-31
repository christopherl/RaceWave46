// Shadow receiving for explicitly selected native static world surfaces.
// Native texture, fog, alpha/coverage, depth and blending stay in RasterPS.
#ifdef LIBRARY // Linked with the values of one material, see rt64_wr64_special_shader.h.
#define WR64_SURFACE
#else
#define DYNAMIC_RENDER_PARAMS
#endif
#define PSMain Wr64WorldBasePSMain
#include "RasterPS.hlsl"
#undef PSMain
#ifdef LIBRARY
RenderParams getRenderParams();
#endif

#include "Wr64WaterParams.hlsli"
ByteAddressBuffer wr64Positions : register(t27, space0);
ByteAddressBuffer wr64Indices : register(t35, space0);
#include "Wr64RasterShadow.hlsli"
#include "Wr64Relief.hlsli"
#include "Wr64Shoreline.hlsli"
#include "Wr64Ground.hlsli"

LIBRARY_EXPORT void Wr64Surface(float4 position, float2 uv, float4 smoothColor, float4 flatColor,
    float3 worldPosition, bool frontFace, uint primitiveId, out float4 pixelColor, out float4 pixelAlpha) {
    RenderParams rp = getRenderParams();
    const float2 ddxUV = ddx(uv), ddyUV = ddy(uv);
    const float3 ddxP = ddx(worldPosition), ddyP = ddy(worldPosition);
    if (!RasterPS(rp, position, uv, smoothColor, flatColor,
        frontFace, pixelColor, pixelAlpha)) discard;
    if (wr64ShadowMapLight.w != 1) return;
    // Lanterns and lit windows, see wr64_scenery_detail.cpp: they bring their own
    // light, so no shadow falls on them. The game writes neither combiner like this.
    if ((rp.ccL & 0xFFFFFF) == 0xEFFFFF || (rp.ccL & 0xFFFFFF) == 0x127FFE) return;

    // Apply visibility to the surface contribution, not atmospheric fog.
    // These are the native standard-fog and unforced opaque pass-through
    // blender paths. Other materials retain their original output until an
    // equivalent pre-blender attenuation has been established for them.
    OtherMode om = {rp.omL, rp.omH};
    const uint blenderInputs = om.blenderInputs();
    const bool nativeFog = om.cycleType() == G_CYC_2CYCLE && !om.forceBlend() &&
        Blender::usesStandardFogCycle(blenderInputs, 0) &&
        Blender::decodeInputP(blenderInputs, true) == Blender::PM_CC_OR_BLENDER;
    const bool nativeOpaque = om.cycleType() == G_CYC_1CYCLE && !om.forceBlend() &&
        Blender::decodeInputP(blenderInputs, false) == Blender::PM_CC_OR_BLENDER;
    const uint instanceIndex = instanceRenderIndices[gConstants.renderIndex].instanceIndex;
    if ((!nativeFog && !nativeOpaque) || renderBlenderApproximation(rp.flags) != 0 ||
        instanceRenderIndices[gConstants.renderIndex].highlightColor != 0 || FrParams.viewUbershaders) return;
    float3 fogContribution = 0;
    float clearAir = 1;
    if (nativeFog) {
        // RasterPS always uses interpolated alpha even for flat RGB shading.
        // Its optional alpha-dither block is disabled, so no extra perturbation
        // belongs here. Restrict the correction to finite native fog inputs.
        const float fogAmount = smoothColor.a;
        const float3 fogColor = instanceRDPParams[instanceIndex].fogColor.rgb;
        if (!isfinite(fogAmount) || fogAmount < 0 || fogAmount > 1 ||
            !all(isfinite(fogColor)) || any(fogColor < 0) || any(fogColor > 1)) return;
        if (fogAmount == 1 && wr64DebugView != 5) return;
        clearAir = 1 - fogAmount;
        fogContribution = fogAmount * fogColor * wr64StormTint(instanceRDPParams[instanceIndex].wr64Shade);
    }

    // Shore draws retain their original index range (the renderer excludes
    // vertex-test rewrites), so SV_PrimitiveID identifies the exact native face.
    // Derivatives after native discard/fog exits were not reliable normals.
    // Their tiny errors also flipped the bias side on light-tangent walls.
    const uint receiverFace = instanceRenderIndices[gConstants.renderIndex].faceIndicesStart + primitiveId * 3;
    const uint3 indices = wr64Indices.Load3(receiverFace * 4);
    const float3 a = asfloat(wr64Positions.Load3(indices.x * 16));
    const float3 b = asfloat(wr64Positions.Load3(indices.y * 16));
    const float3 c = asfloat(wr64Positions.Load3(indices.z * 16));
    if (!all(isfinite(a)) || !all(isfinite(b)) || !all(isfinite(c)) ||
        !all(isfinite(worldPosition))) return;
    precise float3 edge1 = b - a;
    precise float3 edge2 = c - a;
    float3 normal = cross(edge1, edge2);
    float lengthSquared = dot(normal, normal);
    if (!all(isfinite(normal)) || !isfinite(lengthSquared) || lengthSquared < 1e-12f) return;
    const float inverseNormalLength = rsqrt(lengthSquared);
    normal *= inverseNormalLength;
    // Bias toward the light, independent of camera side or triangle winding,
    // so an ordinary receiving face does not immediately hit itself.
    // At a tangent, rounding the presented vertices can change the sign and
    // place the origin inside a closed mesh. Keep the authored winding when
    // that sign is within coordinate precision relative to triangle altitude.
    // This stabilizes Southern Island's ramp lip without increasing ray bias.
    const float3 edge3 = edge2 - edge1;
    const float longestEdgeSquared = max(dot(edge1, edge1),
        max(dot(edge2, edge2), dot(edge3, edge3)));
    if (!isfinite(longestEdgeSquared) || longestEdgeSquared <= 0) return;
    const float3 extent = max(abs(a), max(abs(b), abs(c)));
    const float coordinateScale = max(1.0f, max(extent.x, max(extent.y, extent.z)));
    const float tangentTolerance = (8.0f * 1.1920928955078125e-7f) * coordinateScale *
        sqrt(longestEdgeSquared) * inverseNormalLength * length(wr64ShadowMapLight.xyz);
    if (!isfinite(tangentTolerance)) return;
    if (dot(normal, wr64ShadowMapLight.xyz) < -tangentTolerance) normal = -normal;
    // Put the perspective-interpolated receiver back on that same geometric
    // plane before applying the existing bias. This removes interpolation
    // drift at distant walls without increasing the gap from nearby casters.
    precise float planeDistance = dot(worldPosition - a, normal);
    precise float3 receiverPosition = worldPosition - planeDistance * normal;
    float shadowCoverage = wr64RasterShadowCoverage(receiverPosition, normal, false);
    if (wr64DebugView == 5) {
        pixelColor.rgb = 1 - shadowCoverage;
        pixelAlpha.a = 1;
        return;
    }
    const float transmission = 1 - clamp(wr64ShadowMapOptions.w, 0.0f, 0.55f) * saturate(shadowCoverage);
    if (transmission < 1) {
        pixelColor.rgb = transmission * pixelColor.rgb + (1 - transmission) * fogContribution;
    }
    [branch] if (wr64CourseSun.w > 0.0f) {
        // The scenery is painted, not lit. Add what the course's sun would do:
        // warm light on faces turned to it, cooler sky light on the others.
        // The visible side counts; soft steps keep the coarse faces together.
        const float3 seen = dot(normal, wr64Camera.xyz - worldPosition) < 0.0f ? -normal : normal;
        const float turned = smoothstep(-0.55f, 0.95f, dot(seen, wr64ShadowMapLight.xyz));
        const float lit = turned * (1.0f - 0.8f * saturate(shadowCoverage));
        const float open = 0.94f + 0.06f * seen.y;
        const float3 tint = lerp(wr64CourseShade.rgb, wr64CourseSun.rgb, lit) * open;
        const float3 surface = max(pixelColor.rgb - fogContribution, 0.0f);
        pixelColor.rgb = saturate(fogContribution + surface * lerp(1.0f, tint, wr64CourseSun.w));
    }
    [branch] if (wr64CourseShade.w > 0.0f) {
        float2 slope;
        float metal;
        uint kind;
        const uint tileIndex = instanceRenderIndices[gConstants.renderIndex].rdpTileIndex;
        const bool raised = wr64ReliefSlope(rp, tileIndex, uv, ddxUV, ddyUV, slope, metal, kind);
        [branch] if (kind == WR64_RELIEF_IS_DULL || kind == WR64_RELIEF_IS_GROUND) {
            const float detail = lerp(1.0f, wr64CloseDetail(tileIndex, uv, ddxUV, ddyUV, receiverPosition, normal, ddxP, ddyP), min(wr64CourseShade.w, 1.5f));
            pixelColor.rgb = saturate(fogContribution + max(pixelColor.rgb - fogContribution, 0.0f) * detail);
        }
        [branch] if (kind == WR64_RELIEF_IS_GROUND) {
            const float2 loose = wr64GroundKind(tileIndex, uv);
            [branch] if (loose.x + loose.y > 0.0f) {
                const float3 toEye = normalize(wr64Camera.xyz - worldPosition);
                const float3 seen = dot(normal, toEye) < 0.0f ? -normal : normal;
                const float light = wr64GroundLight(loose, wr64CourseShade.w, worldPosition, seen, toEye, 1.0f - 0.85f * saturate(shadowCoverage), ddxP, ddyP);
                pixelColor.rgb = saturate(fogContribution + max(pixelColor.rgb - fogContribution, 0.0f) * light);
            }
        }
        [branch] if (raised) {
            // Light what the paint only hints at: joints, grain, rivets and rust.
            const float3 toEye = normalize(wr64Camera.xyz - worldPosition);
            const float3 seen = dot(normal, toEye) < 0.0f ? -normal : normal;
            const float3 bent = wr64ReliefNormal(seen, slope * wr64CourseShade.w, ddxP, ddyP, ddxUV, ddyUV);
            const float3 sun = wr64ShadowMapLight.xyz;
            const float open = 1.0f - 0.85f * saturate(shadowCoverage);
            // Out of the sun the sky does the same, softer and from above.
            const float3 sky = normalize(float3(0.0f, 0.85f, 0.0f) + 0.5f * toEye);
            const float change = 1.0f + 1.0f * open * (saturate(dot(bent, sun)) - saturate(dot(seen, sun))) + 0.60f * dot(bent - seen, sky);
            const float3 surface = max(pixelColor.rgb - fogContribution, 0.0f) * clamp(change, 0.30f, 1.9f);
            // Bare and painted metal shines, rust does not.
            const float rust = saturate((surface.r - surface.b) / max(surface.r, 0.02f) * 1.5f - 0.15f);
            const float3 halfway = normalize(sun + toEye);
            const float glint = open * pow(saturate(dot(bent, halfway)), lerp(48.0f, 10.0f, rust)) * lerp(0.42f, 0.06f, rust);
            const float edge = pow(1.0f - saturate(dot(bent, toEye)), 4.0f) * lerp(0.22f, 0.03f, rust);
            const float shine = metal * min(wr64CourseShade.w, 1.5f) * clearAir;
            pixelColor.rgb = saturate(fogContribution + surface + shine * (glint * wr64CourseSun.rgb + edge * wr64CourseShade.rgb));
        }
    }
    [branch] if (wr64Shore.y > 0.0f && abs(worldPosition.y - wr64Shore.x) < wr64Shore.y * 3.3f) {
        const float3 toEye = normalize(wr64Camera.xyz - worldPosition);
        const float3 seen = dot(normal, toEye) < 0.0f ? -normal : normal;
        const float footprint = sqrt(max(length(ddxP) * length(ddyP), 1e-9f));
        const float3 surface = max(pixelColor.rgb - fogContribution, 0.0f) / max(clearAir, 0.05f);
        const float3 shore = wr64ShorelineColor(surface, worldPosition, seen, toEye, 1.0f - 0.85f * saturate(shadowCoverage), footprint);
        pixelColor.rgb = saturate(pixelColor.rgb + (shore - surface) * clearAir);
    }
}

#ifndef LIBRARY
void PSMain(float4 position : SV_POSITION, float2 uv : TEXCOORD0,
    float4 smoothColor : COLOR0, nointerpolation float4 flatColor : COLOR1,
    float3 worldPosition : TEXCOORD1, bool frontFace : SV_IsFrontFace,
    uint primitiveId : SV_PrimitiveID,
    WR64_RT_COLOR_OUTPUT out float4 pixelColor : SV_TARGET0,
    WR64_RT_ALPHA_OUTPUT out float4 pixelAlpha : SV_TARGET1) {
    Wr64Surface(position, uv, smoothColor, flatColor, worldPosition, frontFace, primitiveId, pixelColor, pixelAlpha);
}
#endif
