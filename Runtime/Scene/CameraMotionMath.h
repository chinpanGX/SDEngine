#pragma once

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // 回すもの（VirtualCameraOrbit）の軸の範囲（度）。Inspector の範囲とシステムの収め方の両方がここを使う。
    inline constexpr float ORBIT_HORIZONTAL_MIN = -180.0f;
    inline constexpr float ORBIT_HORIZONTAL_MAX = 180.0f;
    // 上下の範囲（vertical_axis_min、vertical_axis_max）の、新しく付けたときの値。
    inline constexpr float ORBIT_VERTICAL_MIN = -10.0f;
    inline constexpr float ORBIT_VERTICAL_MAX = 45.0f;
    // 上下の範囲に書ける値の端。Inspector の範囲に使う。
    inline constexpr float ORBIT_VERTICAL_LIMIT_MIN = -89.0f;
    inline constexpr float ORBIT_VERTICAL_LIMIT_MAX = 89.0f;
    inline constexpr float ORBIT_RADIAL_MIN = 1.0f;
    inline constexpr float ORBIT_RADIAL_MAX = 1.0f;

    // min〜max の外の値を、反対の端から回り込ませる（Cinemachine の InputAxis の Wrap と同じ。max は min になる）。
    [[nodiscard]] float WrapAxis(float value, float min, float max) noexcept;

    // Tracking Target の位置 + offset + 回転（上下 vertical、左右 horizontal。度）×（0, 0, −radius × radial）。
    // 回転は Unity の Quaternion.Euler(vertical, horizontal, 0) と同じ（左手系、Y 上）。
    [[nodiscard]] Vector3 ComputeOrbitalPosition(const Vector3& target, const Vector3& offset, float radius,
                                                 float horizontal_degrees, float vertical_degrees,
                                                 float radial) noexcept;

    // current から target へ、軸ごとに damping 秒でほぼ追いつくように delta_seconds だけ寄せる。
    // damping が 0 以下の軸は、すぐ target にする。
    [[nodiscard]] Vector3 DampPosition(const Vector3& current, const Vector3& target, const Vector3& damping,
                                       float delta_seconds) noexcept;

    // from から to を向く回転（上は +Y、ロールなし）。同じ位置なら fallback を返す。
    [[nodiscard]] Quaternion LookRotation(const Vector3& from, const Vector3& to, const Quaternion& fallback) noexcept;
}
