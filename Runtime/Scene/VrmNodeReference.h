#pragma once

#include <cstdint>

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // VRM から作ったエンティティが持つ、元の VRM のアセットと glTF のノードの番号（FR-TOON-05、D-TOON-10）。
    // ランタイムは、これでメッシュと skin を VRM のアセットに結び直す。
    struct VrmNodeReference
    {
        AssetRef vrm;
        int32_t node_index = -1;
    };
}
