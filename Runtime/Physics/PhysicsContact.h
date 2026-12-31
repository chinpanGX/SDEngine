#pragma once

#include <array>
#include <cstdint>

#include "Core/Reflection/ValueTypes.h"
#include "Physics/PhysicsBody.h"

namespace SDEngine::Physics
{
    // 1 つの刻みで触れていた、形の組 1 つ。a と b は世界が見つけた順で、決まった順ではない。
    struct ContactInfo
    {
        BodyId body_a;
        BodyId body_b;
        // 体に渡した形の並びの添字。
        uint32_t shape_a = 0;
        uint32_t shape_b = 0;
        bool is_trigger = false;
        // 0〜4。Trigger では 0。
        uint32_t point_count = 0;
        // ワールドの位置。同じ添字が 1 つの接触点。a の面の上と、b の面の上。
        std::array<Vector3, 4> points_on_a;
        std::array<Vector3, 4> points_on_b;
        // b から a への向き。長さ 1。Trigger では 0。
        Vector3 normal;
        // めり込みの深さ。離れていれば負。
        float penetration_depth = 0.0f;
    };
}
