#pragma once

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // Reflection Probe（D-ECS-05。データだけ。FR-RND-05）。ベイクはせず、実行時にプローブの位置から 6 面を撮る。
    // 項目名と既定値は Unity の Reflection Probe と同じ（boxSize、boxOffset、boxProjection）。
    // 箱は Transform のワールド行列で置く（box_offset はプローブの位置からの差）。
    struct ReflectionProbe
    {
        Vector3 box_size{10.0f, 10.0f, 10.0f};
        Vector3 box_offset{0.0f, 0.0f, 0.0f};
        bool box_projection = false;
    };
}
