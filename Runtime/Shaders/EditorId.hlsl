// ID バッファのアイコン（FR-SV-04。Editor Overlay のアイコンと同じ位置と大きさの四角に、エンティティの番号を書く）。
// 四角は、ワールドの位置を投影した点（クリップ空間の x、y、深度 z）を中心にした、画面上で一定の大きさ。
// 深度を持つので、手前のメッシュに隠れたアイコンは選べない（アイコンは、メッシュの ID と同じ深度で競う）。
//
// ルート定数（24 個の 32 ビット値）:
//   0 - 2: 中心（NDC の x、y と深度 z）   3: 四角の半分の幅（NDC）
//   4: 四角の半分の高さ（NDC）   5: エンティティの番号   6 - 7: 空き
cbuffer Constants : register(b0)
{
    float3 center;
    float half_width;
    float half_height;
    uint entity_id;
    uint2 unused;
};

float4 VSMain(uint id : SV_VertexID) : SV_Position
{
    // 2 つの三角形（0 1 2、2 1 3）で四角を作る。角は、0: 左上、1: 右上、2: 左下、3: 右下。
    static const uint CORNERS[6] = {0, 1, 2, 2, 1, 3};
    const uint corner = CORNERS[id];
    const float2 offset = float2((corner & 1) ? 1.0 : -1.0, (corner & 2) ? -1.0 : 1.0);
    return float4(center.x + offset.x * half_width, center.y + offset.y * half_height, center.z, 1.0);
}

uint PSMain(float4 position : SV_Position) : SV_Target
{
    return entity_id;
}
