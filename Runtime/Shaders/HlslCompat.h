// C++ で共通ヘッダ（MToonShading.h）を読むための、HLSL の型と組み込み関数の最小の写し（FR-TOON-02、Q-TOON-06）。
// float の計算を HLSL と同じ順に書く。MToonShading.h が __HLSL_VERSION の無いときだけ読む。
#ifndef SDENGINE_HLSL_COMPAT_H
#define SDENGINE_HLSL_COMPAT_H

#include <algorithm>
#include <cmath>

struct float3
{
    float x = 0;
    float y = 0;
    float z = 0;
};

// PostProcess/ScreenSpaceLensFlare.h が使う（成分ごとに計算するので、演算子は持たない）。
struct float2
{
    float x = 0;
    float y = 0;
};

inline float3 operator+(float3 a, float3 b)
{
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
inline float3 operator-(float3 a, float3 b)
{
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
inline float3 operator*(float3 a, float3 b)
{
    return {a.x * b.x, a.y * b.y, a.z * b.z};
}
inline float3 operator*(float3 a, float s)
{
    return {a.x * s, a.y * s, a.z * s};
}
inline float3 operator*(float s, float3 a)
{
    return {s * a.x, s * a.y, s * a.z};
}
inline float3 operator/(float3 a, float s)
{
    return {a.x / s, a.y / s, a.z / s};
}
inline float3& operator+=(float3& a, float3 b)
{
    a = a + b;
    return a;
}

inline float dot(float3 a, float3 b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
inline float saturate(float v)
{
    return std::clamp(v, 0.0f, 1.0f);
}
inline float lerp(float a, float b, float t)
{
    return a + t * (b - a);
}
inline float3 lerp(float3 a, float3 b, float t)
{
    return {lerp(a.x, b.x, t), lerp(a.y, b.y, t), lerp(a.z, b.z, t)};
}
inline float3 normalize(float3 v)
{
    return v / std::sqrt(dot(v, v));
}
inline float max(float a, float b)
{
    return std::max(a, b);
}

#endif
