#pragma once

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // メッシュの参照を持つ（Unity と同じ）。無参照が既定。
    struct MeshFilter
    {
        AssetRef mesh;
    };
}
