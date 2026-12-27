// Editor Overlay の Collider の線。頂点バッファは使わず、頂点を SV_VertexID から作る。
//
// 線分の両端の点（ワールドの位置。1 点は float 3 個の 12 バイト）は、アップロードのリングに並んでいる。
// 1 本の線分を、画素の太さの四角形 2 枚（6 頂点）にする。
//
// ルート定数（24 個の 32 ビット値）:
//   0 - 15: ワールドからクリップ空間への行列（行優先の 4 行。行ベクトル: v * m）
//   16 - 19: 色（RGB と不透明度）
//   20, 21: 描く先の幅と高さを、線の太さで割った値
//   22: リングの SRV の番号   23: リングの中の、点の列の先頭のオフセット（バイト）
cbuffer Constants : register(b0)
{
    float4 transform_row0;
    float4 transform_row1;
    float4 transform_row2;
    float4 transform_row3;
    float4 color;
    float2 scaled_viewport;
    uint ring_index;
    uint ring_offset;
};

// これより手前（w が小さい）の点は、線分を切る。
static const float NEAR_W = 0.001;
static const uint POINT_BYTES = 12;

float4 LoadClipPoint(uint point_index)
{
    const ByteAddressBuffer ring = ResourceDescriptorHeap[ring_index];
    const float3 position = asfloat(ring.Load3(ring_offset + point_index * POINT_BYTES));
    const float4x4 transform = float4x4(transform_row0, transform_row1, transform_row2, transform_row3);
    return mul(float4(position, 1), transform);
}

float4 VSLine(uint id : SV_VertexID) : SV_Position
{
    const uint segment = id / 6;
    const uint corner = id % 6;
    float4 ca = LoadClipPoint(segment * 2);
    float4 cb = LoadClipPoint(segment * 2 + 1);
    // 両端がカメラの後ろなら描かない（全部の頂点が同じ位置になり、捨てられる）。
    if (ca.w < NEAR_W && cb.w < NEAR_W)
    {
        return float4(0, 0, 0, 0);
    }
    // 片方がカメラの後ろなら、w = NEAR_W のところで切る。
    if (ca.w < NEAR_W)
    {
        ca = lerp(ca, cb, (NEAR_W - ca.w) / (cb.w - ca.w));
    }
    else if (cb.w < NEAR_W)
    {
        cb = lerp(cb, ca, (NEAR_W - cb.w) / (ca.w - cb.w));
    }

    // 画面上の向きと、それに垂直な向き。縦と横の画素の数が違うので、NDC の差に描く先の大きさを掛けて求める。
    float2 direction = (cb.xy / cb.w - ca.xy / ca.w) * scaled_viewport;
    const float direction_length = length(direction);
    direction = direction_length > 1e-4 ? direction / direction_length : float2(1, 0);
    const float2 normal = float2(-direction.y, direction.x);

    const bool at_b = (corner == 2 || corner == 3 || corner == 5);
    const float side = (corner == 0 || corner == 2 || corner == 3) ? -1.0 : 1.0;
    const float4 clip = at_b ? cb : ca;
    // 線の太さの半分だけ、垂直に広げる（w を掛けて、割ったあとに効かせる）。
    const float2 offset = normal * side / scaled_viewport;
    return float4(clip.xy + offset * clip.w, clip.z, clip.w);
}

float4 PSLine() : SV_Target
{
    return color;
}
