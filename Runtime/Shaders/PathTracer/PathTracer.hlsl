// リファレンスのパストレーサ（FR-GI-02）。DXR 1.1 のインライン RayQuery の compute。
// 1 回のディスパッチで sample_count 本の経路を足し、蓄積のバッファ（RGB が平均、A が spp）を書き換える。
// shortcut: 光源は delta のライト（Directional、Point、Spot）と一様な背景と Emission だけ。
// 空のキューブ、太陽の円盤、MetallicGloss のテクスチャ、アルファの切り抜きは読まない、正解の絵で要るようになったら足す
#include "../Raytracing/RaytracingCommon.hlsli"
#include "PathTracerRandom.h"

// 並びは PathTracerPassConstants（PathTracerPass.h）と同じ。
cbuffer PathTracerConstants : register(b0)
{
    uint output_index;
    uint tlas_index;
    uint instance_table_index;
    uint material_table_index;
    uint light_table_index;
    uint light_count;
    uint scene_index;
    uint width;
    uint height;
    uint sample_base;
    uint sample_count;
    uint seed;
    uint mode;
    uint max_bounces;
    uint sampler_index;
    uint reset;
};

// 並びは PathTracer.cpp の MaterialRow、LightRow、SceneData と同じ。
struct MaterialRow
{
    float4 base_color;
    float3 emission;
    float metallic;
    float smoothness;
    uint base_texture;
    uint emission_texture;
    uint padding;
};

struct LightRow
{
    float3 position;
    uint type;
    float3 direction;
    float range;
    float3 radiance;
    float spot_scale;
    float spot_offset;
    float3 padding;
};

struct SceneData
{
    float3 camera_position;
    float padding0;
    float3 right;
    float padding1;
    float3 up;
    float padding2;
    float3 forward;
    float padding3;
    float3 background;
    float padding4;
    float3 probe_position;
    uint has_probe;
    float3 probe_normal;
    float padding5;
};

static const float PI = 3.14159265358979f;
static const float RAY_T_MAX = 1.0e6f;
// レイの原点を面から離す距離（m）。
static const float RAY_OFFSET = 1.0e-3f;
static const uint MODE_INDIRECT_DIFFUSE = 1;
static const uint LIGHT_SPOT = 0;
static const uint LIGHT_DIRECTIONAL = 1;

struct SurfaceHit
{
    bool valid;
    float3 position;
    // レイの来た側を向く。
    float3 geometric_normal;
    float3 normal;
    float2 uv;
    uint row;
    uint primitive;
};

float3 ObjectToWorld(RaytracingInstanceData instance, float3 p)
{
    return float3(
        instance.object_to_world[0] * p.x + instance.object_to_world[1] * p.y + instance.object_to_world[2] * p.z +
            instance.object_to_world[3],
        instance.object_to_world[4] * p.x + instance.object_to_world[5] * p.y + instance.object_to_world[6] * p.z +
            instance.object_to_world[7],
        instance.object_to_world[8] * p.x + instance.object_to_world[9] * p.y + instance.object_to_world[10] * p.z +
            instance.object_to_world[11]);
}

// 法線は余因子行列で変える（不均等なスケールでも面に垂直なまま）。
float3 NormalToWorld(RaytracingInstanceData instance, float3 n)
{
    const float3 r0 = float3(instance.object_to_world[0], instance.object_to_world[1], instance.object_to_world[2]);
    const float3 r1 = float3(instance.object_to_world[4], instance.object_to_world[5], instance.object_to_world[6]);
    const float3 r2 = float3(instance.object_to_world[8], instance.object_to_world[9], instance.object_to_world[10]);
    return float3(dot(cross(r1, r2), n), dot(cross(r2, r0), n), dot(cross(r0, r1), n));
}

SurfaceHit TraceClosest(RaytracingAccelerationStructure scene, float3 origin, float3 direction)
{
    SurfaceHit hit;
    hit.valid = false;
    hit.position = 0.0f;
    hit.geometric_normal = 0.0f;
    hit.normal = 0.0f;
    hit.uv = 0.0f;
    hit.row = 0;
    hit.primitive = 0;

    RayDesc ray;
    ray.Origin = origin;
    ray.TMin = 0.0f;
    ray.Direction = direction;
    ray.TMax = RAY_T_MAX;
    RayQuery<RAY_FLAG_FORCE_OPAQUE> query;
    query.TraceRayInline(scene, 0, 0xFF, ray);
    query.Proceed();
    if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT)
    {
        return hit;
    }

    hit.valid = true;
    hit.row = query.CommittedInstanceID();
    StructuredBuffer<RaytracingInstanceData> table = ResourceDescriptorHeap[instance_table_index];
    const RaytracingInstanceData instance = LoadInstance(table, hit.row);
    const uint primitive = query.CommittedPrimitiveIndex();
    hit.primitive = primitive;
    const float2 bary = query.CommittedTriangleBarycentrics();
    const float3 weights = float3(1.0f - bary.x - bary.y, bary.x, bary.y);

    // 行ごとに違うバッファを引くので、NonUniformResourceIndex を付ける（付けないと GBV がエラーにする）。
    ByteAddressBuffer indices = ResourceDescriptorHeap[NonUniformResourceIndex(instance.index_index)];
    ByteAddressBuffer vertices = ResourceDescriptorHeap[NonUniformResourceIndex(instance.vertex_index)];
    const uint3 index = indices.Load3(primitive * 12);
    const uint3 offset = index * instance.vertex_stride;
    const float3 p0 = ObjectToWorld(instance, asfloat(vertices.Load3(offset.x)));
    const float3 p1 = ObjectToWorld(instance, asfloat(vertices.Load3(offset.y)));
    const float3 p2 = ObjectToWorld(instance, asfloat(vertices.Load3(offset.z)));
    hit.position = p0 * weights.x + p1 * weights.y + p2 * weights.z;
    float3 geometric = normalize(cross(p1 - p0, p2 - p0));
    if (dot(geometric, direction) > 0.0f)
    {
        geometric = -geometric;
    }
    hit.geometric_normal = geometric;
    hit.normal = geometric;

    // shortcut: 法線と UV は Asset::Vertex（32 バイト）の並びだけを読む。スキンの行は幾何法線と UV 0、
    // スキンのメッシュを正解の絵に入れるときに足す
    if (instance.vertex_stride >= 32)
    {
        const float3 n = asfloat(vertices.Load3(offset.x + 12)) * weights.x +
                         asfloat(vertices.Load3(offset.y + 12)) * weights.y +
                         asfloat(vertices.Load3(offset.z + 12)) * weights.z;
        hit.uv = asfloat(vertices.Load2(offset.x + 24)) * weights.x + asfloat(vertices.Load2(offset.y + 24)) * weights.y +
                 asfloat(vertices.Load2(offset.z + 24)) * weights.z;
        float3 shading = NormalToWorld(instance, n);
        if (dot(shading, shading) > 1.0e-20f)
        {
            shading = normalize(shading);
            hit.normal = dot(shading, geometric) < 0.0f ? -shading : shading;
        }
    }
    return hit;
}

bool IsOccluded(RaytracingAccelerationStructure scene, float3 origin, float3 direction, float distance)
{
    RayDesc ray;
    ray.Origin = origin;
    ray.TMin = 0.0f;
    ray.Direction = direction;
    ray.TMax = distance;
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_FORCE_OPAQUE> query;
    query.TraceRayInline(scene, 0, 0xFF, ray);
    query.Proceed();
    return query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
}

// 正規直交基底（Duff ほか 2017）。
void MakeBasis(float3 n, out float3 tangent, out float3 bitangent)
{
    const float s = n.z >= 0.0f ? 1.0f : -1.0f;
    const float a = -1.0f / (s + n.z);
    const float b = n.x * n.y * a;
    tangent = float3(1.0f + s * n.x * n.x * a, s * b, -s * n.x);
    bitangent = float3(b, s + n.y * n.y * a, -n.y);
}

// 余弦の分布（z が法線）。
float3 SampleCosine(float u1, float u2)
{
    const float r = sqrt(u1);
    const float phi = 2.0f * PI * u2;
    return float3(r * cos(phi), r * sin(phi), sqrt(max(1.0f - u1, 0.0f)));
}

// 見えている法線の分布（Heitz 2018）。view は z が法線の座標。
float3 SampleVisibleNormal(float3 view, float alpha, float u1, float u2)
{
    const float3 vh = normalize(float3(alpha * view.x, alpha * view.y, view.z));
    const float length_squared = vh.x * vh.x + vh.y * vh.y;
    const float3 t1 = length_squared > 0.0f ? float3(-vh.y, vh.x, 0.0f) / sqrt(length_squared) : float3(1.0f, 0.0f, 0.0f);
    const float3 t2 = cross(vh, t1);
    const float r = sqrt(u1);
    const float phi = 2.0f * PI * u2;
    const float x = r * cos(phi);
    const float s = 0.5f * (1.0f + vh.z);
    const float y = (1.0f - s) * sqrt(max(1.0f - x * x, 0.0f)) + s * r * sin(phi);
    const float3 nh = x * t1 + y * t2 + sqrt(max(1.0f - x * x - y * y, 0.0f)) * vh;
    return normalize(float3(alpha * nh.x, alpha * nh.y, max(nh.z, 1.0e-6f)));
}

// Smith の片側の遮蔽（GGX）。
float SmithG1(float cos_theta, float alpha)
{
    const float a2 = alpha * alpha;
    return 2.0f * cos_theta / (cos_theta + sqrt(a2 + (1.0f - a2) * cos_theta * cos_theta));
}

float3 FresnelSchlick(float3 f0, float v_dot_h)
{
    const float f = pow(1.0f - saturate(v_dot_h), 5.0f);
    return f0 + (1.0f - f0) * f;
}

// ClusteredLighting.hlsli と同じ式。
float DistanceAttenuation(float distance, float range)
{
    const float squared = max(distance * distance, 1e-4);
    const float ratio = distance / max(range, 1e-4);
    const float ratio2 = ratio * ratio;
    const float window = saturate(1.0 - ratio2 * ratio2);
    return window * window / squared;
}

float MaxComponent(float3 value)
{
    return max(value.x, max(value.y, value.z));
}

// delta のライトの直接光（拡散と GGX の鏡面）。
float3 EstimateDirect(RaytracingAccelerationStructure scene, SurfaceHit hit, float3 view, float3 diffuse_color,
                      float3 f0, float alpha)
{
    StructuredBuffer<LightRow> lights = ResourceDescriptorHeap[light_table_index];
    const float3 origin = hit.position + hit.geometric_normal * RAY_OFFSET;
    const float n_dot_v = max(dot(hit.normal, view), 1.0e-4f);
    const float a2 = alpha * alpha;
    float3 result = 0.0f;
    for (uint index = 0; index < light_count; ++index)
    {
        const LightRow light = lights[index];
        float3 to_light = light.direction;
        float distance = RAY_T_MAX;
        float3 radiance = light.radiance;
        if (light.type != LIGHT_DIRECTIONAL)
        {
            const float3 delta = light.position - hit.position;
            distance = length(delta);
            if (distance <= 2.0f * RAY_OFFSET)
            {
                continue;
            }
            to_light = delta / distance;
            float attenuation = DistanceAttenuation(distance, light.range);
            const float fade = saturate(dot(-to_light, light.direction) * light.spot_scale + light.spot_offset);
            attenuation *= fade * fade;
            radiance *= attenuation;
            distance -= 2.0f * RAY_OFFSET;
        }
        const float n_dot_l = dot(hit.normal, to_light);
        if (n_dot_l <= 0.0f || dot(hit.geometric_normal, to_light) <= 0.0f || MaxComponent(radiance) <= 0.0f)
        {
            continue;
        }
        if (IsOccluded(scene, origin, to_light, distance))
        {
            continue;
        }
        const float3 h = normalize(view + to_light);
        const float n_dot_h = saturate(dot(hit.normal, h));
        const float3 fresnel = FresnelSchlick(f0, dot(view, h));
        const float d = n_dot_h * n_dot_h * (a2 - 1.0f) + 1.0f;
        const float distribution = a2 / (PI * d * d);
        const float visibility = 0.5f / max(n_dot_l * sqrt(n_dot_v * n_dot_v * (1.0f - a2) + a2) +
                                                n_dot_v * sqrt(n_dot_l * n_dot_l * (1.0f - a2) + a2),
                                            1.0e-6f);
        const float3 brdf = diffuse_color * (1.0f - fresnel) / PI + distribution * visibility * fresnel;
        result += brdf * radiance * n_dot_l;
    }
    return result;
}

// Owen scramble をハッシュで行う（Burley 2020 "Practical Hash-based Owen Scrambling"）。
uint OwenScramble(uint value, uint scramble_seed)
{
    value = reversebits(value) + scramble_seed;
    value ^= value * 0x6c50b47cu;
    value ^= value * 0xb82f1e52u;
    value ^= value * 0xc7afe638u;
    value ^= value * 0x8d22f6e6u;
    return reversebits(value);
}

// 2 次元の Sobol 列の 1 点。dimension_seed ごとにサンプルの順番を入れ替え、値を scramble するので、
// 次元の組どうしは相関せず、見積もりは偏らない。3 つ目より先の面と、画素の中の位置と、打ち切りを層化する。
float2 PaddedSample(uint sample_number, uint dimension_seed)
{
    uint index = OwenScramble(sample_number, PcgHash(dimension_seed));
    uint x = reversebits(index);
    uint y = 0;
    uint column = 0x80000000u;
    while (index != 0)
    {
        if ((index & 1u) != 0)
        {
            y ^= column;
        }
        index >>= 1;
        column ^= column >> 1;
    }
    x = OwenScramble(x, PcgHash(dimension_seed + 0x9e3779b9u));
    y = OwenScramble(y, PcgHash(dimension_seed + 0x3c6ef372u));
    return float2(float(x >> 8), float(y >> 8)) * (1.0f / 16777216.0f);
}

float3 DiffuseAlbedo(MaterialRow material, float2 uv)
{
    Texture2D<float4> texture = ResourceDescriptorHeap[NonUniformResourceIndex(material.base_texture)];
    SamplerState linear_sampler = SamplerDescriptorHeap[sampler_index];
    return material.base_color.rgb * texture.SampleLevel(linear_sampler, uv, 0.0f).rgb;
}

float3 SampleSpecular(float3 view, float alpha, float3 f0, float3 diffuse_out, inout uint random, out float3 fresnel)
{
    // 鏡面: 見えている法線を引き、出る向きの遮蔽（G1）で棄却する。受かるまで引き直すので、
    // 重みは F だけになり、粗い面でもエネルギーを失わない（多重散乱の分を足したのと同じ扱い）。
    for (uint attempt = 0; attempt < 16; ++attempt)
    {
        const float3 half_vector = SampleVisibleNormal(view, alpha, NextRandomFloat(random), NextRandomFloat(random));
        const float3 reflected = reflect(-view, half_vector);
        if (reflected.z > 0.0f && NextRandomFloat(random) < SmithG1(reflected.z, alpha))
        {
            fresnel = FresnelSchlick(f0, dot(view, half_vector));
            return reflected;
        }
    }
    fresnel = FresnelSchlick(f0, dot(view, normalize(view + diffuse_out)));
    return diffuse_out;
}

float3 WorldDirection(SurfaceHit hit, float3 tangent, float3 bitangent, float3 local)
{
    float3 direction = normalize(tangent * local.x + bitangent * local.y + hit.normal * local.z);
    // シェーディング法線では表でも、面の裏へ出る向きは、面で折り返す。
    const float side = dot(direction, hit.geometric_normal);
    if (side <= 0.0f)
    {
        direction = normalize(direction - 2.0f * side * hit.geometric_normal + hit.geometric_normal * 1.0e-4f);
    }
    return direction;
}

// stratified は、1 つ目の面（xy）と 2 つ目の面（zw）で拡散の向きを引く数。
// padded_seed は、画素と seed ごとの PaddedSample の種。
float3 TracePath(RaytracingAccelerationStructure scene, SceneData data, SurfaceHit hit, float3 direction,
                 float3 throughput, bool has_probe, float4 stratified, uint sample_number, uint padded_seed,
                 uint random, uint first_bounce)
{
    StructuredBuffer<MaterialRow> materials = ResourceDescriptorHeap[material_table_index];
    SamplerState linear_sampler = SamplerDescriptorHeap[sampler_index];
    float3 radiance = 0.0f;
    // じかに見えた背景と Emission を足すか。IndirectDiffuse では、拡散のレイが 2 つ目の面で跳ねてから足す。
    bool count_direct = mode != MODE_INDIRECT_DIFFUSE || first_bounce >= 2;
    for (uint bounce = first_bounce; bounce <= max_bounces; ++bounce)
    {
        if (!hit.valid)
        {
            if (count_direct)
            {
                radiance += throughput * data.background;
            }
            break;
        }

        const MaterialRow material = materials[hit.row];
        Texture2D<float4> emission_texture = ResourceDescriptorHeap[NonUniformResourceIndex(material.emission_texture)];
        const float3 albedo = DiffuseAlbedo(material, hit.uv);
        const float roughness = 1.0f - material.smoothness;
        const float alpha = max(roughness * roughness, 2.0e-3f);
        const float3 f0 = lerp(0.04f, albedo, material.metallic);
        const float3 diffuse_color = albedo * (1.0f - material.metallic);
        if (count_direct)
        {
            radiance += throughput * material.emission * emission_texture.SampleLevel(linear_sampler, hit.uv, 0.0f).rgb;
        }

        // カメラから見えた 1 つ目の面（IndirectDiffuse）: 直接光を足さず、拡散のローブだけを引く。
        const bool first_indirect = mode == MODE_INDIRECT_DIFFUSE && bounce == 0 && !has_probe;
        const float3 view = -direction;
        if (!first_indirect)
        {
            radiance += throughput * EstimateDirect(scene, hit, view, diffuse_color, f0, alpha);
        }
        if (bounce >= max_bounces)
        {
            break;
        }

        float3 tangent;
        float3 bitangent;
        MakeBasis(hit.normal, tangent, bitangent);
        float2 diffuse_random = PaddedSample(sample_number, padded_seed + bounce * 2u);
        // x はローブの選択、y はロシアンルーレット。
        const float2 choice_random = PaddedSample(sample_number, padded_seed + bounce * 2u + 1u);
        if (bounce == 0)
        {
            diffuse_random = stratified.xy;
        }
        else if (bounce == 1)
        {
            diffuse_random = stratified.zw;
        }
        float3 local_out;
        if (first_indirect)
        {
            local_out = SampleCosine(diffuse_random.x, diffuse_random.y);
            throughput *= diffuse_color;
        }
        else
        {
            float3 local_view = float3(dot(view, tangent), dot(view, bitangent), dot(view, hit.normal));
            local_view = normalize(float3(local_view.x, local_view.y, max(local_view.z, 1.0e-3f)));
            const float3 diffuse_out = SampleCosine(diffuse_random.x, diffuse_random.y);
            float3 fresnel;
            const float3 specular_out = SampleSpecular(local_view, alpha, f0, diffuse_out, random, fresnel);
            const float specular_probability = MaxComponent(diffuse_color) > 0.0f ? saturate(MaxComponent(fresnel)) : 1.0f;
            if (choice_random.x < specular_probability)
            {
                local_out = specular_out;
                throughput *= fresnel / specular_probability;
            }
            else
            {
                local_out = diffuse_out;
                throughput *= diffuse_color * (1.0f - fresnel) / (1.0f - specular_probability);
            }
            count_direct = true;
        }

        direction = WorldDirection(hit, tangent, bitangent, local_out);
        // ロシアンルーレット（3 回目の跳ね返りから）。
        if (bounce >= 2)
        {
            const float survive = min(MaxComponent(throughput), 0.95f);
            if (choice_random.y >= survive)
            {
                break;
            }
            throughput /= survive;
        }
        hit = TraceClosest(scene, hit.position + hit.geometric_normal * RAY_OFFSET, direction);
    }
    return radiance;
}

// 各画素で引いた拡散レイの交点を、同じタイルのほかの画素にも接続する。
// 交点を生成できる画素ごとの面積密度を使い、多重重点サンプリングの balance heuristic で重み付けする。
// タイルは CSMain の 1 グループ（numthreads(8, 8, 1)）で、lane は SV_GroupIndex（0〜63）。
// numthreads を変えるときは、この値も 8 × 8 に合わせて変える。
static const uint TILE_PIXELS = 64;
groupshared float3 receiver_origin[TILE_PIXELS];
groupshared float3 receiver_normal[TILE_PIXELS];
groupshared float3 receiver_geometric[TILE_PIXELS];
groupshared float connection_weight[TILE_PIXELS][TILE_PIXELS];
groupshared float3 shared_radiance[TILE_PIXELS];

bool ReachesSurface(RaytracingAccelerationStructure scene, float3 origin, float3 direction, SurfaceHit endpoint)
{
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = direction;
    ray.TMin = 0.0f;
    ray.TMax = RAY_T_MAX;
    RayQuery<RAY_FLAG_FORCE_OPAQUE> query;
    query.TraceRayInline(scene, 0, 0xFF, ray);
    query.Proceed();
    return query.CommittedStatus() == COMMITTED_TRIANGLE_HIT && query.CommittedInstanceID() == endpoint.row &&
           query.CommittedPrimitiveIndex() == endpoint.primitive;
}

// 2 面目でローブを分け、視線に依存しない拡散光を周りの画素と共有する。
// 残り（直接光の視線差、Fresnel の差と鏡面反射）はこの経路だけに足す。
void SecondaryRadiance(RaytracingAccelerationStructure scene, SceneData data, SurfaceHit hit, float3 view,
                       float3 common_view, float4 stratified, uint sample_number, uint padded_seed, uint random,
                       out float3 common, out float3 residual)
{
    StructuredBuffer<MaterialRow> materials = ResourceDescriptorHeap[material_table_index];
    const MaterialRow material = materials[hit.row];
    const float3 albedo = DiffuseAlbedo(material, hit.uv);
    const float3 diffuse = albedo * (1.0f - material.metallic);
    const float3 f0 = lerp(0.04f, albedo, material.metallic);
    const float roughness = 1.0f - material.smoothness;
    const float alpha = max(roughness * roughness, 2.0e-3f);
    common = EstimateDirect(scene, hit, common_view, diffuse, f0, alpha);
    residual = EstimateDirect(scene, hit, view, diffuse, f0, alpha) - common;
    if (max_bounces == 1)
    {
        return;
    }
    float3 tangent, bitangent;
    MakeBasis(hit.normal, tangent, bitangent);
    const float3 local_view = normalize(float3(dot(view, tangent), dot(view, bitangent), max(dot(view, hit.normal), 1.0e-3f)));
    const float3 local_diffuse = SampleCosine(stratified.z, stratified.w);
    float3 fresnel;
    const float3 local_specular = SampleSpecular(local_view, alpha, f0, local_diffuse, random, fresnel);
    const float3 origin = hit.position + hit.geometric_normal * RAY_OFFSET;
    if (MaxComponent(diffuse) > 0.0f)
    {
        const float3 wi = WorldDirection(hit, tangent, bitangent, local_diffuse);
        const float3 incident = TracePath(scene, data, TraceClosest(scene, origin, wi), wi, diffuse, false,
                                          stratified, sample_number, padded_seed, random, 2);
        common += (1.0f - f0) * incident;
        residual += (f0 - fresnel) * incident;
    }
    const float3 wi = WorldDirection(hit, tangent, bitangent, local_specular);
    residual += fresnel * TracePath(scene, data, TraceClosest(scene, origin, wi), wi, 1.0f, false, stratified,
                                    sample_number, padded_seed, random, 2);
}

float3 TraceIndirect(RaytracingAccelerationStructure scene, SceneData data, SurfaceHit primary, uint lane,
                     float4 stratified, uint sample_number, uint padded_seed, uint random)
{
    float3 albedo = 0.0f;
    SurfaceHit endpoint = (SurfaceHit)0;
    float3 direction = 0.0f;
    const float3 origin = primary.position + primary.geometric_normal * RAY_OFFSET;
    if (primary.valid)
    {
        StructuredBuffer<MaterialRow> materials = ResourceDescriptorHeap[material_table_index];
        const MaterialRow material = materials[primary.row];
        albedo = DiffuseAlbedo(material, primary.uv) * (1.0f - material.metallic);
        float3 tangent, bitangent;
        MakeBasis(primary.normal, tangent, bitangent);
        const float3 local = SampleCosine(stratified.x, stratified.y);
        direction = normalize(tangent * local.x + bitangent * local.y + primary.normal * local.z);
        if (dot(direction, primary.geometric_normal) < 0.0f)
        {
            direction = reflect(direction, primary.geometric_normal);
        }
        endpoint = TraceClosest(scene, origin, direction);
    }
    receiver_origin[lane] = origin;
    receiver_normal[lane] = primary.normal;
    receiver_geometric[lane] = primary.geometric_normal;
    GroupMemoryBarrierWithGroupSync();

    float density_sum = 0.0f;
    float3 mean_view = 0.0f;
    for (uint receiver = 0; receiver < TILE_PIXELS; ++receiver)
    {
        float density = 0.0f;
        if (endpoint.valid)
        {
            const float3 delta = endpoint.position - receiver_origin[receiver];
            const float distance2 = dot(delta, delta);
            const float3 wi = delta * rsqrt(max(distance2, 1.0e-30f));
            const float3 geometric = receiver_geometric[receiver];
            const float3 normal = receiver_normal[receiver];
            const float cosine = saturate(dot(normal, wi)) + saturate(dot(normal, reflect(wi, geometric)));
            const float projected = -dot(endpoint.geometric_normal, wi);
            if (distance2 > 0.0f && distance2 <= RAY_T_MAX * RAY_T_MAX && dot(wi, geometric) > 0.0f &&
                cosine > 0.0f && projected > 0.0f)
            {
                if (receiver == lane || ReachesSurface(scene, receiver_origin[receiver], wi, endpoint))
                {
                    density = cosine * projected / distance2;
                    mean_view -= density * wi;
                }
            }
        }
        connection_weight[lane][receiver] = density;
        density_sum += density;
    }

    float3 residual = 0.0f;
    float3 common = 0.0f;
    if (endpoint.valid)
    {
        const float3 common_view = density_sum > 0.0f ? normalize(mean_view) : -direction;
        SecondaryRadiance(scene, data, endpoint, -direction, common_view, stratified, sample_number, padded_seed,
                          random, common, residual);
        if (density_sum == 0.0f)
        {
            residual += common;
        }
    }
    shared_radiance[lane] = density_sum > 0.0f ? common / density_sum : 0.0f;
    GroupMemoryBarrierWithGroupSync();
    for (uint donor = 0; donor < TILE_PIXELS; ++donor)
    {
        residual += connection_weight[donor][lane] * shared_radiance[donor];
    }
    GroupMemoryBarrierWithGroupSync();
    return albedo * residual;
}

// 準乱数の列（Roberts の R4）の 1 つの次元。画素と seed ごとの offset でずらす（Cranley-Patterson の回転）ので、
// 見積もりは偏らない。拡散の向きを層化して、同じ spp での分散を下げる。
float StratifiedSample(uint sample_number, uint multiplier, uint offset)
{
    return float((sample_number * multiplier + offset) >> 8) * (1.0f / 16777216.0f);
}

[numthreads(8, 8, 1)]
void CSMain(uint3 id : SV_DispatchThreadID, uint lane : SV_GroupIndex)
{
    // 画面の外のスレッドも早く return しない。TraceIndirect の GroupMemoryBarrierWithGroupSync を
    // グループの全スレッドが通らないと結果が未定義になるため、外のスレッドは交点なしで同期にだけ加わる。
    const bool in_bounds = id.x < width && id.y < height;
    RaytracingAccelerationStructure scene = ResourceDescriptorHeap[tlas_index];
    StructuredBuffer<SceneData> scene_table = ResourceDescriptorHeap[scene_index];
    RWStructuredBuffer<float4> output = ResourceDescriptorHeap[output_index];
    const SceneData data = scene_table[0];

    const uint offset0 = PcgHash(MakeSampleSeed(id.x, id.y, 0xFFFFFFFFu, seed));
    const uint offset1 = PcgHash(offset0);
    const uint offset2 = PcgHash(offset1);
    const uint offset3 = PcgHash(offset2);
    float3 sum = 0.0f;
    for (uint sample_index = 0; sample_index < sample_count; ++sample_index)
    {
        uint random = MakeSampleSeed(id.x, id.y, sample_base + sample_index, seed);
        // 乗数は 2^32 / phi^k（phi は x^5 = x + 1 の根）。
        const uint sample_number = sample_base + sample_index;
        const uint padded_seed = PcgHash(offset3);
        const float2 jitter = PaddedSample(sample_number, padded_seed + 0x10000u);
        const float u1 = jitter.x;
        const float u2 = jitter.y;
        float4 stratified = float4(StratifiedSample(sample_number, 3679390609u, offset0),
                                   StratifiedSample(sample_number, 3152041523u, offset1),
                                   StratifiedSample(sample_number, 2700274805u, offset2),
                                   StratifiedSample(sample_number, 2313257605u, offset3));
        float3 origin;
        float3 direction;
        float3 throughput = 1.0f;
        if (data.has_probe != 0)
        {
            // 放射照度: 法線まわりの余弦の分布で引くと、重みは pi。
            float3 tangent;
            float3 bitangent;
            MakeBasis(data.probe_normal, tangent, bitangent);
            const float3 local = SampleCosine(stratified.x, stratified.y);
            stratified = float4(stratified.zw, NextRandomFloat(random), NextRandomFloat(random));
            direction = normalize(tangent * local.x + bitangent * local.y + data.probe_normal * local.z);
            origin = data.probe_position;
            throughput = PI;
        }
        else
        {
            const float x = (float(id.x) + u1) / float(width) * 2.0f - 1.0f;
            const float y = 1.0f - (float(id.y) + u2) / float(height) * 2.0f;
            origin = data.camera_position;
            direction = normalize(data.forward + data.right * x + data.up * y);
        }
        SurfaceHit primary = (SurfaceHit)0;
        if (in_bounds)
        {
            primary = TraceClosest(scene, origin, direction);
        }
        if (mode == MODE_INDIRECT_DIFFUSE && data.has_probe == 0 && max_bounces > 0)
        {
            sum += TraceIndirect(scene, data, primary, lane, stratified, sample_number, padded_seed, random);
        }
        else if (in_bounds)
        {
            sum += TracePath(scene, data, primary, direction, throughput, data.has_probe != 0, stratified,
                             sample_number, padded_seed, random, 0);
        }
    }

    if (!in_bounds)
    {
        return;
    }
    const uint pixel = id.y * width + id.x;
    const float4 previous = reset != 0 ? float4(0.0f, 0.0f, 0.0f, 0.0f) : output[pixel];
    const float total = previous.a + float(sample_count);
    output[pixel] = float4((previous.rgb * previous.a + sum) / total, total);
}
