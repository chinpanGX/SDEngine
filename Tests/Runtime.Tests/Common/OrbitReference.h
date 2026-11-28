#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>

#include "Core/Reflection/ValueTypes.h"

// FR-PLAY-03 のテストの期待値。Orbit Camera の式（31 §2）を、実装（OrbitCameraMath.cpp）と別に double で計算する。
namespace SDEngine::Tests
{
    struct Double3
    {
        double x = 0.0;
        double y = 0.0;
        double z = 0.0;
    };

    struct Double4
    {
        double x = 0.0;
        double y = 0.0;
        double z = 0.0;
        double w = 1.0;
    };

    struct OrbitReference
    {
        Double3 position;
        Double4 rotation;
    };

    [[nodiscard]] inline double ToRadians(double degrees)
    {
        return degrees * std::numbers::pi / 180.0;
    }

    [[nodiscard]] inline double ToDegrees(double radians)
    {
        return radians * 180.0 / std::numbers::pi;
    }

    // 左手系、Y 上。回転は「X 軸まわりに pitch、そのあと Y 軸まわりに yaw」のクォータニオン。
    // カメラは、中心から、向いている方向の逆へ distance だけ離れる。
    [[nodiscard]] inline OrbitReference ReferenceOrbit(const Double3& center, double yaw_degrees, double pitch_degrees,
                                                       double distance)
    {
        const double yaw = ToRadians(yaw_degrees);
        const double pitch = ToRadians(pitch_degrees);
        const double sx = std::sin(pitch * 0.5);
        const double cx = std::cos(pitch * 0.5);
        const double sy = std::sin(yaw * 0.5);
        const double cy = std::cos(yaw * 0.5);
        const Double3 forward{std::cos(pitch) * std::sin(yaw), -std::sin(pitch), std::cos(pitch) * std::cos(yaw)};
        return OrbitReference{
            .position = {center.x - distance * forward.x, center.y - distance * forward.y,
                         center.z - distance * forward.z},
            .rotation = {cy * sx, sy * cx, -sy * sx, cy * cx},
        };
    }

    // カメラの位置から求める、最初の角度（度）と距離。範囲には収めない。
    struct OrbitStart
    {
        double yaw_degrees = 0.0;
        double pitch_degrees = 0.0;
        double distance = 0.0;
    };

    [[nodiscard]] inline OrbitStart ReferenceStart(const Double3& camera, const Double3& center)
    {
        const double x = camera.x - center.x;
        const double y = camera.y - center.y;
        const double z = camera.z - center.z;
        const double length = std::sqrt(x * x + y * y + z * z);
        return OrbitStart{ToDegrees(std::atan2(-x, -z)), ToDegrees(std::asin(y / length)), length};
    }

    [[nodiscard]] inline double MaxDifference(const Double3& a, const Double3& b)
    {
        return std::max({std::abs(a.x - b.x), std::abs(a.y - b.y), std::abs(a.z - b.z)});
    }

    [[nodiscard]] inline double PositionError(const Vector3& actual, const Double3& expected)
    {
        return MaxDifference(Double3{actual.x, actual.y, actual.z}, expected);
    }

    // q と -q は同じ回転なので、符号をそろえてから成分の差の最大を返す。
    [[nodiscard]] inline double RotationError(const Quaternion& actual, const Double4& expected)
    {
        const double dot =
            actual.x * expected.x + actual.y * expected.y + actual.z * expected.z + actual.w * expected.w;
        const double sign = dot < 0.0 ? -1.0 : 1.0;
        return std::max({std::abs(actual.x - sign * expected.x), std::abs(actual.y - sign * expected.y),
                         std::abs(actual.z - sign * expected.z), std::abs(actual.w - sign * expected.w)});
    }

    // 回転で (0, 0, 1) を回した向き（カメラの前）。
    [[nodiscard]] inline Double3 Forward(const Quaternion& rotation)
    {
        const double x = rotation.x;
        const double y = rotation.y;
        const double z = rotation.z;
        const double w = rotation.w;
        return Double3{2.0 * (x * z + w * y), 2.0 * (y * z - w * x), 1.0 - 2.0 * (x * x + y * y)};
    }

    // 回転で (1, 0, 0) を回した向き（カメラの右）。
    [[nodiscard]] inline Double3 Right(const Quaternion& rotation)
    {
        const double x = rotation.x;
        const double y = rotation.y;
        const double z = rotation.z;
        const double w = rotation.w;
        return Double3{1.0 - 2.0 * (y * y + z * z), 2.0 * (x * y + w * z), 2.0 * (x * z - w * y)};
    }
}
