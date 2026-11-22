#pragma once

#include <vector>

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // メッシュを描く印と、Material の参照の並び（FR-ECS-04 が読む）。メッシュは MeshFilter が持つ。
    struct MeshRenderer
    {
        bool enabled = true;
        std::vector<AssetRef> materials;
    };
}
