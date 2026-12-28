#pragma once

#include <cstdint>
#include <vector>

#include "Core/Guid.h"
#include "Core/Math.h"

namespace SDEngine
{
    // 型情報が扱う値の型。DirectXMath のラッパ（Core/Math.h）とは別に、保存と通信の形を決めるためだけの型。
    struct Vector2
    {
        float x = 0.0f;
        float y = 0.0f;
        [[nodiscard]] bool operator==(const Vector2&) const = default;
    };

    struct Vector3
    {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        [[nodiscard]] bool operator==(const Vector3&) const = default;
    };

    [[nodiscard]] inline Vector3 ToVector3(const Float3& value) noexcept
    {
        return {value.x, value.y, value.z};
    }

    struct Vector4
    {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        float w = 0.0f;
        [[nodiscard]] bool operator==(const Vector4&) const = default;
    };

    // x, y, z, w の順（単位クォータニオンは w = 1）。
    struct Quaternion
    {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        float w = 1.0f;
        [[nodiscard]] bool operator==(const Quaternion&) const = default;
    };

    // リニア RGBA。
    struct Color
    {
        float r = 0.0f;
        float g = 0.0f;
        float b = 0.0f;
        float a = 0.0f;
        [[nodiscard]] bool operator==(const Color&) const = default;
    };

    // Layer の集合（ビット i が Layer i）。既定は全 Layer。ファイルと JSON では、符号なしの整数 1 つで書く。
    struct LayerMask
    {
        uint32_t bits = 0xFFFFFFFFu;
        [[nodiscard]] bool operator==(const LayerMask&) const = default;
    };

    // 別のエンティティへの参照。すべて 0 の GUID は無参照。
    struct EntityRef
    {
        Guid guid;
        [[nodiscard]] bool operator==(const EntityRef&) const = default;
    };

    // アセットへの参照。guid がすべて 0 で file_id が 0 のものは無参照。
    // file_id は符号付きの 64 bit 整数。
    struct AssetRef
    {
        Guid guid;
        int64_t file_id = 0;
        [[nodiscard]] bool operator==(const AssetRef&) const = default;
    };

    // Curve のキー 1 つ（Unity の Keyframe。weighted は持たない）。
    struct CurveKey
    {
        float time = 0.0f;
        float value = 0.0f;
        float in_slope = 0.0f;
        float out_slope = 0.0f;
        [[nodiscard]] bool operator==(const CurveKey&) const = default;
    };

    // Unity の AnimationCurve と同じ形のカーブ（Volume の Curve パラメータ）。
    // pre_infinity と post_infinity は、Unity の m_PreInfinity と m_PostInfinity と同じ整数（2 が Clamp）。
    struct Curve
    {
        std::vector<CurveKey> keys;
        int32_t pre_infinity = 2;
        int32_t post_infinity = 2;
        [[nodiscard]] bool operator==(const Curve&) const = default;
    };

    struct GradientColorKey
    {
        float time = 0.0f;
        Color color{1.0f, 1.0f, 1.0f, 1.0f};
        [[nodiscard]] bool operator==(const GradientColorKey&) const = default;
    };

    struct GradientAlphaKey
    {
        float time = 0.0f;
        float alpha = 1.0f;
        [[nodiscard]] bool operator==(const GradientAlphaKey&) const = default;
    };

    // 色の点と不透明度の点の、それぞれの上限。
    inline constexpr uint32_t GRADIENT_MAX_KEYS = 8;

    // Fixed は、点の間で混ぜない。色の点にも、不透明度の点にも効く。番号は、ファイルの m_Mode と同じ。
    enum class GradientMode : int32_t
    {
        Blend,
        Fixed,
    };

    // 点は時間の順。空なら白、不透明。色の点の color.a は使わない。
    struct Gradient
    {
        GradientMode mode = GradientMode::Blend;
        std::vector<GradientColorKey> color_keys;
        std::vector<GradientAlphaKey> alpha_keys;
        [[nodiscard]] bool operator==(const Gradient&) const = default;
    };

    // 番号は、ファイルの minMaxState と同じ。
    enum class MinMaxCurveMode : int32_t
    {
        Constant,
        Curve,
        TwoCurves,
        TwoConstants,
    };

    // 番号は、ファイルの minMaxState と同じ。
    enum class MinMaxGradientMode : int32_t
    {
        Color,
        Gradient,
        TwoColors,
        TwoGradients,
        RandomColor,
    };

    // 曲線は 0〜1 で持ち、scalar を掛けて使う。2 つの曲線の間でも、両方に scalar を掛ける。
    // 2 つの値の間では、scalar が最大の側、min_scalar が最小の側。
    struct MinMaxCurve
    {
        MinMaxCurveMode min_max_state = MinMaxCurveMode::Constant;
        float scalar = 0.0f;
        float min_scalar = 0.0f;
        Curve max_curve;
        Curve min_curve;
        [[nodiscard]] bool operator==(const MinMaxCurve&) const = default;
    };

    // 一定では max_color、色の変化と RandomColor では max_gradient を使う。
    // 2 つの間では、割合 0 が min の側、1 が max の側。
    struct MinMaxGradient
    {
        MinMaxGradientMode min_max_state = MinMaxGradientMode::Color;
        Color max_color{1.0f, 1.0f, 1.0f, 1.0f};
        Color min_color{1.0f, 1.0f, 1.0f, 1.0f};
        Gradient max_gradient;
        Gradient min_gradient;
        [[nodiscard]] bool operator==(const MinMaxGradient&) const = default;
    };
}
