#pragma once

#include <optional>

#include "Scene/Entity.h"

namespace SDEngine::Scene
{
    class Scene;

    // Game View が描くメインカメラ（FR-GV-01）。Tag が MainCamera で、有効でアクティブな Camera
    // を持つエンティティのうち、 Hierarchy の順（根の並び、子の並びの深さ優先）で最初のもの。無ければ空。
    [[nodiscard]] std::optional<Entity> FindMainCamera(Scene& scene);
}
