// D-RND-03 の BRDF。粗さは perceptualRoughness = 1 - smoothness、roughness = perceptualRoughness^2（URP と同じ）。
#ifndef BRDF_HLSLI
#define BRDF_HLSLI

static const float PI = 3.14159265359;
static const float MIN_ROUGHNESS = 0.002;

float3 DiffuseLambert(float3 diffuse_color)
{
    return diffuse_color / PI;
}

// Burley 2012 の拡散項（FR-RND-09）。拡散色を掛ける前の値（1/π を含む）。
float DiffuseBurley(float n_dot_v, float n_dot_l, float l_dot_h, float perceptual_roughness)
{
    const float fd90 = 0.5 + 2.0 * l_dot_h * l_dot_h * perceptual_roughness;
    const float light_scatter = 1.0 + (fd90 - 1.0) * pow(1.0 - n_dot_l, 5.0);
    const float view_scatter = 1.0 + (fd90 - 1.0) * pow(1.0 - n_dot_v, 5.0);
    return light_scatter * view_scatter / PI;
}

// 直接光の拡散項。DIFFUSE_MODEL_BURLEY を定義してコンパイルすると Burley、無ければ Lambert（Render Pipeline Asset
// の diffuseModel）。
float3 DiffuseTerm(float3 diffuse_color, float n_dot_v, float n_dot_l, float l_dot_h, float perceptual_roughness)
{
#ifdef DIFFUSE_MODEL_BURLEY
    return diffuse_color * DiffuseBurley(n_dot_v, n_dot_l, l_dot_h, perceptual_roughness);
#else
    return DiffuseLambert(diffuse_color);
#endif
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

// マルチスキャッタリング補償（Fdez-Aguera 2019）。dfg は EnvironmentIbl.hlsli の SampleDfg の (A, B)。
// 単一散乱で失う分（1 - (A + B)）を、f0 の比で足し戻す。f0 = 0 のときは 1。
float3 MultiScatterCompensation(float3 f0, float2 dfg)
{
    return 1.0 + f0 * (1.0 / max(dfg.x + dfg.y, 1e-4) - 1.0);
}

// Specular Occlusion（Lagarde 2014 "Moving Frostbite to PBR"）。occlusion = 1 のときは 1。
float SpecularOcclusion(float n_dot_v, float occlusion, float roughness)
{
    return saturate(pow(n_dot_v + occlusion, exp2(-16.0 * roughness - 1.0)) - 1.0 + occlusion);
}

#endif
