// 深度のピラミッド（HZB）の 1 段を作る。出力の 1 画素は、入力の 2x2 の最大（Reverse-Z なので最も近い深度）。
// 入力の大きさが奇数なら、出力の端の画素は入力の範囲の外を読まない（端の画素を重ねて読む）。
//
// ルート定数: 0 入力の SRV（.r を深度として読む）  1-2 入力の幅と高さ

cbuffer DepthPyramidConstants : register(b0)
{
    uint input_index;
    uint input_width;
    uint input_height;
};

float4 VSMain(uint id : SV_VertexID) : SV_Position
{
    const float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float PSMain(float4 position : SV_Position) : SV_Target
{
    Texture2D<float4> input = ResourceDescriptorHeap[input_index];
    const uint2 base = uint2(position.xy) * 2;
    const uint2 last = uint2(input_width - 1, input_height - 1);
    const float a = input.Load(int3(min(base, last), 0)).r;
    const float b = input.Load(int3(min(base + uint2(1, 0), last), 0)).r;
    const float c = input.Load(int3(min(base + uint2(0, 1), last), 0)).r;
    const float d = input.Load(int3(min(base + uint2(1, 1), last), 0)).r;
    return max(max(a, b), max(c, d));
}
