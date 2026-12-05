#define main shadeLiquid
#include "objectPS.hlsl"
#undef main

[earlydepthstencil]
float4 main(PixelInput input, bool front : SV_IsFrontFace) : SV_Target
{
    // The common VS adds texMulAdd.z to U. Recover the original BSP mapping before the warp.
    float phase = GetMaterial().texMulAdd.z;
    float2 uv = input.uvsets.xy - float2(phase, 0);
    float2 wave = uv.yx * 4.0 + phase * (4 * 3.14159265);
    input.uvsets.xy = uv + 0.125 * sin(wave);

    // Ripple the lighting on the same waves as the color. Build the basis from the
    // face normal so coplanar BSP faces and the reverse side have matching highlights.
    float3 n = normalize(front ? input.nor : -input.nor);
    float3 axis = abs(n.y) > 0.9 ? float3(1, 0, 0) : float3(0, 1, 0);
    float3 tangent = normalize(cross(axis, n));
    float3 bitangent = cross(n, tangent);
    float2 slope = .075 * cos(wave);
    float3 ripple = tangent * slope.x + bitangent * slope.y;
    float3 perturbed = normalize(n + ripple);
    input.nor = front ? perturbed : -perturbed;

    float3 albedo = GetMaterial().textures[BASECOLORMAP].Sample(sampler_objectshader, input.uvsets).rgb;
    float3 lit = shadeLiquid(input, front).rgb;
    return float4(albedo * .7 + lit * .65, 1);
}
