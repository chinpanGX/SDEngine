// Gaussian の被写界深度。奥だけをぼかす。自前の設計（出典のコードは無い）。
// 段: 半分の解像度で、色と「奥のぼけの割合」を作る。横と縦に分けたガウスでぼかす。元の解像度で、割合で混ぜる。
// 割合は、アルファで次の段へ渡す。

#include "Sampling.hlsli"

cbuffer DepthOfFieldGaussianConstants : register(b0)
{
    uint source_index;  // 読む色
    uint depth_index;   // Reverse-Z
    uint blur_index;    // Composite が読む、ぼかした色
    uint source_width;  // 読む色の大きさ
    uint source_height;
    float camera_near;
    float camera_far;
    float coc_start;
    float coc_end;
    float max_radius;   // ぼかしの半径の倍率
    uint high_quality;  // 1 なら Composite が双三次で引く
};

// 9 点のガウスを、双線形の 5 回で引く。重みは二項係数の 12 段目から、外の 2 つずつを捨てた
// 66、220、495、792、924、792、495、220、66（合計 4070）。
// 隣り合う 2 点（792 と 495、220 と 66）は、重みの比の位置を 1 回引くと、2 点分になる。
static const float BINOMIAL_TOTAL = 4070.0;
static const float PAIR_INNER = 792.0 + 495.0;
static const float PAIR_OUTER = 220.0 + 66.0;
static const float TAP_OFFSET_INNER = (1.0 * 792.0 + 2.0 * 495.0) / PAIR_INNER;
static const float TAP_OFFSET_OUTER = (3.0 * 220.0 + 4.0 * 66.0) / PAIR_OUTER;
static const int TAP_COUNT = 5;
static const float TAP_OFFSETS[TAP_COUNT] = {-TAP_OFFSET_OUTER, -TAP_OFFSET_INNER, 0.0, TAP_OFFSET_INNER,
                                             TAP_OFFSET_OUTER};
static const float TAP_WEIGHTS[TAP_COUNT] = {PAIR_OUTER / BINOMIAL_TOTAL, PAIR_INNER / BINOMIAL_TOTAL,
                                             924.0 / BINOMIAL_TOTAL, PAIR_INNER / BINOMIAL_TOTAL,
                                             PAIR_OUTER / BINOMIAL_TOTAL};

float4 VSMain(uint id : SV_VertexID, out float2 uv : TEXCOORD0) : SV_Position
{
    uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

// 奥のぼけの割合。カメラからの距離が Start で 0、End で 1。
float FarBlurAmount(float device_depth)
{
    float eye = camera_near * camera_far / (camera_near + device_depth * (camera_far - camera_near));
    return saturate((eye - coc_start) / max(coc_end - coc_start, 1e-4));
}

float4 PrefilterPS(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> source = ResourceDescriptorHeap[source_index];
    Texture2D<float> depth_texture = ResourceDescriptorHeap[depth_index];
    // 割合は、この画素が覆う元の 2x2 画素の平均にする。
    int2 first = int2(position.xy) * 2;
    int2 limit = int2(source_width, source_height) - 1;
    float amount = 0.0;
    [unroll] for (int i = 0; i < 4; ++i)
    {
        amount += 0.25 * FarBlurAmount(depth_texture.Load(int3(min(first + int2(i & 1, i >> 1), limit), 0)));
    }
    return float4(SampleBilinear(source, uv).rgb, amount);
}

// axis の向きの 1 次元のガウス。広さは、中心の画素の割合に比例する。
float4 BlurAlong(float2 axis, float4 position, float2 uv)
{
    Texture2D<float4> source = ResourceDescriptorHeap[source_index];
    float amount = source.Load(int3(int2(position.xy), 0)).a;
    float2 texel_step = axis / float2(source_width, source_height) * (amount * max_radius);
    float3 color_sum = float3(0.0, 0.0, 0.0);
    float weight_sum = 0.0;
    [unroll] for (int i = 0; i < TAP_COUNT; ++i)
    {
        float4 tap = SampleBilinear(source, uv + TAP_OFFSETS[i] * texel_step);
        // ピントの合った画素（割合が小さい）は軽くして、手前の物の色が奥のぼけににじむのを抑える。
        float weight = TAP_WEIGHTS[i] * max(tap.a, 1e-3);
        color_sum += tap.rgb * weight;
        weight_sum += weight;
    }
    return float4(color_sum / weight_sum, amount);
}

float4 BlurHorizontalPS(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    return BlurAlong(float2(1.0, 0.0), position, uv);
}

float4 BlurVerticalPS(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    return BlurAlong(float2(0.0, 1.0), position, uv);
}

float4 CompositePS(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> source = ResourceDescriptorHeap[source_index];
    Texture2D<float> depth_texture = ResourceDescriptorHeap[depth_index];
    Texture2D<float4> blur = ResourceDescriptorHeap[blur_index];
    int2 pixel = int2(position.xy);
    float4 sharp = source.Load(int3(pixel, 0));
    // 割合は、元の解像度の深度から作り直す。半分の解像度の割合を使うと、輪郭がにじむ。
    float amount = FarBlurAmount(depth_texture.Load(int3(pixel, 0)));
    if (amount <= 0.0)
    {
        return sharp;
    }
    float3 blurred = high_quality != 0 ? SampleBicubic(blur, uv).rgb : SampleBilinear(blur, uv).rgb;
    return float4(lerp(sharp.rgb, blurred, amount), sharp.a);
}
