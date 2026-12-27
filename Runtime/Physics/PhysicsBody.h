#pragma once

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
}
