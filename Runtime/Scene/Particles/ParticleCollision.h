#pragma once

#include <functional>
#include <optional>
#include <span>

#include "Core/Guid.h"
#include "Core/Math.h"
#include "Core/Reflection/ValueTypes.h"

// 粒の当たりの計算。シーンも物理も知らない。
namespace SDEngine::Scene
{
    struct Particle;
    struct ParticleSystem;

    // 粒の空間の面。normal は長さ 1 で、表の向き。
    struct ParticlePlane
    {
        Vector3 point;
        Vector3 normal;
        // 知らせに入れる、世界の法線。長さ 1。粒の空間の法線から戻さない。拡大が 0 の軸では戻せないため。
        Vector3 world_normal;
        Guid entity;
    };

    // 世界の検索の結果。distance は、球の中心が触れるまでに動く長さ。
    struct ParticleSweepHit
    {
        float distance = 0.0f;
        Vector3 normal;
        Guid entity;
        Guid collider;
    };

    // 1 回の当たり。世界の値。
    struct ParticleHit
    {
        // 触れたときの、粒の中心。面から離す前の位置。
        Vector3 point;
        Vector3 normal;
        // 当たる前の、足す速度も含む速度。
        Vector3 velocity;
        Guid entity;
        // Planes では、面のエンティティと同じ。
        Guid collider;
    };

    // 世界の座標で、球を displacement だけ動かす。当たらなければ空。
    using ParticleSweep = std::function<std::optional<ParticleSweepHit>(const Vector3& origin, float radius,
                                                                        const Vector3& displacement)>;

    // 当たりの入力。Planes と World のどちらか片方だけを使う。
    struct ParticleCollider
    {
        std::span<const ParticlePlane> planes;
        // 空なら、Planes で計算する。
        ParticleSweep sweep;
        // 粒の空間から世界へ。位置と回転だけ。World の粒では単位の行列。
        Matrix4x4 to_world;
        // 粒の空間の位置と速度に掛ける拡大。World の粒では 1。
        Vector3 scale{1.0f, 1.0f, 1.0f};
        // 当たるたびに呼ぶ。空なら呼ばない。
        std::function<void(const ParticleHit& hit)> on_hit;
    };

    // 跳ね返ったあとの速度。normal は長さ 1。
    [[nodiscard]] Vector3 ReflectParticleVelocity(const Vector3& velocity, const Vector3& normal, float dampen,
                                                  float bounce);

    // 位置を seconds だけ進める。total_velocity は、足す速度も含む速度。
    // 当たると、particle の位置、velocity、age を変える。1 回の呼び出しで当たるのは 1 回。
    // age は増やしたあと、added_velocity は書いたあとに呼ぶ。seconds が 0 以下なら、何もしない。
    // 当たったら真を返す。
    bool MoveWithCollision(const ParticleSystem& system, const ParticleCollider& collider,
                           const Vector3& total_velocity, float seconds, Particle& particle);
}
