#include "copy_common.hlsli"

// Screen-space ambient occlusion and one bounce of the finished 3D scene,
// before the game's composite and HUD (and before MetalFX when upscaling):
// surfaces that rise above a pixel's tangent plane shadow it and light it with
// their own colour. Only what is on screen takes part.
//
// ResourceDescriptorIndex = scene colour, ResourceDescriptorIndex2 = scene
// depth (same size, single sample). Param0 = strength (0..1), Param1 = sample
// count (8..32) + 64 * noise phase (0 without temporal accumulation).

Texture2D<float4> g_Texture2DDescriptorHeap[] : register(t0, space0);
SamplerState     g_SamplerDescriptorHeap[]   : register(s0, space3);

static const float kGoldenAngle = 2.39996323;
// The game's depth is reversed with an infinite far plane: the stored value is
// kNear / distance. The tangents are of its usual half fields of view; zooms
// only change how far the radius reaches.
static const float kNear = 0.1;
static const float2 kTanHalfFov = float2(0.829, 0.466);
// How far occluders reach, in world units, and the radius's screen limits as
// fractions of the image height.
static const float kRadius = 0.6;
static const float kMinScreenRadius = 0.006;
static const float kMaxScreenRadius = 0.09;
// Cosine a sample must rise above the tangent plane to count (hides the facets
// of depth precision and low polygon surfaces).
static const float kBias = 0.08;
static const float kOcclusionGain = 2.2;
static const float kMaxOcclusion = 0.75;
static const float kBounceWeight = 0.9;

// View-space position of the pixel at 'at' (x right, y down, z forward).
float3 Position(Texture2D<float4> depthTex, int2 at, int2 size)
{
    const float z = kNear / max(depthTex.Load(int3(at, 0)).r, 1e-7);
    const float2 ndc = (float2(at) + 0.5) / float2(size) * 2.0 - 1.0;
    return float3(ndc * kTanHalfFov * z, z);
}

// The tangent along one axis: the shorter in depth of the two one-sided
// differences, so an edge next to the pixel does not tilt its plane.
float3 Tangent(Texture2D<float4> depthTex, int2 centre, int2 step, int2 size, float3 p)
{
    const float3 before = p - Position(depthTex, clamp(centre - step, int2(0, 0), size - 1), size);
    const float3 after = Position(depthTex, clamp(centre + step, int2(0, 0), size - 1), size) - p;
    return abs(before.z) < abs(after.z) ? before : after;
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
    const float strength = g_PushConstants.Param0;
    // Sky and cleared pixels have nothing nearby to receive light from.
    if (strength <= 0.0 || depthTex.Load(int3(centre, 0)).r <= 0.0)
        return colour;

    const float3 p = Position(depthTex, centre, size);
    float3 normal = normalize(cross(Tangent(depthTex, centre, int2(0, 1), size, p),
                                    Tangent(depthTex, centre, int2(1, 0), size, p)));
    if (dot(normal, p) > 0.0)
        normal = -normal;  // towards the camera

    const uint packed = uint(g_PushConstants.Param1);
    const uint samples = clamp(packed % 64u, 8u, 32u);
    const float phase = float(packed / 64u);
    // A per-pixel rotation turns the banding of few samples into fine noise;
    // the phase moves it every frame so MetalFX averages it away.
    const float noise = frac(52.9829189 * frac(dot(float2(centre) + phase * 5.588238,
                                                   float2(0.06711056, 0.00583715))));
    const float radius = clamp(kRadius * 0.5 * h / (p.z * kTanHalfFov.y),
                               kMinScreenRadius * h, kMaxScreenRadius * h);

    float occlusion = 0.0;
    float3 bounce = 0.0;
    for (uint i = 0; i < samples; ++i)
    {
        const float t = (i + 0.5) / samples;
        const float angle = i * kGoldenAngle + noise * 6.2831853;
        const float2 offset = float2(cos(angle), sin(angle)) * max(t * radius, 1.5);
        const int2 at = clamp(centre + int2(offset), int2(0, 0), size - 1);
        const float3 to = Position(depthTex, at, size) - p;
        const float reach = length(to);
        // Far in front or behind is another object: no halo around it.
        const float falloff = saturate(1.0 - reach / (1.4 * kRadius));
        const float weight = saturate(dot(normal, to) / max(reach, 1e-5) - kBias) * falloff;
        if (weight <= 0.0)
            continue;
        occlusion += weight;
        bounce += colorTex.Load(int3(at, 0)).rgb * weight;
    }
    occlusion /= samples;
    bounce /= samples;

    // The bounce takes the receiving surface's tint: light reflected off a red
    // wall stays red on a white floor and darker on a dark one.
    const float3 albedo = colour.rgb / max(Luma(colour.rgb), 0.05);
    const float3 lit = colour.rgb * (1.0 - min(occlusion * kOcclusionGain, kMaxOcclusion) * strength)
                     + bounce * saturate(albedo * 0.5) * (kBounceWeight * strength);
    return float4(lit, colour.a);
}
