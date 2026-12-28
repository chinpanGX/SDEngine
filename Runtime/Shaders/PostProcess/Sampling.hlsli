#ifndef SDENGINE_SAMPLING_HLSLI
#define SDENGINE_SAMPLING_HLSLI

// 静的サンプラーが無いので、Load で作る双線形補間（端はクランプ）。uv は 0〜1。
float4 SampleBilinear(Texture2D<float4> tex, float2 uv)
{
    uint width, height;
    tex.GetDimensions(width, height);
    const float2 size = float2(width, height);
    const float2 position = uv * size - 0.5;
    const float2 base = floor(position);
    const float2 f = position - base;
    const int2 maximum = int2(width - 1, height - 1);
    const int2 p0 = clamp(int2(base), int2(0, 0), maximum);
    const int2 p1 = clamp(int2(base) + 1, int2(0, 0), maximum);
    const float4 c00 = tex.Load(int3(p0.x, p0.y, 0));
    const float4 c10 = tex.Load(int3(p1.x, p0.y, 0));
    const float4 c01 = tex.Load(int3(p0.x, p1.y, 0));
    const float4 c11 = tex.Load(int3(p1.x, p1.y, 0));
    return lerp(lerp(c00, c10, f.x), lerp(c01, c11, f.x), f.y);
}

// 3 次 B スプラインのバイキュービック。重みは、B スプラインの基底の一般の式。隣り合う 2 つの重みを 1 回の双線形に
// まとめて、双線形 4 回で 4x4 を取る（Sigg と Hadwiger の Fast Third-Order Texture Filtering の手法。GPU Gems 2 の 20 章）。
float4 SampleBicubic(Texture2D<float4> tex, float2 uv)
{
    uint width, height;
    tex.GetDimensions(width, height);
    const float2 size = float2(width, height);
    const float2 position = uv * size - 0.5;
    const float2 base = floor(position);
    const float2 f = position - base;
    const float2 f2 = f * f;
    const float2 f3 = f2 * f;
    const float2 w0 = (1.0 - f) * (1.0 - f) * (1.0 - f) / 6.0;
    const float2 w1 = (3.0 * f3 - 6.0 * f2 + 4.0) / 6.0;
    const float2 w2 = (-3.0 * f3 + 3.0 * f2 + 3.0 * f + 1.0) / 6.0;
    const float2 w3 = f3 / 6.0;
    const float2 g0 = w0 + w1;
    const float2 g1 = w2 + w3;
    const float2 c0 = (base - 1.0 + w1 / g0 + 0.5) / size;
    const float2 c1 = (base + 1.0 + w3 / g1 + 0.5) / size;
    return g0.y * (g0.x * SampleBilinear(tex, float2(c0.x, c0.y)) + g1.x * SampleBilinear(tex, float2(c1.x, c0.y))) +
           g1.y * (g0.x * SampleBilinear(tex, float2(c0.x, c1.y)) + g1.x * SampleBilinear(tex, float2(c1.x, c1.y)));
}

#endif
