#pragma once

#include <cstdint>

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // 仮想カメラを替えるときの補間の形。値は Cinemachine の Styles と同じ。
    enum class CameraBlendStyle : int32_t
    {
        Cut = 0,
        EaseInOut = 1,
        EaseIn = 2,
        EaseOut = 3,
        HardIn = 4,
        HardOut = 5,
        Linear = 6,
    };

    // 補間の形と時間（秒）。
    struct BlendDefinition
    {
        CameraBlendStyle style = CameraBlendStyle::EaseInOut;
        float time = 2.0f;
    };

    // 経過の割合 t（0〜1 に収める）での重み。0 で前のカメラ、1 で新しいカメラ。曲線は Cinemachine と同じ。
    // Cut は t に関わらず 1。
    [[nodiscard]] float BlendWeight(CameraBlendStyle style, float t) noexcept;

    // 位置は線形補間、向きは球面線形補間（短い向きの回り）。
    [[nodiscard]] Vector3 LerpPosition(const Vector3& from, const Vector3& to, float weight) noexcept;
    [[nodiscard]] Quaternion SlerpRotation(const Quaternion& from, const Quaternion& to, float weight) noexcept;
}
