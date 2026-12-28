#pragma once

#include <cstdint>

namespace SDEngine::Physics
{
    // 番号は Unity の PhysicsMaterialCombine と同じ。優先の順ではない。
    enum class CombineMode : uint32_t
    {
        Average = 0,
        Multiply = 1,
        Minimum = 2,
        Maximum = 3,
    };

    // 形の表面の値。摩擦は 0 以上、bounciness は 0〜1。
    struct SurfaceMaterial
    {
        float dynamic_friction = 0.6f;
        float static_friction = 0.6f;
        float bounciness = 0.0f;
        CombineMode friction_combine = CombineMode::Average;
        CombineMode bounce_combine = CombineMode::Average;

        bool operator==(const SurfaceMaterial&) const = default;
    };

    // 2 つのうち、優先が高いほうを返す。優先は Maximum、Multiply、Minimum、Average の順。
    [[nodiscard]] CombineMode SelectCombineMode(CombineMode a, CombineMode b) noexcept;
    [[nodiscard]] float CombineValues(float a, float b, CombineMode mode) noexcept;
}
