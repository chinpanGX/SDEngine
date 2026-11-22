#pragma once

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // メッシュの参照を持つ（Unity と同じ。FR-ECS-04 が読む。仮 ID D-ECS-10）。無参照が既定。
    struct MeshFilter
    {
        AssetRef mesh;
    };
}
