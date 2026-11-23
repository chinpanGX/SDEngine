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

#endif
