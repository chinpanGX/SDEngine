// 影の深度を描く（FR-RND-04）。不透明のメッシュの位置を、リングの中の行列（ルート定数 3 のバイトオフセット）で
// 影のクリップ空間へ写す。Normal Bias は、頂点を法線の逆向き（内向き）へ normal_scale（Point と Spot は、ライトからの距離を掛ける）だけ
// ずらして掛ける。出典: Unity URP 17 の Shadows.hlsl の ApplyShadowBias は、影を描く側で positionWS += normalWS * shadowBias.y
// とし、ShadowUtils.GetShadowBias が normal bias を負の値で渡すので、実質は内向きになる。Normal Bias を大きくするほど
// 受け手の面から離れ、アクネが減る。Unity は depth bias もワールドで光の向きにずらすが、ここではラスタライザの
// 深度バイアスで近似する（ShadowConstants.h）。Depth Bias は PSO のラスタライザの深度バイアス。
// ピクセルシェーダは何もしない。
cbuffer ShadowCasterConstants : register(b0)
{
    uint vertex_buffer_index;
    uint index_buffer_index;
    uint ring_index;
    uint matrix_offset;
    uint object_offset;
    float normal_scale;
    float3 light_position;
    uint is_punctual;
};

float4 VSMain(uint id : SV_VertexID) : SV_Position
{
    ByteAddressBuffer vertices = ResourceDescriptorHeap[vertex_buffer_index];
    ByteAddressBuffer indices = ResourceDescriptorHeap[index_buffer_index];
    ByteAddressBuffer ring = ResourceDescriptorHeap[ring_index];
    const uint vertex_offset = indices.Load(id * 4) * 32;
    const float3 position = asfloat(vertices.Load3(vertex_offset));
    const float4 v = float4(position, 1.0);
    const float4 row0 = asfloat(ring.Load4(object_offset));
    const float4 row1 = asfloat(ring.Load4(object_offset + 16));
    const float4 row2 = asfloat(ring.Load4(object_offset + 32));
    float3 world = float3(dot(v, row0), dot(v, row1), dot(v, row2));
    const float3 local_normal = asfloat(vertices.Load3(vertex_offset + 12));
    const float3 normal =
        normalize(float3(dot(local_normal, row0.xyz), dot(local_normal, row1.xyz), dot(local_normal, row2.xyz)));
    const float scale = is_punctual != 0 ? normal_scale * length(world - light_position) : normal_scale;
    world -= normal * scale;
    const float4x4 view_projection =
        float4x4(asfloat(ring.Load4(matrix_offset)), asfloat(ring.Load4(matrix_offset + 16)),
                 asfloat(ring.Load4(matrix_offset + 32)), asfloat(ring.Load4(matrix_offset + 48)));
    return mul(float4(world, 1.0), view_projection);
}

void PSMain()
{
}
