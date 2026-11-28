#ifndef SDENGINE_COLOR_LOOKUP_HLSLI
#define SDENGINE_COLOR_LOOKUP_HLSLI

// FR-PP-04: Color Lookup。sRGB のガンマ空間で、2D ストリップの LUT（幅 = dim * dim、高さ = dim。
// x = 青の段 * dim + 赤、y = 緑）を引く。CPU 側の基準は Tests の ApplyColorLookupReference。式を変えたら両方をそろえる。
// 読み込む側が、このファイルより前に float3 ColorLookupFetch(int2 texel) を定義する。

float3 ColorLookupLinearToSrgb(float3 value)
{
    return select(value <= 0.0031308, value * 12.92, 1.055 * pow(value, 1.0 / 2.4) - 0.055);
}

float3 ColorLookupSrgbToLinear(float3 value)
{
    return select(value <= 0.04045, value / 12.92, pow((value + 0.055) / 1.055, 2.4));
}

// 1 つの青の段の中を、赤と緑で双一次に引く。
float3 ColorLookupSlice(uint slice, float2 position, uint dim)
{
    const float limit = float(dim - 1);
    const float2 base = floor(position);
    const float2 fraction = position - base;
    const uint2 low = uint2(base);
    const uint2 high = uint2(min(base + 1.0, limit));
    const float3 a = ColorLookupFetch(int2(slice * dim + low.x, low.y));
    const float3 b = ColorLookupFetch(int2(slice * dim + high.x, low.y));
    const float3 c = ColorLookupFetch(int2(slice * dim + low.x, high.y));
    const float3 d = ColorLookupFetch(int2(slice * dim + high.x, high.y));
    return lerp(lerp(a, b, fraction.x), lerp(c, d, fraction.x), fraction.y);
}

// color は線形。結果も線形。contribution で元の色と混ぜる。
float3 ApplyColorLookup(float3 color, uint dim, float contribution)
{
    const float limit = float(dim - 1);
    const float3 position = saturate(ColorLookupLinearToSrgb(saturate(color))) * limit;
    const float blue_low = floor(position.z);
    const uint slice_low = uint(blue_low);
    const uint slice_high = uint(min(blue_low + 1.0, limit));
    const float3 graded = lerp(ColorLookupSlice(slice_low, position.xy, dim),
                               ColorLookupSlice(slice_high, position.xy, dim), position.z - blue_low);
    return lerp(saturate(color), ColorLookupSrgbToLinear(graded), contribution);
}

#endif
