#pragma once

#include <cstdint>

#include "Core/Reflection/ValueTypes.h"
#include "Physics/PhysicsBody.h"

namespace SDEngine::Physics
{
    // 検索で当てる形の条件。
    struct QueryFilter
    {
        // ビット n が 1 なら、レイヤー n の形に当てる。形ごとに見る。
        uint32_t layer_mask = 0xffffffffu;
        bool hits_triggers = true;
    };

    // 距離のある検索の結果。point と normal はワールドの値。normal は、当たった相手の外を向く。
    // shape_index は、AddBody か SetBodyShapes に渡した形の並びの番号。
    struct QueryHit
    {
        BodyId body;
        uint32_t shape_index = 0;
        Vector3 point;
        Vector3 normal;
        // メートル。
        float distance = 0.0f;
    };

    struct OverlapHit
    {
        BodyId body;
        uint32_t shape_index = 0;
    };
}
