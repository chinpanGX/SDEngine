#pragma once

#include <vector>

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // スキンのあるメッシュを描く印（Unity の Skinned Mesh Renderer と同じ名前。FR-TOON-05）。
    // bones は skin の joints と同じ並びのボーンのエンティティ。
    struct SkinnedMeshRenderer
    {
        bool enabled = true;
        AssetRef mesh;
        std::vector<AssetRef> materials;
        std::vector<EntityRef> bones;
        EntityRef root_bone;
    };
}
