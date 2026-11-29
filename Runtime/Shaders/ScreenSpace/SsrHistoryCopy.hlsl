// AA が TAA でないフレームに、Scene Color を前のフレームの色（SSR の履歴）として写す。
// アルファには、TAA と同じく、書いたときの露出の係数を入れる（SSR が今の露出に直すため）。
//
// ルート定数: 0 リングの番号  1 フレームの定数のオフセット  2 Scene Color の SRV
#include "../Exposure.hlsli"

cbuffer SsrHistoryCopyConstants : register(b0)
{
    uint frame_ring_index;
    uint frame_ring_offset;
    uint scene_color_index;
};

static const uint FRAME_EXPOSURE = 236;

float4 VSMain(uint id : SV_VertexID) : SV_Position
{
    const float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float4 PSMain(float4 position : SV_Position) : SV_Target
{
    Texture2D<float4> scene_color = ResourceDescriptorHeap[scene_color_index];
    ByteAddressBuffer ring = ResourceDescriptorHeap[frame_ring_index];
    const float exposure = GetPreExposure(ring.Load(frame_ring_offset + FRAME_EXPOSURE));
    return float4(scene_color.Load(int3(position.xy, 0)).rgb, exposure);
}
