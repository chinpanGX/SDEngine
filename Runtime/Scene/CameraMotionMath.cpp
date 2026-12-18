#include "pch.h"
#include "Scene/CameraMotionMath.h"

#include <cmath>
#include <numbers>

#include "Scene/OrbitCameraMath.h"

namespace SDEngine::Scene
{
    namespace
    {
        // Cinemachine の Damper と同じく、damping 秒で残りが 1% になる指数の減衰にする。
        // フレームの時間が揺れても、同じ時間のあとの位置がほぼ同じになる。
        float DampAxis(float current, float target, float damping, float delta_seconds)
        {
            if (damping <= 0.0f || delta_seconds <= 0.0f)
            {
                return damping <= 0.0f ? target : current;
            }
            const double rate = -std::log(0.01) / damping;
            const double kept = std::exp(-rate * delta_seconds);
            return static_cast<float>(target + (static_cast<double>(current) - target) * kept);
        }
    }

    float WrapAxis(float value, float min, float max) noexcept
    {
        const double range = static_cast<double>(max) - min;
        if (range <= 0.0)
        {
            return min;
        }
        double shifted = std::fmod(static_cast<double>(value) - min, range);
        if (shifted < 0.0)
        {
            shifted += range;
        }
        return static_cast<float>(shifted + min);
    }

    // 回すカメラの置き方は Orbit Camera と同じ（yaw 0 で中心の −Z 側、pitch が正で上）なので、その式を使う。
    Vector3 ComputeOrbitalPosition(const Vector3& target, const Vector3& offset, float radius, float horizontal_degrees,
                                   float vertical_degrees, float radial) noexcept
    {
        const Float3 center{target.x + offset.x, target.y + offset.y, target.z + offset.z};
        const OrbitAngles angles{
            .yaw_degrees = horizontal_degrees, .pitch_degrees = vertical_degrees, .distance = radius * radial};
        return ComputeOrbitTransform(center, angles).position;
    }

    Vector3 DampPosition(const Vector3& current, const Vector3& target, const Vector3& damping,
                         float delta_seconds) noexcept
    {
        return Vector3{DampAxis(current.x, target.x, damping.x, delta_seconds),
                       DampAxis(current.y, target.y, damping.y, delta_seconds),
                       DampAxis(current.z, target.z, damping.z, delta_seconds)};
    }

    Quaternion LookRotation(const Vector3& from, const Vector3& to, const Quaternion& fallback) noexcept
    {
        const double x = static_cast<double>(to.x) - from.x;
        const double y = static_cast<double>(to.y) - from.y;
        const double z = static_cast<double>(to.z) - from.z;
        const double horizontal = std::sqrt(x * x + z * z);
        if (horizontal + std::abs(y) <= 1e-6)
        {
            return fallback;
        }
        // 前 = (cos pitch sin yaw, −sin pitch, cos pitch cos yaw) になる yaw と pitch を求め、Orbit Camera
        // の回転の式に渡す。
        const double degrees_per_radian = 180.0 / std::numbers::pi;
        const OrbitAngles angles{.yaw_degrees = static_cast<float>(std::atan2(x, z) * degrees_per_radian),
                                 .pitch_degrees = static_cast<float>(std::atan2(-y, horizontal) * degrees_per_radian),
                                 .distance = 0.0f};
        return ComputeOrbitTransform(Float3{}, angles).rotation;
    }
}
