// PathTracer.hlsl のシーンの読み方（表の行、最も近い交差、遮蔽、余弦の分布、距離の減衰）の写し。
// 先に RaytracingCommon.hlsli と、instance_table_index を持つ cbuffer を置いてから include する。
// shortcut: PathTracer.hlsl と同じ関数を 2 か所に持つ、3 つ目の利用者が出たら共有の hlsli に出す
#ifndef SDENGINE_SURFACE_CACHE_RAYTRACING_HLSLI
#define SDENGINE_SURFACE_CACHE_RAYTRACING_HLSLI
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

static const float PI = 3.14159265358979f;
static const float RAY_T_MAX = 1.0e6f;
// レイの原点を面から離す距離（m）。
static const float RAY_OFFSET = 1.0e-3f;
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

SurfaceHit MakeMissedHit()
{
    SurfaceHit hit;
    hit.valid = false;
    hit.position = 0.0f;
    hit.geometric_normal = 0.0f;
    hit.normal = 0.0f;
    hit.uv = 0.0f;
    hit.row = 0;
    return hit;
}

// 当たった三角形（表の行、三角形の番号、重心座標）から面の点を作る。RayQuery の版と SER の HitObject の版で共有する。
SurfaceHit MakeSurfaceHit(uint row, uint primitive, float2 bary, float3 direction)
{
    SurfaceHit hit = MakeMissedHit();
    hit.valid = true;
    hit.row = row;
    StructuredBuffer<RaytracingInstanceData> table = ResourceDescriptorHeap[instance_table_index];
    const RaytracingInstanceData instance = LoadInstance(table, hit.row);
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

SurfaceHit TraceClosest(RaytracingAccelerationStructure scene, float3 origin, float3 direction)
{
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
        return MakeMissedHit();
    }
    return MakeSurfaceHit(query.CommittedInstanceID(), query.CommittedPrimitiveIndex(),
                          query.CommittedTriangleBarycentrics(), direction);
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

#endif
