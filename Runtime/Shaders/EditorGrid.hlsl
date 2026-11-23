// Editor Overlay のグリッド（FR-SV-02）。y = 0 の XZ 平面に 1 m 間隔（10 m ごとに濃い線）で線を引き、カメラから遠いほど薄くする。
// 平面は、カメラの下を中心にした正方形（一辺 = 薄くなる距離の 2 倍）の 2 つの三角形。線は、ワールドの XZ 座標から
// ピクセルシェーダが求める（画面上で隣の線との間隔が狭すぎる線は、ちらつくので消す）。
//
// ルート定数（24 個の 32 ビット値）:
//   0 - 15: ViewProj（行優先の 4 行。行ベクトル: v * ViewProj）
//   16 - 18: カメラの位置   19: 薄くなる距離
//   20 - 23: 線の色（RGB と、線の濃さの上限）
cbuffer Constants : register(b0)
{
    float4 view_projection_row0;
    float4 view_projection_row1;
    float4 view_projection_row2;
    float4 view_projection_row3;
    float3 camera_position;
    float fade_distance;
    float4 line_color;
};

static const float GRID_LIFT = 0.002;

struct Interpolants
{
    float4 position : SV_Position;
    float3 world : TEXCOORD0;
};

Interpolants VSMain(uint id : SV_VertexID)
{
    // 2 つの三角形。
    static const float2 CORNERS[6] = {float2(-1, -1), float2(-1, 1), float2(1, -1),
                                      float2(1, -1),  float2(-1, 1), float2(1, 1)};
    const float2 corner = CORNERS[id];
    Interpolants output;
    output.world =
        float3(camera_position.x + corner.x * fade_distance, 0, camera_position.z + corner.y * fade_distance);
    const float4x4 view_projection =
        float4x4(view_projection_row0, view_projection_row1, view_projection_row2, view_projection_row3);
    // y = 0 の面（Plane など）と同じ深度になって、線が途切れて見えないように、描く位置だけ 2 mm 持ち上げる。
    output.position = mul(float4(output.world.x, GRID_LIFT, output.world.z, 1), view_projection);
    return output;
}

// coord は、線の間隔を 1 にした座標。整数のところが線の中心。返すのは、線の濃さ（0〜1。画素の幅で縁をぼかす）に、
// 線の間隔が狭すぎるときに薄くする係数を掛けたもの。
float GridLine(float2 coord)
{
    const float2 width = max(fwidth(coord), 1e-5);
    const float2 distance_to_line = abs(frac(coord - 0.5) - 0.5) / width;
    const float line_value = 1.0 - min(min(distance_to_line.x, distance_to_line.y), 1.0);
    // 隣の線との間隔は 1 / width 画素。3 画素より狭くなるにつれて消す。
    const float density = max(width.x, width.y);
    const float spacing_fade = 1.0 - saturate((density - 0.2) / 0.13);
    return line_value * spacing_fade;
}

float4 PSMain(Interpolants input) : SV_Target
{
    const float minor_line = GridLine(input.world.xz);
    const float major_line = GridLine(input.world.xz / 10.0);
    const float distance_from_camera = length(input.world - camera_position);
    const float fade = saturate(1.0 - distance_from_camera / fade_distance);
    const float alpha = max(minor_line * 0.35, major_line * 0.7) * fade * line_color.a;
    clip(alpha - (1.0 / 512.0));
    return float4(line_color.rgb, alpha);
}
