#pragma once

#include <cstdint>

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // 番号は、Unity のファイルの並べ方の番号と同じ。
    enum class ParticleSortMode : int32_t
    {
        None,
        ByDistance,
        OldestInFront,
        YoungestInFront,
    };

    // 番号は、Unity のファイルの番号と同じ。
    enum class ParticleRenderMode : int32_t
    {
        Billboard,
        // 速度の向きに伸ばす。
        Stretch,
        HorizontalBillboard,
        VerticalBillboard,
        Mesh,
    };

    // 粒の向き。Billboard と Mesh だけが使う。番号は、Unity のファイルの番号と同じ。
    enum class ParticleRenderAlignment : int32_t
    {
        View,
        World,
        Local,
        Facing,
        Velocity,
    };

    // 粒の描き方の部品（データだけ）。
    // Particle System と同じエンティティに付ける。無ければ、粒は動くが描かれない。
    struct ParticleSystemRenderer
    {
        bool enabled = true;
        AssetRef material;
        ParticleSortMode sort_mode = ParticleSortMode::None;
        float min_particle_size = 0.0f;
        float max_particle_size = 0.5f;
        ParticleRenderMode render_mode = ParticleRenderMode::Billboard;
        ParticleRenderAlignment render_alignment = ParticleRenderAlignment::View;
        // Stretch の長さは、length_scale × 大きさ + speed_scale × 速さ。
        float speed_scale = 0.0f;
        float length_scale = 2.0f;
        AssetRef mesh;
    };
}
