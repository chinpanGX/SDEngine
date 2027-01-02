// 粒の描き方ごとの、点の計算。粒の番号は SV_VertexID を 1 つの粒の頂点の数で割った商、点の番号は余り。
// 部品の定数とメッシュのバッファは、DrawCommon.hlsli のルート定数で引く。
#ifndef PARTICLE_GEOMETRY_HLSLI
#define PARTICLE_GEOMETRY_HLSLI

#include "DrawCommon.hlsli"

// RenderPipeline/Particles/ParticleDraw.h の ParticleBatchConstants と同じにする。
static const uint BATCH_BASE_COLOR = 0;
static const uint BATCH_EMISSION = 16;
static const uint BATCH_CAMERA_RIGHT = 32;   // float3 + float 投影の行列の m[0][0]
static const uint BATCH_CAMERA_UP = 48;      // float3 + float 画面での最小の大きさ
static const uint BATCH_MAX_SIZE = 64;       // float 最大の大きさ、uint 画像、uint 重ね方、uint 粒の場所
static const uint BATCH_SHEET = 80;          // uint 絵を分ける列の数、行の数
static const uint BATCH_SOFT = 88;           // float ぼかしで消える深度の差、1 ÷ 幅（0 なら、ぼかさない）
static const uint BATCH_BASIS_RIGHT = 96;    // float3 + float Speed Scale
static const uint BATCH_BASIS_UP = 112;      // float3 + float Length Scale
static const uint BATCH_BASIS_FORWARD = 128; // float3 + uint 計算の種類
static const uint BATCH_SIZE_SCALE = 144;    // float3 + uint 粒 1 つの頂点の数
static const uint BATCH_LIT = 160;           // float Metallic、Smoothness、法線の強さ、uint 法線の画像

// ParticleDrawData と同じにする。
static const uint PARTICLE_STRIDE = 80;
static const uint PARTICLE_POSITION = 0;  // float3 + float 幅
static const uint PARTICLE_COLOR = 16;
static const uint PARTICLE_ROTATION = 32;  // float 回転、年齢、コマ、高さ
static const uint PARTICLE_VELOCITY = 48;  // float3 + float 大きさ
static const uint PARTICLE_AXIS = 64;      // float3

// ParticleGeometry の番号と同じにする。
static const uint GEOMETRY_QUAD = 0;
static const uint GEOMETRY_WORLD_QUAD = 1;
static const uint GEOMETRY_FLAT_QUAD = 2;
static const uint GEOMETRY_FACING_QUAD = 3;
static const uint GEOMETRY_VELOCITY_QUAD = 4;
static const uint GEOMETRY_STRETCHED = 5;
static const uint GEOMETRY_MESH = 6;
static const uint GEOMETRY_FACING_MESH = 7;
static const uint GEOMETRY_VELOCITY_MESH = 8;

// これより短い向きと、これより平行に近い 2 つの向き（外積の長さ）からは、向きを決めない。
static const float MIN_DIRECTION_LENGTH = 0.0001;
static const float MAX_FINITE = 3.402823466e+38;

struct ParticleVertex
{
    float4 position;        // ジッタありの view_proj を掛けた位置
    float3 world_position;
    float3 normal;          // 世界。長さ 1
    float2 uv;              // コマの中に移したあとの UV
    uint2 cell;             // コマの列と行
    float4 color;           // 粒の色
};

// 行が、右、上、前。
struct ParticleBasis
{
    float3 right;
    float3 up;
    float3 forward;
};

// 長さを 1 にする。短いとき、有限でないときは false で、0 を返す。
bool TryNormalize(float3 value, out float3 direction)
{
    const float size = length(value);
    direction = float3(0.0, 0.0, 0.0);
    if (size >= MIN_DIRECTION_LENGTH && size <= MAX_FINITE)
    {
        direction = value / size;
        return true;
    }
    return false;
}

// Z が forward、X が up × Z、Y が Z × X の回転。向きが決まらなければ false で、世界の軸を返す。
bool TryLook(float3 forward, float3 up, out ParticleBasis basis)
{
    basis.right = float3(1.0, 0.0, 0.0);
    basis.up = float3(0.0, 1.0, 0.0);
    basis.forward = float3(0.0, 0.0, 1.0);
    float3 z;
    float3 y;
    float3 x;
    if (!TryNormalize(forward, z) || !TryNormalize(up, y) || !TryNormalize(cross(y, z), x))
    {
        return false;
    }
    basis.right = x;
    basis.up = cross(z, x);
    basis.forward = z;
    return true;
}

// 正は、カメラから見て時計回り。
float2 TurnCorner(float2 extent, float rotation)
{
    const float sine = sin(rotation);
    const float cosine = cos(rotation);
    return float2(extent.x * cosine + extent.y * sine, -extent.x * sine + extent.y * cosine);
}

// 長さ 1 の axis のまわりに回す。正の向きは、左手の座標で軸の先から見て時計回り。
float3 TurnAroundAxis(float3 value, float3 axis, float rotation)
{
    const float sine = sin(rotation);
    const float cosine = cos(rotation);
    return value * cosine + cross(axis, value) * sine + axis * (dot(axis, value) * (1.0 - cosine));
}

float3 NormalOr(float3 value, float3 fallback)
{
    float3 direction;
    return TryNormalize(value, direction) ? direction : fallback;
}

ParticleVertex ComputeParticleVertex(ByteAddressBuffer ring, uint id)
{
    // 2 つの三角形。x は右、y は上。
    static const float2 CORNERS[6] = {float2(-0.5, 0.5),  float2(0.5, 0.5), float2(-0.5, -0.5),
                                      float2(-0.5, -0.5), float2(0.5, 0.5), float2(0.5, -0.5)};
    static const float3 BACKWARD = float3(0.0, 0.0, -1.0);
    const float4 right_projection = asfloat(ring.Load4(object_ring_offset + BATCH_CAMERA_RIGHT));
    const float4 up_minimum = asfloat(ring.Load4(object_ring_offset + BATCH_CAMERA_UP));
    const float maximum = asfloat(ring.Load(object_ring_offset + BATCH_MAX_SIZE));
    const float4 basis_right = asfloat(ring.Load4(object_ring_offset + BATCH_BASIS_RIGHT));
    const float4 basis_up = asfloat(ring.Load4(object_ring_offset + BATCH_BASIS_UP));
    const uint geometry = ring.Load(object_ring_offset + BATCH_BASIS_FORWARD + 12);
    const float3 size_scale = asfloat(ring.Load3(object_ring_offset + BATCH_SIZE_SCALE));
    const uint vertices_per_particle = ring.Load(object_ring_offset + BATCH_SIZE_SCALE + 12);
    const uint particle_offset = ring.Load(object_ring_offset + BATCH_MAX_SIZE + 12) +
                                 (id / vertices_per_particle) * PARTICLE_STRIDE;
    const uint point_index = id % vertices_per_particle;
    const float4 position_width = asfloat(ring.Load4(particle_offset + PARTICLE_POSITION));
    const float4 rotation_height = asfloat(ring.Load4(particle_offset + PARTICLE_ROTATION));
    const float4 velocity_size = asfloat(ring.Load4(particle_offset + PARTICLE_VELOCITY));
    const float3 center = position_width.xyz;
    const float3 from_camera = center - asfloat(ring.Load3(frame_ring_offset + FRAME_CAMERA));
    // ラスタライズの位置はジッタあり（不透明の深度とそろえる）。
    const float4x4 view_proj = LoadMatrix(ring, frame_ring_offset + FRAME_JITTERED_VIEW_PROJ);

    ParticleBasis basis;
    basis.right = basis_right.xyz;
    basis.up = basis_up.xyz;
    basis.forward = asfloat(ring.Load3(object_ring_offset + BATCH_BASIS_FORWARD));
    bool is_visible = true;
    if (geometry == GEOMETRY_FACING_QUAD || geometry == GEOMETRY_FACING_MESH)
    {
        is_visible = TryLook(from_camera, up_minimum.xyz, basis);
    }
    else if (geometry == GEOMETRY_VELOCITY_QUAD)
    {
        TryLook(velocity_size.xyz, float3(0.0, 0.0, 1.0), basis);
    }
    else if (geometry == GEOMETRY_VELOCITY_MESH)
    {
        TryLook(velocity_size.xyz, float3(0.0, 1.0, 0.0), basis);
    }

    // 描かない粒は、全部の点を粒の位置にする。
    float3 world_position = center;
    float3 normal = BACKWARD;
    float2 cell_uv;
    if (geometry >= GEOMETRY_MESH)
    {
        ByteAddressBuffer vertices = ResourceDescriptorHeap[vertex_buffer_index];
        ByteAddressBuffer indices = ResourceDescriptorHeap[index_buffer_index];
        const uint vertex_offset = indices.Load(point_index * 4) * 32;
        cell_uv = asfloat(vertices.Load2(vertex_offset + 24));
        if (is_visible)
        {
            const float3 axis = asfloat(ring.Load3(particle_offset + PARTICLE_AXIS));
            const float3 sized = asfloat(vertices.Load3(vertex_offset)) * velocity_size.w * size_scale;
            const float3 turned = TurnAroundAxis(sized, axis, rotation_height.x);
            world_position = center + basis.right * turned.x + basis.up * turned.y + basis.forward * turned.z;
            const float3 turned_normal =
                TurnAroundAxis(asfloat(vertices.Load3(vertex_offset + 12)), axis, rotation_height.x);
            normal = NormalOr(basis.right * turned_normal.x + basis.up * turned_normal.y +
                                  basis.forward * turned_normal.z,
                              BACKWARD);
        }
    }
    else
    {
        const float2 corner = CORNERS[point_index];
        cell_uv = float2(corner.x + 0.5, 0.5 - corner.y);
        const float center_depth = mul(float4(center, 1.0), view_proj).w;
        // 画面での幅（画面の幅の割合）を、最小と最大の間に収める。幅だけで決め、高さにも同じ割合を掛ける。
        // 最小が最大より大きいときは、最大が勝つ。
        const float screen_width = abs(position_width.w) * right_projection.w / (2.0 * center_depth);
        float scale = 1.0;
        if (center_depth > 0.0 && screen_width > 0.0)
        {
            scale = min(max(screen_width, up_minimum.w), maximum) / screen_width;
        }
        if (geometry == GEOMETRY_STRETCHED)
        {
            float3 forward;
            float3 side;
            if (TryNormalize(velocity_size.xyz, forward) && TryNormalize(from_camera, normal) &&
                TryNormalize(cross(forward, normal), side))
            {
                // 長さには、画面の上限と下限を掛けない。
                const float stretch =
                    basis_up.w * velocity_size.w + basis_right.w * length(velocity_size.xyz);
                world_position = center + size_scale * (side * (corner.y * velocity_size.w * scale) -
                                                        forward * ((corner.x + 0.5) * stretch));
                normal = normalize(cross(forward, side));
            }
            else
            {
                normal = BACKWARD;
            }
        }
        else if (is_visible)
        {
            if (geometry == GEOMETRY_WORLD_QUAD || geometry == GEOMETRY_FLAT_QUAD)
            {
                const float ratio = geometry == GEOMETRY_FLAT_QUAD ? 0.70710678 : 1.0;
                const float2 turned = TurnCorner(corner * velocity_size.w * scale * ratio, rotation_height.x);
                world_position = center + size_scale * (basis.right * turned.x + basis.up * turned.y);
            }
            else
            {
                // 符号の付いた幅と高さを掛ける（負なら絵が反転する）。反転は、回転より先。
                const float2 turned =
                    TurnCorner(corner * float2(position_width.w, rotation_height.w) * scale, rotation_height.x);
                world_position = center + basis.right * turned.x + basis.up * turned.y;
            }
            normal = NormalOr(-cross(basis.right, basis.up), BACKWARD);
        }
    }

    ParticleVertex result;
    result.position = mul(float4(world_position, 1.0), view_proj);
    result.world_position = world_position;
    result.normal = normal;
    // コマは左上が 0 で、右へ進み、次に下の行へ移る。
    const uint2 sheet = ring.Load2(object_ring_offset + BATCH_SHEET);
    const uint sheet_frame = (uint)rotation_height.z;
    result.cell = uint2(sheet_frame % sheet.x, sheet_frame / sheet.x);
    // 絵の左上が、四角の左上。分けていなければ、コマは絵の全体。
    result.uv = (float2(result.cell) + cell_uv) / float2(sheet);
    result.color = asfloat(ring.Load4(particle_offset + PARTICLE_COLOR));
    return result;
}

#endif
