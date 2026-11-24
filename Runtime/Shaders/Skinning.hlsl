// スキニング（FR-TOON-05）。頂点 1 つを 1 スレッドが受け持ち、ボーンの行列（アップロードのリング上。行ベクトル、
// 行優先）で位置と法線を変形して、Asset::Vertex と同じ並び（32 バイト）の出力へ書く。UV はそのまま写す。
// 法線は行列の左上 3x3 で変形して正規化する（非一様なスケールは扱わない）。
//
// ルート定数: 0 バインド姿勢の頂点の SRV  1 JOINTS/WEIGHTS（24 バイト）の SRV  2 出力の UAV  3 頂点の数
//             4 リングの SRV  5 ボーンの行列のバイトオフセット  6 ボーンの数
cbuffer SkinConstants : register(b0)
{
    uint bind_index;
    uint skin_index;
    uint output_index;
    uint vertex_count;
    uint ring_index;
    uint bones_offset;
    uint bone_count;
};

static const uint VERTEX_STRIDE = 32;
static const uint SKIN_STRIDE = 24;

float4x4 LoadBone(ByteAddressBuffer ring, uint bone)
{
    const uint base = bones_offset + bone * 64;
    return float4x4(asfloat(ring.Load4(base)), asfloat(ring.Load4(base + 16)), asfloat(ring.Load4(base + 32)),
                    asfloat(ring.Load4(base + 48)));
}

[numthreads(64, 1, 1)] void CSMain(uint3 id : SV_DispatchThreadID)
{
    const uint vertex = id.x;
    if (vertex >= vertex_count)
    {
        return;
    }
    ByteAddressBuffer bind = ResourceDescriptorHeap[bind_index];
    ByteAddressBuffer skin = ResourceDescriptorHeap[skin_index];
    ByteAddressBuffer ring = ResourceDescriptorHeap[ring_index];
    RWByteAddressBuffer output = ResourceDescriptorHeap[output_index];

    const uint vbase = vertex * VERTEX_STRIDE;
    const float3 position = asfloat(bind.Load3(vbase));
    const float3 normal = asfloat(bind.Load3(vbase + 12));
    const uint2 uv = bind.Load2(vbase + 24);

    const uint sbase = vertex * SKIN_STRIDE;
    const uint2 packed_joints = skin.Load2(sbase);
    const float4 weights = asfloat(skin.Load4(sbase + 8));
    const uint joints[4] = {packed_joints.x & 0xFFFF, packed_joints.x >> 16, packed_joints.y & 0xFFFF,
                            packed_joints.y >> 16};

    float3 skinned_position = 0;
    float3 skinned_normal = 0;
    [unroll] for (uint i = 0; i < 4; ++i)
    {
        const float weight = weights[i];
        if (weight > 0.0 && joints[i] < bone_count)
        {
            const float4x4 bone = LoadBone(ring, joints[i]);
            skinned_position += weight * mul(float4(position, 1), bone).xyz;
            skinned_normal += weight * mul(float4(normal, 0), bone).xyz;
        }
    }
    const float normal_length = length(skinned_normal);
    skinned_normal = normal_length > 0.0 ? skinned_normal / normal_length : normal;

    output.Store3(vbase, asuint(skinned_position));
    output.Store3(vbase + 12, asuint(skinned_normal));
    output.Store2(vbase + 24, uv);
}
