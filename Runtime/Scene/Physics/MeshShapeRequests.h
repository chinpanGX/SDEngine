#pragma once

#include <vector>

#include "Core/Math.h"
#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    class Scene;

    // Mesh Collider が IPhysicsMeshProvider::Find に渡す値。
    struct MeshShapeRequest
    {
        AssetRef mesh;
        bool is_convex = false;
        // 符号を含む。
        Vector3 scale;
    };

    // scene の最初の刻みが引く、メッシュの形を集める。物理が使わない Mesh Collider の分は入れない。
    // 並びは、物理が引く順。重なりは除かない。
    [[nodiscard]] std::vector<MeshShapeRequest> CollectMeshShapeRequests(Scene& scene);
}
