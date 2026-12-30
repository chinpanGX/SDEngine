// ID バッファのアイコンと、World Space の UI。どちらも、エンティティの番号を書く。
// アイコンは、Editor Overlay のアイコンと同じ位置と大きさの四角。ワールドの位置を投影した点（クリップ空間の x、y、
// 深度 z）を中心にした、画面上で一定の大きさ。深度を持つので、手前のメッシュに隠れたアイコンは選べない。
// World Space の UI は、クリップ空間の 3 点を受け取る三角形 1 つ。深度は比べるだけで書かない。
//
// ルート定数（24 個の 32 ビット値）:
//   アイコン（VSMain）   0 - 2: 中心（NDC の x、y と深度 z）   3: 四角の半分の幅（NDC）   4: 四角の半分の高さ（NDC）
//   UI（VSUiMain）       0 - 4: 使わない   8 - 19: 3 点のクリップ空間の x、y、z、w（1 点 4 個ずつ）
//   共通                 5: エンティティの番号   6 - 7、20 - 23: 空き
cbuffer Constants : register(b0)
{
    float3 center;
    float half_width;
    float half_height;
    uint entity_id;
    uint2 unused;
    float4 ui_points[3];
};

float4 VSMain(uint id : SV_VertexID) : SV_Position
{
    // 2 つの三角形（0 1 2、2 1 3）で四角を作る。角は、0: 左上、1: 右上、2: 左下、3: 右下。
    static const uint CORNERS[6] = {0, 1, 2, 2, 1, 3};
    const uint corner = CORNERS[id];
    const float2 offset = float2((corner & 1) ? 1.0 : -1.0, (corner & 2) ? -1.0 : 1.0);
    return float4(center.x + offset.x * half_width, center.y + offset.y * half_height, center.z, 1.0);
}

float4 VSUiMain(uint id : SV_VertexID) : SV_Position
{
    return ui_points[id];
}

uint PSMain(float4 position : SV_Position) : SV_Target
{
    return entity_id;
}
