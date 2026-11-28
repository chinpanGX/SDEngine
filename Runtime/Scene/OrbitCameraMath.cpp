#include "pch.h"
#include "Scene/OrbitCameraMath.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace SDEngine::Scene
{
    namespace
    {
        constexpr double kDegreesToRadians = std::numbers::pi / 180.0;
    }

    // 許容値（1e-5）に float の三角関数の誤差を足さないよう、double で計算してから float にする。
    OrbitTransform ComputeOrbitTransform(const Float3& center, const OrbitAngles& angles) noexcept
    {
        const double yaw = angles.yaw_degrees * kDegreesToRadians;
        const double pitch = angles.pitch_degrees * kDegreesToRadians;
        const double sin_yaw = std::sin(yaw);
        const double cos_yaw = std::cos(yaw);
        const double sin_pitch = std::sin(pitch);
        const double cos_pitch = std::cos(pitch);
        // カメラの前（中心への向き）。カメラは、中心からその逆へ distance だけ離れる。
        const double forward_x = cos_pitch * sin_yaw;
        const double forward_y = -sin_pitch;
        const double forward_z = cos_pitch * cos_yaw;
        const double distance = angles.distance;

        // X 軸まわりに pitch、そのあと Y 軸まわりに yaw（ロールなし）。外積を使わないので、真上に近くても崩れない。
        const double sin_half_yaw = std::sin(yaw * 0.5);
        const double cos_half_yaw = std::cos(yaw * 0.5);
        const double sin_half_pitch = std::sin(pitch * 0.5);
        const double cos_half_pitch = std::cos(pitch * 0.5);
        return OrbitTransform{
            .position = Vector3{static_cast<float>(center.x - distance * forward_x),
                                static_cast<float>(center.y - distance * forward_y),
                                static_cast<float>(center.z - distance * forward_z)},
            .rotation = Quaternion{static_cast<float>(cos_half_yaw * sin_half_pitch),
                                   static_cast<float>(sin_half_yaw * cos_half_pitch),
                                   static_cast<float>(-sin_half_yaw * sin_half_pitch),
                                   static_cast<float>(cos_half_yaw * cos_half_pitch)},
        };
    }

    OrbitAngles ComputeInitialOrbit(const Float3& camera_position, const Float3& center,
                                    const OrbitSettings& settings) noexcept
    {
        const double x = static_cast<double>(camera_position.x) - center.x;
        const double y = static_cast<double>(camera_position.y) - center.y;
        const double z = static_cast<double>(camera_position.z) - center.z;
        const double length = std::sqrt(x * x + y * y + z * z);
        OrbitAngles angles;
        if (length > 1e-6)
        {
            angles.yaw_degrees = static_cast<float>(std::atan2(-x, -z) / kDegreesToRadians);
            angles.pitch_degrees = std::clamp(static_cast<float>(std::asin(y / length) / kDegreesToRadians),
                                              settings.pitch_min, settings.pitch_max);
        }
        angles.distance = std::clamp(static_cast<float>(length), settings.distance_min, settings.distance_max);
        return angles;
    }

    OrbitAngles ApplyOrbitInput(const OrbitAngles& angles, Int2 mouse_delta, float wheel_steps,
                                const OrbitSettings& settings) noexcept
    {
        // 操作の向き（符号）はここだけ。画面の y は下が正なので、上へのドラッグは -y。
        const double scale = std::pow(static_cast<double>(settings.wheel_factor), static_cast<double>(wheel_steps));
        return OrbitAngles{
            .yaw_degrees = angles.yaw_degrees + static_cast<float>(mouse_delta.x) * settings.degrees_per_pixel,
            .pitch_degrees =
                std::clamp(angles.pitch_degrees - static_cast<float>(mouse_delta.y) * settings.degrees_per_pixel,
                           settings.pitch_min, settings.pitch_max),
            .distance =
                static_cast<float>(std::clamp(angles.distance * scale, static_cast<double>(settings.distance_min),
                                              static_cast<double>(settings.distance_max))),
        };
    }
}
