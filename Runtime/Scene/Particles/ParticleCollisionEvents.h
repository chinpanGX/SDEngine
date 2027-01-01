#pragma once

#include <cstdint>
#include <span>

#include "Core/Guid.h"
#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    class Scene;

    // 1 フレームにためる知らせの数の上限。超えた分は捨てる。
    inline constexpr uint32_t MAX_PARTICLE_COLLISION_EVENTS = 65536;

    // 粒が当たった知らせ。値は世界の座標。
    struct ParticleCollisionEvent
    {
        // 粒を出した Particle System のエンティティ。
        Guid particle_system;
        // 相手の体のエンティティ。Planes では面のエンティティ。
        Guid entity;
        // 相手の Collider のエンティティ。Planes では entity と同じ。
        Guid collider;
        // 触れたときの、粒の中心。
        Vector3 point;
        Vector3 normal;
        // 当たる前の、粒の速度。
        Vector3 velocity;
    };

    // 前の粒の更新で当たった分。Send Collision Messages がオンの部品だけが入る。
    // 粒の更新は Simulation の最後に動く。返した並びは、次のフレームの粒の更新まで使える。
    // 消えたエンティティの GUID が入ることがある。Scene::FindEntity で確かめてから使う。
    [[nodiscard]] std::span<const ParticleCollisionEvent> GetParticleCollisionEvents(Scene& scene);
}
