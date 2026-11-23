// 影の深度を描く（FR-RND-04）。不透明のメッシュの位置を、リングの中の行列（ルート定数 3 のバイトオフセット）で
// 影のクリップ空間へ写す。バイアスは受け手の側で掛けるので、ここでは掛けない。ピクセルシェーダは何もしない。
cbuffer ShadowCasterConstants : register(b0)
{
    uint vertex_buffer_index;
    uint index_buffer_index;
    uint ring_index;
    uint matrix_offset;
    uint object_offset;
};

float4 VSMain(uint id : SV_VertexID) : SV_Position
{
    ByteAddressBuffer vertices = ResourceDescriptorHeap[vertex_buffer_index];
    ByteAddressBuffer indices = ResourceDescriptorHeap[index_buffer_index];
    ByteAddressBuffer ring = ResourceDescriptorHeap[ring_index];
    const uint vertex_offset = indices.Load(id * 4) * 32;
    const float3 position = asfloat(vertices.Load3(vertex_offset));
    const float4 v = float4(position, 1.0);
    const float3 world = float3(dot(v, asfloat(ring.Load4(object_offset))), dot(v, asfloat(ring.Load4(object_offset + 16))),
                                dot(v, asfloat(ring.Load4(object_offset + 32))));
    const float4x4 view_projection =
        float4x4(asfloat(ring.Load4(matrix_offset)), asfloat(ring.Load4(matrix_offset + 16)),
                 asfloat(ring.Load4(matrix_offset + 32)), asfloat(ring.Load4(matrix_offset + 48)));
    return mul(float4(world, 1.0), view_projection);
}

void PSMain()
{
}
