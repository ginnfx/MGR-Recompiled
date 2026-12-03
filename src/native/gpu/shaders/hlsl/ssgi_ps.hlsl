#include "copy_common.hlsli"

// Screen-space global illumination of the finished 3D scene, before the
// game's composite and HUD: nearby surfaces that stand in front of a pixel
// shadow it (contact occlusion) and light it with their own colour (one
// bounce). Only what is on screen takes part.
//
// ResourceDescriptorIndex = scene colour, ResourceDescriptorIndex2 = scene
// depth (same size, single sample). Param0 = strength (0..1), Param1 = sample
// count (8..32).

Texture2D<float4> g_Texture2DDescriptorHeap[] : register(t0, space0);
SamplerState     g_SamplerDescriptorHeap[]   : register(s0, space3);

static const float kGoldenAngle = 2.39996323;
// Sample disc radius as a fraction of the image height.
static const float kRadius = 0.035;
// Depth differences, relative to the pixel's own distance, that count: below
// kMinGap a sample lies on the same surface; beyond kMaxGap it is an object far
// in front whose shadow would be a halo.
static const float kMinGap = 0.002;
static const float kMaxGap = 0.12;
static const float kOcclusionWeight = 0.6;
static const float kBounceWeight = 0.8;

// D3D depth is n/(1 - d*(f-n)/f) away from the camera; with a far plane well
// beyond the near one, 1 - d is proportional to 1/distance. That inverse
// distance changes linearly across a flat surface on screen, so the surface a
// pixel lies on can be followed from its neighbours.
float InverseDistance(Texture2D<float4> depthTex, int2 at) { return max(1.0 - depthTex.Load(int3(at, 0)).r, 1e-6); }

// The slope of the inverse distance along one axis: the flatter of the two
// one-sided differences, so an edge next to the pixel does not tilt its plane.
float Slope(Texture2D<float4> depthTex, int2 centre, int2 step, int2 size, float w)
{
    const float before = w - InverseDistance(depthTex, clamp(centre - step, int2(0, 0), size - 1));
    const float after = InverseDistance(depthTex, clamp(centre + step, int2(0, 0), size - 1)) - w;
    return abs(before) < abs(after) ? before : after;
}

float Luma(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)); }

float4 main(in float4 position : SV_Position, in float2 texCoord : TEXCOORD) : SV_Target
{
    Texture2D<float4> colorTex = g_Texture2DDescriptorHeap[g_PushConstants.ResourceDescriptorIndex];
    Texture2D<float4> depthTex = g_Texture2DDescriptorHeap[g_PushConstants.ResourceDescriptorIndex2];
    uint w, h;
    colorTex.GetDimensions(w, h);
    const int2 size = int2(w, h);
    const int2 centre = clamp(int2(position.xy), int2(0, 0), size - 1);
    const float4 colour = colorTex.Load(int3(centre, 0));
    const float depth = depthTex.Load(int3(centre, 0)).r;
    const float strength = g_PushConstants.Param0;
    // Sky and cleared pixels have nothing nearby to receive light from.
    if (strength <= 0.0 || depth >= 0.9999)
        return colour;

    const float inverse = max(1.0 - depth, 1e-6);
    const float2 slope = float2(Slope(depthTex, centre, int2(1, 0), size, inverse),
                                Slope(depthTex, centre, int2(0, 1), size, inverse));
    const uint samples = clamp(uint(g_PushConstants.Param1), 8u, 32u);
    // A per-pixel rotation turns the banding of few samples into fine noise.
    const float rotation = frac(52.9829189 * frac(dot(float2(centre), float2(0.06711056, 0.00583715)))) * 6.2831853;
    const float radius = kRadius * h;

    float occlusion = 0.0;
    float3 bounce = 0.0;
    for (uint i = 0; i < samples; ++i)
    {
        const float t = (i + 0.5) / samples;
        const float angle = i * kGoldenAngle + rotation;
        const float2 offset = float2(cos(angle), sin(angle)) * (sqrt(t) * radius);
        const int2 at = clamp(centre + int2(offset), int2(0, 0), size - 1);
        // How far the sample stands in front of the pixel's own surface,
        // relative to the pixel's distance (inverse distance grows nearer).
        const float expected = inverse + dot(float2(at - centre), slope);
        const float gap = (InverseDistance(depthTex, at) - expected) / inverse;
        if (gap <= kMinGap || gap >= kMaxGap)
            continue;
        // Closer samples matter more; the far end of the range fades out.
        const float weight = (1.0 - t) * (1.0 - gap / kMaxGap);
        occlusion += weight;
        bounce += colorTex.Load(int3(at, 0)).rgb * weight;
    }
    occlusion /= samples;
    bounce /= samples;

    // The bounce takes the receiving surface's tint: light reflected off a red
    // wall stays red on a white floor and darker on a dark one.
    const float3 albedo = colour.rgb / max(Luma(colour.rgb), 0.05);
    const float3 lit = colour.rgb * (1.0 - kOcclusionWeight * strength * saturate(occlusion * 2.0))
                     + bounce * saturate(albedo * 0.5) * (kBounceWeight * strength);
    return float4(lit, colour.a);
}
