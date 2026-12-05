#define OBJECTSHADER_LAYOUT_COMMON
#include "objectHF.hlsli"

[earlydepthstencil]
float4 main(PixelInput input) : SV_Target
{
    ShaderMaterial material = GetMaterial();
    float3 ray = -input.GetViewVector();
    ray.y *= 3;
    ray = normalize(ray);
    float2 direction = float2(ray.z, -ray.x) * (378.0 / 128.0);
    float phase = material.texMulAdd.z;
    float2 backUV = direction + phase;
    float2 cloudUV = direction + 2 * phase;
    write_mipmap_feedback(push.materialIndex, ddx_coarse(direction.xyxy), ddy_coarse(direction.xyxy));
    if (material.textures[EMISSIVEMAP].IsValid())
    {
        float3 back = material.textures[BASECOLORMAP].Sample(sampler_objectshader, backUV.xyxy).rgb;
        float4 cloud = material.textures[EMISSIVEMAP].Sample(sampler_objectshader, cloudUV.xyxy);
        return float4(cloud.rgb + (1 - cloud.a) * back, 1);
    }
    // Older cooked scenes contain only the original side-by-side palette atlas.
    float2 a = frac(backUV) * float2(.5, 1) + float2(.5, 0);
    float2 b = frac(cloudUV) * float2(.5, 1);
    float3 back = material.textures[BASECOLORMAP].Sample(sampler_point_wrap, a.xyxy).rgb;
    float3 cloud = material.textures[BASECOLORMAP].Sample(sampler_point_wrap, b.xyxy).rgb;
    return float4(any(cloud > 0) ? cloud : back, 1);
}
