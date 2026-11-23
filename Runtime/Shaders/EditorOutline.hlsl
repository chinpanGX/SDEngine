// Editor Overlay の選択アウトライン（FR-SV-02）。選んだメッシュを白で塗ったマスク（EditorMesh.hlsl の MaskPSMain）から、
// 輪郭の外側 1 画素（マスクが 0 で、上下左右と斜めの 8 近傍のどれかがマスク内の画素）を、指定色で塗る。
// ほかの画素は何も書かない（discard）。画面全体を 1 つの三角形で覆う。
//
// ルート定数（24 個の 32 ビット値）:
//   0: マスク（Texture2D）の番号   1 - 3: 空き
//   4 - 7: 輪郭の色（RGBA。描く先の形式に合わせて、呼び出し側が変換する）
cbuffer Constants : register(b0)
{
    uint mask_index;
    uint3 unused;
    float4 outline_color;
};

float4 VSMain(uint id : SV_VertexID) : SV_Position
{
    // 画面を覆う大きな三角形（0, 0）、（2, 0）、（0, 2）を、クリップ空間に写す。
    const float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0, 1);
}

float4 PSMain(float4 position : SV_Position) : SV_Target
{
    Texture2D<float4> mask = ResourceDescriptorHeap[mask_index];
    const int2 pixel = int2(position.xy);
    if (mask.Load(int3(pixel, 0)).a > 0.5)
    {
        discard;
    }
    // 範囲の外の Load は 0 を返す。
    float neighbors = 0;
    [unroll] for (int y = -1; y <= 1; ++y)
    {
        [unroll] for (int x = -1; x <= 1; ++x)
        {
            neighbors = max(neighbors, mask.Load(int3(pixel + int2(x, y), 0)).a);
        }
    }
    if (neighbors <= 0.5)
    {
        discard;
    }
    return outline_color;
}
