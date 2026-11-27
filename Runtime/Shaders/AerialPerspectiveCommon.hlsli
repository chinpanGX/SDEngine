// 空気遠近（Aerial Perspective。FR-TOD-04）の 3D LUT の引き方。不透明への適用（AerialPerspective.hlsl）、
// 透明（Transparent.hlsl）、テストの読み戻し（AerialPerspectiveReadback.hlsl）が、同じ関数を使う。
// 参考: Hillaire 2020 "A Scalable and Production Ready Sky and Atmosphere Rendering Technique" のカメラ空間の LUT。
//
// LUT は RWStructuredBuffer<float4>（32 x 32 x 32。RGB が散乱光、A が平均透過率）。x と y は画面の UV、
// 枚 k は、カメラから (k + 1) km までを積分した値。添字は (k * 32 + y) * 32 + x。
#ifndef AERIAL_PERSPECTIVE_COMMON_HLSLI
#define AERIAL_PERSPECTIVE_COMMON_HLSLI

// RenderPipeline/AerialPerspectiveLut.h の AerialPerspectiveSettings と同じにする。
static const uint AERIAL_PERSPECTIVE_SIZE = 32;
static const uint AERIAL_PERSPECTIVE_SLICE_COUNT = 32;
static const float AERIAL_PERSPECTIVE_MAX_DISTANCE_KM = 32.0;
// LUT が無い（空気遠近を掛けない）ときに、LUT の番号の代わりに渡す値。AerialPerspectiveSettings::NO_LUT と同じ。
static const uint AERIAL_PERSPECTIVE_NONE = 0xFFFFFFFF;

// 1 枚を、画面の UV で双線形に引く。枚 -1 は、カメラの位置（散乱光 0、透過率 1）。
float4 LoadAerialPerspectiveSlice(RWStructuredBuffer<float4> lut, float2 uv, int slice)
{
    if (slice < 0)
    {
        return float4(0, 0, 0, 1);
    }
    const float limit = float(AERIAL_PERSPECTIVE_SIZE - 1);
    const float2 texel = clamp(uv * float(AERIAL_PERSPECTIVE_SIZE) - 0.5, 0.0, limit);
    const uint2 p0 = uint2(texel);
    const uint2 p1 = min(p0 + 1, AERIAL_PERSPECTIVE_SIZE - 1);
    const float2 f = texel - float2(p0);
    const uint base = uint(slice) * AERIAL_PERSPECTIVE_SIZE * AERIAL_PERSPECTIVE_SIZE;
    const float4 v00 = lut[base + p0.y * AERIAL_PERSPECTIVE_SIZE + p0.x];
    const float4 v10 = lut[base + p0.y * AERIAL_PERSPECTIVE_SIZE + p1.x];
    const float4 v01 = lut[base + p1.y * AERIAL_PERSPECTIVE_SIZE + p0.x];
    const float4 v11 = lut[base + p1.y * AERIAL_PERSPECTIVE_SIZE + p1.x];
    return lerp(lerp(v00, v10, f.x), lerp(v01, v11, f.x), f.y);
}

// 画面の UV と、カメラからの距離（km）から、散乱光（RGB）と平均透過率（A）を引く。32 km より先は、最後の枚の値。
float4 SampleAerialPerspective(uint lut_index, float2 uv, float distance_km)
{
    RWStructuredBuffer<float4> lut = ResourceDescriptorHeap[lut_index];
    const float slices = float(AERIAL_PERSPECTIVE_SLICE_COUNT);
    const float position = clamp(distance_km * slices / AERIAL_PERSPECTIVE_MAX_DISTANCE_KM, 0.0, slices) - 1.0;
    const float lower = floor(position);
    const int slice0 = int(lower);
    const int slice1 = min(slice0 + 1, int(AERIAL_PERSPECTIVE_SLICE_COUNT) - 1);
    return lerp(LoadAerialPerspectiveSlice(lut, uv, slice0), LoadAerialPerspectiveSlice(lut, uv, slice1),
                position - lower);
}

// 色に空気遠近を掛ける（色 x 透過率 + 散乱光）。distance_m は、カメラからの距離（m）。
float3 ApplyAerialPerspective(float3 color, uint lut_index, float2 uv, float distance_m)
{
    const float4 aerial = SampleAerialPerspective(lut_index, uv, distance_m * 0.001);
    return color * aerial.a + aerial.rgb;
}

#endif
