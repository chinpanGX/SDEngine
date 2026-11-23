// D-RND-03 の BRDF。粗さは perceptualRoughness = 1 - smoothness、roughness = perceptualRoughness^2（URP と同じ）。
#ifndef BRDF_HLSLI
#define BRDF_HLSLI

static const float PI = 3.14159265359;
static const float MIN_ROUGHNESS = 0.002;

float3 DiffuseLambert(float3 diffuse_color)
{
    return diffuse_color / PI;
}

float D_GGX(float n_dot_h, float roughness)
{
    const float a2 = roughness * roughness;
    const float d = n_dot_h * n_dot_h * (a2 - 1.0) + 1.0;
    return a2 / (PI * d * d);
}

float VisibilitySmithHeightCorrelated(float n_dot_v, float n_dot_l, float roughness)
{
    const float a2 = roughness * roughness;
    const float lambda_v = n_dot_l * sqrt(n_dot_v * n_dot_v * (1.0 - a2) + a2);
    const float lambda_l = n_dot_v * sqrt(n_dot_l * n_dot_l * (1.0 - a2) + a2);
    return 0.5 / max(lambda_v + lambda_l, 1e-5);
}

float3 FresnelSchlick(float3 f0, float v_dot_h)
{
    return f0 + (1.0 - f0) * pow(1.0 - v_dot_h, 5.0);
}

float3 SpecularGgx(float3 f0, float roughness, float n_dot_v, float n_dot_l, float n_dot_h, float v_dot_h)
{
    return D_GGX(n_dot_h, roughness) * VisibilitySmithHeightCorrelated(n_dot_v, n_dot_l, roughness) *
           FresnelSchlick(f0, v_dot_h);
}

// 環境の BRDF の積分 (A, B)。鏡面の反射率は f0 * A + B。DFG の LUT は FR-RND-05 で入れる。それまでは、Karis の
// 近似式（Physically Based Shading on Mobile）で代わりにする。
float2 EnvironmentBrdfApprox(float perceptual_roughness, float n_dot_v)
{
    const float4 c0 = float4(-1.0, -0.0275, -0.572, 0.022);
    const float4 c1 = float4(1.0, 0.0425, 1.04, -0.04);
    const float4 r = perceptual_roughness * c0 + c1;
    const float a004 = min(r.x * r.x, exp2(-9.28 * n_dot_v)) * r.x + r.y;
    return max(float2(-1.04, 1.04) * a004 + r.zw, float2(1e-3, 0.0));
}

// マルチスキャッタリング補償の係数（Fdez-Aguera）。(A + B) は 1 回の散乱で返る分で、残りを f0 で足し戻す。
float3 MultiScatterCompensation(float3 f0, float2 dfg)
{
    return 1.0 + f0 * (1.0 / (dfg.x + dfg.y) - 1.0);
}

// Specular Occlusion の入口。まだ補正しない（係数 1）。
float SpecularOcclusion(float n_dot_v, float occlusion, float roughness)
{
    return 1.0;
}

#endif
