#pragma once

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // 親から見た位置、回転、拡大（D-CNV-06 で名前は Unity と同じ）。ワールド行列は LocalToWorld に UpdateTransforms
    // が書く。
    struct Transform
    {
        Vector3 local_position;
        Quaternion local_rotation;
        Vector3 local_scale{1.0f, 1.0f, 1.0f};
    };
}
