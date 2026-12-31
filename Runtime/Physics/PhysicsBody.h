#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Physics
{
    // 世界の中の体を指す値。消した体の値は、無効になる。
    struct BodyId
    {
        uint32_t value = 0xffffffffu;

        [[nodiscard]] bool IsValid() const
        {
            return this->value != 0xffffffffu;
        }

        [[nodiscard]] friend bool operator==(const BodyId&, const BodyId&) = default;
    };

    enum class BodyMotion : uint8_t
    {
        Static,
        Kinematic,
        Dynamic
    };

    // 単位はメートル。rotation は、長さが 1 でなくてもよい。長さで割って使う。全部が 0 なら、回転なしにする。
    struct BodyPose
    {
        Vector3 position;
        Quaternion rotation;
    };

    // 単位は、メートル毎秒とラジアン毎秒。
    struct BodyVelocity
    {
        Vector3 linear;
        Vector3 angular;
    };

    struct BodyDesc
    {
        BodyMotion motion = BodyMotion::Static;
        BodyPose pose;
        // キログラム。0 より大きい値。動き方が Static でも確かめる。
        float mass = 1.0f;
        float linear_damping = 0.0f;
        float angular_damping = 0.05f;
        bool use_gravity = true;
        // 速い体が薄い壁を抜けないようにする。
        bool is_continuous = false;
        // ワールドの軸。
        std::array<bool, 3> freeze_position{};
        // 体のローカルの軸。
        std::array<bool, 3> freeze_rotation{};
    };

    // 無限大の力は、あとの計算で数でない値になる。有限の値を足し続けても、ここで止める。
    [[nodiscard]] inline float ToForceComponent(double value)
    {
        constexpr double MAX_FORCE = 1.0e37;
        return static_cast<float>(std::clamp(value, -MAX_FORCE, MAX_FORCE));
    }

    // arm の先に加えた force のモーメント（arm × force）。
    [[nodiscard]] inline Vector3 ComputeMoment(const Vector3& arm, const Vector3& force)
    {
        const auto cross = [](float a, float b, float c, float d) {
            return ToForceComponent(static_cast<double>(a) * b - static_cast<double>(c) * d);
        };
        return {cross(arm.y, force.z, arm.z, force.y), cross(arm.z, force.x, arm.x, force.z),
                cross(arm.x, force.y, arm.y, force.x)};
    }

    // 種類ごとの合計。直線にも回転にも使う。
    struct ForceTotals
    {
        Vector3 force;
        Vector3 acceleration;
        Vector3 impulse;
        Vector3 velocity_change;

        void Add(const ForceTotals& other)
        {
            const auto add = [](Vector3& target, const Vector3& value) {
                target = {ToForceComponent(static_cast<double>(target.x) + value.x),
                          ToForceComponent(static_cast<double>(target.y) + value.y),
                          ToForceComponent(static_cast<double>(target.z) + value.z)};
            };
            add(this->force, other.force);
            add(this->acceleration, other.acceleration);
            add(this->impulse, other.impulse);
            add(this->velocity_change, other.velocity_change);
        }

        [[nodiscard]] bool operator==(const ForceTotals&) const = default;
    };

    // 1 刻みに加える力の合計。ワールドの値。angular は、重心のまわりの値。
    struct BodyForces
    {
        ForceTotals linear;
        ForceTotals angular;

        void Add(const BodyForces& other)
        {
            this->linear.Add(other.linear);
            this->angular.Add(other.angular);
        }

        [[nodiscard]] bool operator==(const BodyForces&) const = default;
    };
}
