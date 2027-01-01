// 粒（Particle System）を、カメラを向く四角で Scene Color（HDR）に描く。頂点バッファもインスタンスも使わず、
// SV_VertexID を 6 で割った商を粒の番号、余りを四角の点の番号にする。粒はアップロードのリングから、並べたあとの
// 順で読む。深度は読むだけ。
//
// ルート定数は DrawCommon.hlsli のとおり。object_ring_offset は、部品の定数（ParticleBatchConstants）の場所。
#include "AerialPerspectiveCommon.hlsli"
#include "DrawCommon.hlsli"

// RenderPipeline/Particles/ParticleDraw.h の ParticleBatchConstants と同じにする。
static const uint BATCH_BASE_COLOR = 0;
static const uint BATCH_EMISSION = 16;
static const uint BATCH_CAMERA_RIGHT = 32;  // float3 + float 投影の行列の m[0][0]
static const uint BATCH_CAMERA_UP = 48;     // float3 + float 画面での最小の大きさ
static const uint BATCH_MAX_SIZE = 64;      // float 最大の大きさ、uint 画像、uint 重ね方、uint 粒の場所
static const uint BATCH_SHEET = 80;         // uint 絵を分ける列の数、行の数

// ParticleDrawData と同じにする。
static const uint PARTICLE_STRIDE = 48;
static const uint PARTICLE_POSITION = 0;  // float3 + float 幅
static const uint PARTICLE_COLOR = 16;
static const uint PARTICLE_ROTATION = 32;  // float 回転、年齢、コマ、高さ

// Asset の ParticleBlendMode と同じにする。
static const uint BLEND_PREMULTIPLY = 1;
static const uint BLEND_MULTIPLY = 3;

struct ParticleInterpolants
{
    float4 position : SV_Position;
    float3 world_position : TEXCOORD0;
    float2 uv : TEXCOORD1;
    float4 color : COLOR0;
    // 絵を分けたときの、コマの列と行。四角の中で変わらない。
    nointerpolation uint2 cell : TEXCOORD2;
};

ParticleInterpolants ParticleVS(uint id : SV_VertexID)
{
    // 2 つの三角形。x は右、y は上。
    static const float2 CORNERS[6] = {float2(-0.5, 0.5),  float2(0.5, 0.5), float2(-0.5, -0.5),
                                      float2(-0.5, -0.5), float2(0.5, 0.5), float2(0.5, -0.5)};
    ByteAddressBuffer ring = ResourceDescriptorHeap[frame_ring_index];
    const float4 right_projection = asfloat(ring.Load4(object_ring_offset + BATCH_CAMERA_RIGHT));
    const float4 up_minimum = asfloat(ring.Load4(object_ring_offset + BATCH_CAMERA_UP));
    const float maximum = asfloat(ring.Load(object_ring_offset + BATCH_MAX_SIZE));
    const uint particle_offset = ring.Load(object_ring_offset + BATCH_MAX_SIZE + 12) + (id / 6) * PARTICLE_STRIDE;
    const float4 position_width = asfloat(ring.Load4(particle_offset + PARTICLE_POSITION));
    const float4 rotation_height = asfloat(ring.Load4(particle_offset + PARTICLE_ROTATION));
    const float2 corner = CORNERS[id % 6];

    // ラスタライズの位置はジッタあり（不透明の深度とそろえる）。
    const float4x4 view_proj = LoadMatrix(ring, frame_ring_offset + FRAME_JITTERED_VIEW_PROJ);
    const float center_depth = mul(float4(position_width.xyz, 1.0), view_proj).w;
    // 画面での幅（画面の幅の割合）を、最小と最大の間に収める。幅だけで決め、高さにも同じ割合を掛ける。
    // 最小が最大より大きいときは、最大が勝つ。
    const float screen_width = abs(position_width.w) * right_projection.w / (2.0 * center_depth);
    float scale = 1.0;
    if (center_depth > 0.0 && screen_width > 0.0)
    {
        scale = min(max(screen_width, up_minimum.w), maximum) / screen_width;
    }
    // 符号の付いた幅と高さを掛ける（負なら絵が反転する）。反転は、回転より先。
    const float2 extent = corner * float2(position_width.w, rotation_height.w) * scale;
    const float sine = sin(rotation_height.x);
    const float cosine = cos(rotation_height.x);
    const float2 turned = float2(extent.x * cosine + extent.y * sine, -extent.x * sine + extent.y * cosine);
    const float3 world_position = position_width.xyz + right_projection.xyz * turned.x + up_minimum.xyz * turned.y;

    ParticleInterpolants output;
    output.position = mul(float4(world_position, 1.0), view_proj);
    output.world_position = world_position;
    // コマは左上が 0 で、右へ進み、次に下の行へ移る。
    const uint2 sheet = ring.Load2(object_ring_offset + BATCH_SHEET);
    const uint sheet_frame = (uint)rotation_height.z;
    output.cell = uint2(sheet_frame % sheet.x, sheet_frame / sheet.x);
    // 絵の左上が、四角の左上。分けていなければ、コマは絵の全体。
    output.uv = (float2(output.cell) + float2(corner.x + 0.5, 0.5 - corner.y)) / float2(sheet);
    output.color = asfloat(ring.Load4(particle_offset + PARTICLE_COLOR));
    return output;
}

// 絵を分けたコマの色。隣のコマの色を混ぜない。
float4 SampleCell(Texture2D<float4> base_texture, SamplerState linear_sampler, uint2 sheet, uint2 cell, float2 uv)
{
    if (sheet.x == 1 && sheet.y == 1)
    {
        return base_texture.Sample(linear_sampler, uv);
    }
    float2 size;
    base_texture.GetDimensions(size.x, size.y);
    // これより粗いミップでは、1 つのテクセルに 2 つのコマが入る。切り捨てるのは、小数のミップが 1 つ粗いミップも
    // 混ぜるため。
    const float2 cell_size = size / float2(sheet);
    const float short_side = min(cell_size.x, cell_size.y);
    const float coarsest = short_side < 1.0 ? 0.0 : floor(log2(short_side));
    const float lod = min(base_texture.CalculateLevelOfDetail(linear_sampler, uv), coarsest);
    // 線形の補間が読むテクセルを、コマの中に収める。粗い方のミップのテクセルの半分だけ、端から離す。
    const float2 margin = 0.5 * exp2(ceil(lod)) / size;
    const float2 low = float2(cell) / float2(sheet) + margin;
    const float2 high = float2(cell + 1) / float2(sheet) - margin;
    // コマが狭くて収まらなければ、コマの中心を読む。
    const float2 center = (low + high) * 0.5;
    const float2 inside = float2(low.x <= high.x ? clamp(uv.x, low.x, high.x) : center.x,
                                 low.y <= high.y ? clamp(uv.y, low.y, high.y) : center.y);
    return base_texture.SampleLevel(linear_sampler, inside, lod);
}

float4 ParticlePS(ParticleInterpolants input) : SV_Target
{
    ByteAddressBuffer ring = ResourceDescriptorHeap[frame_ring_index];
    const float4 base_color = asfloat(ring.Load4(object_ring_offset + BATCH_BASE_COLOR));
    const float3 emission = asfloat(ring.Load3(object_ring_offset + BATCH_EMISSION));
    const uint2 texture_blend = ring.Load2(object_ring_offset + BATCH_MAX_SIZE + 4);
    SamplerState linear_sampler = SamplerDescriptorHeap[ring.Load(frame_ring_offset + FRAME_CAMERA + 12)];
    Texture2D<float4> base_texture = ResourceDescriptorHeap[texture_blend.x];

    const float4 tinted = SampleCell(base_texture, linear_sampler, ring.Load2(object_ring_offset + BATCH_SHEET),
                                     input.cell, input.uv) *
                          base_color * input.color;
    const float alpha = saturate(tinted.a);
    // Emission には、粒の色も透明度も掛けない。
    const float3 color = tinted.rgb + emission;
    if (texture_blend.y == BLEND_MULTIPLY)
    {
        // 描く先に掛ける。透明度 0 なら 1（変えない）。
        // アルファには、描く先が残る割合を出す（Scene Color のアルファに掛かる。背景が残っている割合）。
        // 割合は色ごとに違うが、アルファは 1 つなので、3 色の平均で近似する。
        const float3 factor = lerp(float3(1.0, 1.0, 1.0), color, alpha);
        return float4(factor, saturate(dot(factor, float3(1.0, 1.0, 1.0) / 3.0)));
    }
    // 粒の色には、プリエクスポージャを掛けない（色 1 が、カメラの露出によらず画面の白になる）。
    // 散乱光は照明と同じ単位なので、プリエクスポージャを掛けてから足す。
    float3 scattering = float3(0.0, 0.0, 0.0);
    float transmittance = 1.0;
    if (aerial_perspective_index != AERIAL_PERSPECTIVE_NONE)
    {
        const float3 camera_position = asfloat(ring.Load3(frame_ring_offset + FRAME_CAMERA));
        const float2 screen_uv = input.position.xy * asfloat(ring.Load2(frame_ring_offset + FRAME_SCREEN + 8));
        const float4 aerial = SampleAerialPerspective(aerial_perspective_index, screen_uv,
                                                      distance(camera_position, input.world_position) * 0.001);
        scattering = aerial.rgb * GetPreExposure(ring.Load(frame_ring_offset + FRAME_EXPOSURE));
        transmittance = aerial.a;
    }
    // 散乱光には、どの重ね方でも透明度を掛ける（掛けないと、透明度 0 の所に四角が見える）。
    if (texture_blend.y == BLEND_PREMULTIPLY)
    {
        return float4(color * transmittance + scattering * alpha, alpha);
    }
    return float4((color * transmittance + scattering) * alpha, alpha);
}
