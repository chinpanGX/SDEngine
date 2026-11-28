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
    // file_id は符号付きの 64 bit 整数（D-ENG-61 (5)）。
    struct AssetRef
    {
        Guid guid;
        int64_t file_id = 0;
        [[nodiscard]] bool operator==(const AssetRef&) const = default;
    };

    // Curve のキー 1 つ（Unity の Keyframe。weighted は持たない。D-ENG-62 (8)）。
    struct CurveKey
    {
        float time = 0.0f;
        float value = 0.0f;
        float in_slope = 0.0f;
        float out_slope = 0.0f;
        [[nodiscard]] bool operator==(const CurveKey&) const = default;
    };

    // Unity の AnimationCurve と同じ形のカーブ（Volume の Curve パラメータ。D-VOL-02）。
    // pre_infinity と post_infinity は、Unity の m_PreInfinity と m_PostInfinity と同じ整数（2 が Clamp）。
    struct Curve
    {
        std::vector<CurveKey> keys;
        int32_t pre_infinity = 2;
        int32_t post_infinity = 2;
        [[nodiscard]] bool operator==(const Curve&) const = default;
    };
}
