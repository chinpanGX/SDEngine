#include "pch.h"
#include "Scene/CameraMotionMath.h"

#include <cmath>
#include <numbers>

namespace SDEngine::Scene
{
    namespace
    {
        constexpr double RADIANS_PER_DEGREE = std::numbers::pi / 180.0;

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

    // 許容値（1e-5）に float の三角関数の誤差を足さないよう、double で計算してから float にする。
    Vector3 ComputeOrbitalPosition(const Vector3& target, const Vector3& offset, float radius, float horizontal_degrees,
                                   float vertical_degrees, float radial) noexcept
    {
        const double yaw = horizontal_degrees * RADIANS_PER_DEGREE;
        const double pitch = vertical_degrees * RADIANS_PER_DEGREE;
        // カメラの前（中心への向き）。カメラは、中心からその逆へ distance だけ離れる。
        const double forward_x = std::cos(pitch) * std::sin(yaw);
        const double forward_y = -std::sin(pitch);
        const double forward_z = std::cos(pitch) * std::cos(yaw);
        const double distance = static_cast<double>(radius) * radial;
        return Vector3{static_cast<float>(static_cast<double>(target.x) + offset.x - distance * forward_x),
                       static_cast<float>(static_cast<double>(target.y) + offset.y - distance * forward_y),
                       static_cast<float>(static_cast<double>(target.z) + offset.z - distance * forward_z)};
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
        // 前 = (cos pitch sin yaw, −sin pitch, cos pitch cos yaw) になる yaw と pitch。
        const double half_yaw = std::atan2(x, z) * 0.5;
        const double half_pitch = std::atan2(-y, horizontal) * 0.5;
        // X 軸まわりに pitch、そのあと Y 軸まわりに yaw（ロールなし）。外積を使わないので、真上に近くても崩れない。
        return Quaternion{static_cast<float>(std::cos(half_yaw) * std::sin(half_pitch)),
                          static_cast<float>(std::sin(half_yaw) * std::cos(half_pitch)),
                          static_cast<float>(-std::sin(half_yaw) * std::sin(half_pitch)),
                          static_cast<float>(std::cos(half_yaw) * std::cos(half_pitch))};
    }
}
