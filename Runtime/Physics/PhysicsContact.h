#pragma once

#include <array>
#include <cstdint>

#include "Core/Reflection/ValueTypes.h"
#include "Physics/PhysicsBody.h"

namespace SDEngine::Physics
{
    // 1 つの刻みで触れていた、形の組の、法線の近い面 1 組。向きの違う面に触れた形の組は、面の組の数だけある。
    // a と b は世界が見つけた順で、決まった順ではない。
    struct ContactInfo
    {
        BodyId body_a;
        BodyId body_b;
        // 体に渡した形の並びの添字。
        uint32_t shape_a = 0;
        uint32_t shape_b = 0;
        bool is_trigger = false;
        // どちらかの形が球か。球の点は、面の組ごとに 1 つ。
        bool has_sphere = false;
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

    // 同じ形の組の接触を並べる順。a が b より前か。深いほうが前。
    // 入力の順でも、2 つの接触の a と b をそろって入れ替えても、結果は変わらない。
    [[nodiscard]] bool IsContactBefore(const ContactInfo& a, const ContactInfo& b);
}
