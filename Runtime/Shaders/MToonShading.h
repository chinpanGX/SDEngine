// MToon（VRMC_materials_mtoon 1.0）のシェーディング式（FR-TOON-02、D-TOON-04、Q-TOON-06）。
// C++ と HLSL の両方がそのまま読む。テクスチャは引かず、引いた値を MToonSurface に入れて受け取る。
// 法線（Normal Map を当てたあと）、視線、光の向きは、呼ぶ側が正規化して渡す。
#ifndef SDENGINE_MTOON_SHADING_H
#define SDENGINE_MTOON_SHADING_H

#ifndef __HLSL_VERSION
#include "HlslCompat.h"
#define MTOON_FN inline
#else
#define MTOON_FN
#endif

// 影の段の幅が 0 になる（toony = 1）ときに 0 で割らないための下限。CPU の参照実装（MToonReference.cpp）も同じ値を使う。
#define MTOON_LINEARSTEP_MIN_WIDTH 1e-5

struct MToonSurface
{
    float3 normal;       // ワールド。正規化済み
    float3 view;         // 表面からカメラへ。正規化済み
    float3 lit_color;    // Lit の色（係数 × テクスチャ）
    float3 shade_color;  // Shade の色（係数 × テクスチャ）
    float3 emission;     // Emission（係数 × テクスチャ）
    float3 matcap;       // MatCap（係数 × 引いた色）
    float3 rim_color;    // Parametric Rim の色
    float3 rim_multiply; // Rim Multiply テクスチャ（無ければ 1）
    float shading_shift; // 係数 + テクスチャ × scale
    float shading_toony;
    float gi_equalization;
    float rim_fresnel_power;
    float rim_lift;
    float rim_lighting_mix;
};

struct MToonLight
{
    float3 direction;         // 表面から光へ。正規化済み
    float3 color;             // 色 × 強さ（露出を掛けた値。ToonLightInput）
    float shadow_attenuation; // 影の減衰（0 が影の中、1 が光の中）。距離の減衰は color に掛けておく
};

// SH9 の 9 係数（放射輝度の SH 係数。順は L0、L1(y, z, x)、L2(xy, yz, 3zz-1, xz, xx-yy)）。
struct MToonSh9
{
    float3 c[9];
};

// Normal Map を当てるための入力。tangent と bitangent は呼ぶ側が求める（頂点に接線は無いので、シェーダは UV
// の微分から作る）。
struct MToonNormalMapInput
{
    float3 normal;    // 形状の法線。ワールド、正規化済み
    float3 tangent;   // ワールド、正規化済み
    float3 bitangent; // ワールド、正規化済み
    float3 sampled;   // 法線のテクスチャを引いた値（0 から 1）
    float scale;      // normalTexture.scale（xy に掛ける）
};

// 入力 1 組（テストの入出力の並びで使う）。
struct MToonShadeInput
{
    MToonSurface surface;
    MToonLight light;
    MToonSh9 sh9;
};

MTOON_FN float MToonLinearStep(float a, float b, float t)
{
    return saturate((t - a) / max(b - a, (float)MTOON_LINEARSTEP_MIN_WIDTH));
}

// 法線のテクスチャの値（0 から 1 を -1 から 1 に戻し、xy に scale を掛ける）で、形状の法線を傾けた単位ベクトル。
MTOON_FN float3 MToonApplyNormalMap(MToonNormalMapInput m)
{
    const float3 tangent_space = {(m.sampled.x * 2.0f - 1.0f) * m.scale, (m.sampled.y * 2.0f - 1.0f) * m.scale,
                                  m.sampled.z * 2.0f - 1.0f};
    return normalize(m.tangent * tangent_space.x + m.bitangent * tangent_space.y + m.normal * tangent_space.z);
}

// 影の受け: shading = linearstep(-1 + toony, 1 - toony, dot(N, L) + shift) に影の減衰を掛けた係数（0 が Shade、1 が
// Lit）。
MTOON_FN float MToonShadingFactor(MToonSurface s, MToonLight l)
{
    const float shading = dot(s.normal, l.direction) + s.shading_shift;
    return MToonLinearStep(-1.0f + s.shading_toony, 1.0f - s.shading_toony, shading) * l.shadow_attenuation;
}

// 1 灯ぶんの直接光。
MTOON_FN float3 MToonDirectLight(MToonSurface s, MToonLight l)
{
    return l.color * lerp(s.shade_color, s.lit_color, MToonShadingFactor(s, l));
}

// 放射輝度の SH9 から、法線の向きの放射照度 / pi を求める（畳み込みの係数 pi、2pi/3、pi/4 を pi で割って入れた形）。
MTOON_FN float3 MToonEvaluateSh9(MToonSh9 sh, float3 n)
{
    float3 r = sh.c[0] * (0.282095f * 1.0f);
    r += (sh.c[1] * n.y + sh.c[2] * n.z + sh.c[3] * n.x) * (0.488603f * (2.0f / 3.0f));
    r += (sh.c[4] * (n.x * n.y) + sh.c[5] * (n.y * n.z) + sh.c[7] * (n.x * n.z)) * (1.092548f * 0.25f);
    r += sh.c[6] * ((3.0f * n.z * n.z - 1.0f) * (0.315392f * 0.25f));
    r += sh.c[8] * ((n.x * n.x - n.y * n.y) * (0.546274f * 0.25f));
    return r;
}

// GI: 法線の向きの SH と、上下の平均（どの向きも同じ明るさ）を GI Equalization で混ぜ、Lit の色を掛ける。
MTOON_FN float3 MToonGlobalIllumination(MToonSurface s, MToonSh9 sh9)
{
    const float3 up = {0.0f, 1.0f, 0.0f};
    const float3 down = {0.0f, -1.0f, 0.0f};
    const float3 uniform_gi = (MToonEvaluateSh9(sh9, up) + MToonEvaluateSh9(sh9, down)) * 0.5f;
    const float3 passthru_gi = MToonEvaluateSh9(sh9, s.normal);
    return lerp(passthru_gi, uniform_gi, s.gi_equalization) * s.lit_color;
}

// Rim: (MatCap + Parametric Rim) × Rim Multiply に、照明（直接光 + GI）を Rim Lighting Mix で混ぜる。
MTOON_FN float3 MToonRim(MToonSurface s, float3 lighting)
{
    const float fresnel = pow(saturate(1.0f - dot(s.normal, s.view) + s.rim_lift), s.rim_fresnel_power);
    const float3 rim = (s.matcap + s.rim_color * fresnel) * s.rim_multiply;
    const float3 one = {1.0f, 1.0f, 1.0f};
    return rim * lerp(one, lighting, s.rim_lighting_mix);
}

MTOON_FN float3 MToonEmission(MToonSurface s)
{
    return s.emission;
}

// 1 灯の光で求めた色。ライトが複数のときは、呼ぶ側が MToonDirectLight を足して MToonShadeCombine を使う。
MTOON_FN float3 MToonShadeCombine(MToonSurface s, float3 direct, MToonSh9 sh9)
{
    const float3 gi = MToonGlobalIllumination(s, sh9);
    return direct + gi + MToonRim(s, direct + gi) + MToonEmission(s);
}

MTOON_FN float3 MToonShade(MToonSurface s, MToonLight l, MToonSh9 sh9)
{
    return MToonShadeCombine(s, MToonDirectLight(s, l), sh9);
}

// Scene Color に書く直前の露出の補正（決めたこと 5。ライトに掛けた露出を、Tonemap が掛ける前に割る）。
// FR-PP-03 で、割らずにそのまま返す形にした（決めたこと 11。光にプリエクスポージャを掛けるので、割り戻さない）。
MTOON_FN float3 ToonExposureCompensate(float3 color)
{
    return color;
}

// FR-DBG-09: トゥーンのデバッグ表示の種類（ToonDebugViewMode と同じ値）。0 は表示しない。
#define MTOON_DEBUG_OFF 0
#define MTOON_DEBUG_SHADING 1
#define MTOON_DEBUG_SHADOW 2
#define MTOON_DEBUG_GI_EQUALIZATION 3
#define MTOON_DEBUG_RIM 4
#define MTOON_DEBUG_EMISSION 5
#define MTOON_DEBUG_OUTLINE_ONLY 6 // 項は無い。アウトラインのシェーダだけが見る

// 式の途中の値を返す（露出とトーンマップを通さない色）。Shading は影の受けの係数、Shadow は影の減衰、
// GiEqualization は GI の係数（SH9 を GI Equalization で混ぜた明るさの灰色。Lit の色は掛けない）、Rim と Emission
// はその項の色。 direct は MToonDirectLight の合計（ライトが複数のときは呼ぶ側が足す）。mode が 0 のときは使わない。
MTOON_FN float3 MToonDebugTerm(int mode, MToonSurface s, MToonLight l, float3 direct, MToonSh9 sh9)
{
    float3 result;
    result.x = 0.0f;
    result.y = 0.0f;
    result.z = 0.0f;
    if (mode == MTOON_DEBUG_SHADING)
    {
        const float factor = MToonShadingFactor(s, l);
        result.x = factor;
        result.y = factor;
        result.z = factor;
    }
    else if (mode == MTOON_DEBUG_SHADOW)
    {
        result.x = l.shadow_attenuation;
        result.y = l.shadow_attenuation;
        result.z = l.shadow_attenuation;
    }
    else if (mode == MTOON_DEBUG_GI_EQUALIZATION)
    {
        // 環境光の係数: Lit の色を掛けず、GI Equalization で混ぜた SH の明るさを灰色で出す。
        MToonSurface white = s;
        white.lit_color.x = 1.0f;
        white.lit_color.y = 1.0f;
        white.lit_color.z = 1.0f;
        const float3 gi = MToonGlobalIllumination(white, sh9);
        const float gray = (gi.x + gi.y + gi.z) * (1.0f / 3.0f);
        result.x = gray;
        result.y = gray;
        result.z = gray;
    }
    else if (mode == MTOON_DEBUG_RIM)
    {
        result = MToonRim(s, direct + MToonGlobalIllumination(s, sh9));
    }
    else if (mode == MTOON_DEBUG_EMISSION)
    {
        result = MToonEmission(s);
    }
    return result;
}

#endif
