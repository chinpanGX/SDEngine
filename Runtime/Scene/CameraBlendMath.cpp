#include "pch.h"
#include "Scene/CameraBlendMath.h"

#include <algorithm>
#include <cmath>

namespace SDEngine::Scene
{
    // 許容値（1e-5）に float の丸めを足さないよう、double で計算してから float にする。
    float BlendWeight(CameraBlendStyle style, float t) noexcept
    {
        const double x = std::clamp(static_cast<double>(t), 0.0, 1.0);
        const double x2 = x * x;
        const double x3 = x2 * x;
        switch (style)
        {
        case CameraBlendStyle::Cut:
            return 1.0f;
        case CameraBlendStyle::EaseInOut:
            return static_cast<float>(3.0 * x2 - 2.0 * x3);
        case CameraBlendStyle::EaseIn:
            return static_cast<float>(-0.6 * x3 + 0.2 * x2 + 1.4 * x);
        case CameraBlendStyle::EaseOut:
            return static_cast<float>(-0.6 * x3 + 1.6 * x2);
        case CameraBlendStyle::HardIn:
            return static_cast<float>(x3);
        case CameraBlendStyle::HardOut:
            return static_cast<float>(x3 - 3.0 * x2 + 3.0 * x);
        case CameraBlendStyle::Linear:
            return static_cast<float>(x);
        }
        return static_cast<float>(x);
    }

    Vector3 LerpPosition(const Vector3& from, const Vector3& to, float weight) noexcept
    {
        return Vector3{from.x + (to.x - from.x) * weight, from.y + (to.y - from.y) * weight,
                       from.z + (to.z - from.z) * weight};
    }

    Quaternion SlerpRotation(const Quaternion& from, const Quaternion& to, float weight) noexcept
    {
        double tx = to.x;
        double ty = to.y;
        double tz = to.z;
        double tw = to.w;
        double cos_angle = from.x * tx + from.y * ty + from.z * tz + from.w * tw;
        // q と -q は同じ回転なので、短い向きに回るよう符号をそろえる。
        if (cos_angle < 0.0)
        {
            tx = -tx;
            ty = -ty;
            tz = -tz;
            tw = -tw;
            cos_angle = -cos_angle;
        }
        double scale_from = 1.0 - weight;
        double scale_to = weight;
        // ほぼ同じ向きでは sin が 0 に近く割れないので、線形補間にする。
        if (cos_angle < 0.9999)
        {
            const double angle = std::acos(std::min(cos_angle, 1.0));
            const double sin_angle = std::sin(angle);
            scale_from = std::sin((1.0 - weight) * angle) / sin_angle;
            scale_to = std::sin(weight * angle) / sin_angle;
        }
        double x = scale_from * from.x + scale_to * tx;
        double y = scale_from * from.y + scale_to * ty;
        double z = scale_from * from.z + scale_to * tz;
        double w = scale_from * from.w + scale_to * tw;
        const double length = std::sqrt(x * x + y * y + z * z + w * w);
        if (length > 0.0)
        {
            x /= length;
            y /= length;
            z /= length;
            w /= length;
        }
        return Quaternion{static_cast<float>(x), static_cast<float>(y), static_cast<float>(z), static_cast<float>(w)};
    }
}
