// Editor Overlay の Local Volume のギズモ（FR-SV-07）。頂点バッファは使わず、頂点を SV_VertexID から作る。
//
// 単位形状（Box は [-1, 1] の立方体、Sphere は半径 1 の球）を、mvp（半分の大きさ、中心、ワールド行列、ViewProj を
// 掛けた行列）でクリップ空間へ送る。ブレンド距離の範囲も、同じ形状を大きさだけ変えて描く。
//
// ルート定数（24 個の 32 ビット値）:
//   0 - 15: 単位形状からクリップ空間への行列（行優先の 4 行。行ベクトル: v * mvp）
//   16 - 19: 色（RGB と不透明度）
//   20, 21: 描く先の幅と高さ（画素）   22: 線の太さ（画素）
//   23: 形（0 = Box、1 = Sphere）+ 2 * 破線（0 = 実線、1 = 破線）
//
// 線（VSLine）: 1 本の線分を、画素の太さの四角形 2 枚（6 頂点）にする。Box は 12 本、Sphere は 3 つの大円（各 64 本）。
// 面（VSFill）: Box は 6 面（36 頂点）、Sphere は緯度 8 x 経度 16 の球（768 頂点）。裏面は捨てる。
cbuffer Constants : register(b0)
{
    float4 mvp_row0;
    float4 mvp_row1;
    float4 mvp_row2;
    float4 mvp_row3;
    float4 color;
    float2 viewport;
    float line_width;
    float mode;
};

static const float PI = 3.14159265358979;
static const uint CIRCLE_SEGMENTS = 64;
static const uint SPHERE_LATITUDES = 8;
static const uint SPHERE_LONGITUDES = 16;
// 破線の周期（u の単位）。半分が線、半分が空き。
static const float DASH_PERIOD = 4.0;
// これより手前（w が小さい）の点は、線分を切る。
static const float NEAR_W = 0.001;

float4 Transform(float3 position)
{
    const float4x4 mvp = float4x4(mvp_row0, mvp_row1, mvp_row2, mvp_row3);
    return mul(float4(position, 1), mvp);
}

// 線分の端点（単位形状の座標）と、破線の座標 u。
void LineEnds(uint segment, bool sphere, out float3 a, out float3 b, out float ua, out float ub)
{
    if (!sphere)
    {
        // 立方体の 12 辺: 4 本ずつ X、Y、Z に平行。
        const uint axis = segment / 4;
        const uint corner = segment % 4;
        const float s0 = (corner & 1) ? 1.0 : -1.0;
        const float s1 = (corner & 2) ? 1.0 : -1.0;
        float3 start;
        float3 end;
        if (axis == 0)
        {
            start = float3(-1, s0, s1);
            end = float3(1, s0, s1);
        }
        else if (axis == 1)
        {
            start = float3(s0, -1, s1);
            end = float3(s0, 1, s1);
        }
        else
        {
            start = float3(s0, s1, -1);
            end = float3(s0, s1, 1);
        }
        a = start;
        b = end;
        ua = 0;
        ub = 16;
    }
    else
    {
        const uint circle = segment / CIRCLE_SEGMENTS;
        const uint step = segment % CIRCLE_SEGMENTS;
        const float angle_a = 2.0 * PI * step / CIRCLE_SEGMENTS;
        const float angle_b = 2.0 * PI * (step + 1) / CIRCLE_SEGMENTS;
        const float2 pa = float2(cos(angle_a), sin(angle_a));
        const float2 pb = float2(cos(angle_b), sin(angle_b));
        if (circle == 0)
        {
            a = float3(pa, 0);
            b = float3(pb, 0);
        }
        else if (circle == 1)
        {
            a = float3(0, pa);
            b = float3(0, pb);
        }
        else
        {
            a = float3(pa.x, 0, pa.y);
            b = float3(pb.x, 0, pb.y);
        }
        ua = step;
        ub = step + 1;
    }
}

struct LineInterpolants
{
    float4 position : SV_Position;
    float u : TEXCOORD0;
};

LineInterpolants VSLine(uint id : SV_VertexID)
{
    const uint segment = id / 6;
    const uint corner = id % 6;
    float3 a;
    float3 b;
    float ua;
    float ub;
    LineEnds(segment, mode >= 0.5 && fmod(mode, 2.0) >= 0.5, a, b, ua, ub);

    float4 ca = Transform(a);
    float4 cb = Transform(b);
    LineInterpolants output;
    output.u = 0;
    output.position = float4(0, 0, 0, 0);
    // 両端がカメラの後ろなら描かない（全部の頂点が同じ位置になり、捨てられる）。
    if (ca.w < NEAR_W && cb.w < NEAR_W)
    {
        return output;
    }
    // 片方がカメラの後ろなら、w = NEAR_W のところで切る。
    float ua_clipped = ua;
    float ub_clipped = ub;
    if (ca.w < NEAR_W)
    {
        const float t = (NEAR_W - ca.w) / (cb.w - ca.w);
        ca = lerp(ca, cb, t);
        ua_clipped = lerp(ua, ub, t);
    }
    else if (cb.w < NEAR_W)
    {
        const float t = (NEAR_W - cb.w) / (ca.w - cb.w);
        cb = lerp(cb, ca, t);
        ub_clipped = lerp(ub, ua, t);
    }

    // 画面上の向きと、それに垂直な向き（画素）。
    const float2 screen_a = ca.xy / ca.w * viewport * 0.5;
    const float2 screen_b = cb.xy / cb.w * viewport * 0.5;
    float2 direction = screen_b - screen_a;
    const float length_pixels = length(direction);
    direction = length_pixels > 1e-4 ? direction / length_pixels : float2(1, 0);
    const float2 normal = float2(-direction.y, direction.x);

    const bool at_b = (corner == 2 || corner == 3 || corner == 5);
    const float side = (corner == 0 || corner == 2 || corner == 3) ? -1.0 : 1.0;
    const float4 clip = at_b ? cb : ca;
    // 線の太さの半分だけ、垂直に広げる（画素 -> NDC は 2 / viewport。w を掛けて、割ったあとに効かせる）。
    const float2 offset = normal * side * (line_width * 0.5) * 2.0 / viewport;
    output.position = float4(clip.xy + offset * clip.w, clip.z, clip.w);
    output.u = at_b ? ub_clipped : ua_clipped;
    return output;
}

float4 PSLine(LineInterpolants input) : SV_Target
{
    if (mode >= 2.0 && frac(input.u / DASH_PERIOD) >= 0.5)
    {
        discard;
    }
    return color;
}

float4 VSFill(uint id : SV_VertexID) : SV_Position
{
    const uint tri_index = id / 3;
    const uint vertex = id % 3;
    // 1 枚の四角形（2 つの三角形）の 6 頂点の中の位置。
    static const uint QUAD_CORNERS[6] = {0, 2, 1, 0, 3, 2};
    float3 position;
    if (mode < 0.5)
    {
        const uint face = tri_index / 2;
        const uint corner = QUAD_CORNERS[(tri_index % 2) * 3 + vertex];
        static const float2 UV[4] = {float2(-1, -1), float2(1, -1), float2(1, 1), float2(-1, 1)};
        const uint axis = face / 2;
        const float sign_value = (face % 2) ? 1.0 : -1.0;
        float2 uv = UV[corner];
        // 同じ並びで両側の面を描くと巻き順が同じになり、片方が内向きになる。+側は u と v を入れ替えて逆にし、6 面とも
        // 外向きにする。
        if (sign_value > 0.0)
        {
            uv = uv.yx;
        }
        // 軸を (axis, b, c) の巡回の並びにして、外側から見て同じ向きの面にする。
        float3 p;
        p[axis] = sign_value;
        p[(axis + 1) % 3] = uv.x;
        p[(axis + 2) % 3] = uv.y;
        position = p;
    }
    else
    {
        const uint quad = tri_index / 2;
        const uint corner = QUAD_CORNERS[(tri_index % 2) * 3 + vertex];
        const uint latitude = quad / SPHERE_LONGITUDES;
        const uint longitude = quad % SPHERE_LONGITUDES;
        const uint lat = latitude + ((corner == 2 || corner == 3) ? 1 : 0);
        const uint lon = longitude + ((corner == 1 || corner == 2) ? 1 : 0);
        const float theta = PI * lat / SPHERE_LATITUDES;
        const float phi = 2.0 * PI * lon / SPHERE_LONGITUDES;
        position = float3(sin(theta) * cos(phi), cos(theta), sin(theta) * sin(phi));
    }
    return Transform(position);
}

float4 PSFill() : SV_Target
{
    return color;
}
