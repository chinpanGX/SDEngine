#pragma once

#include "Core/Math.h"
#include "Scene/Entity.h"
#include "Scene/FrameTime.h"
#include "Scene/Particles/ParticleCollision.h"
#include "Scene/Particles/ParticleScene.h"
#include "Scene/Particles/ParticleSimulation.h"

// 毎フレームの更新と、スクリプトからの操作の両方が使う、部品 1 つの再生の処理。
namespace SDEngine::Scene
{
    struct ParticleScales
    {
        Vector3 emit_position{1.0f, 1.0f, 1.0f};
        Vector3 emit_velocity{1.0f, 1.0f, 1.0f};
        Vector3 draw_position{1.0f, 1.0f, 1.0f};
        Vector3 draw_size{1.0f, 1.0f, 1.0f};
    };

    // 今の Transform を、根までたどって求めた、位置と回転だけの行列。
    // LocalToWorld は、作った直後と、動かした直後には古いので使わない。
    [[nodiscard]] Matrix4x4 ComputeParticleWorld(Scene& scene, Entity entity);

    // Local の粒は、描くときに今の拡大を掛ける。World の粒は、出すときの拡大を使う。
    [[nodiscard]] ParticleScales ComputeParticleScales(Scene& scene, Entity entity);

    // Simulation Space、Scaling Mode、重力の向きを当てはめる。
    // previous_world と world は、ComputeParticleWorld の値か、その間を取ったもの。
    [[nodiscard]] ParticleStep MakeParticleStep(Scene& scene, Entity entity, const Matrix4x4& previous_world,
                                                const Matrix4x4& world, const Vector3& gravity, float delta_seconds);

    // 1 つの刻みの当たりの入力を作る。Collision がオフの部品では呼ばない。
    // world は、同じ刻みの MakeParticleStep に渡す world（刻みの終わりの行列）と同じ値。
    // 返した値の planes は、次に MakeParticleCollider を呼ぶまで使える。
    [[nodiscard]] ParticleCollider MakeParticleCollider(Scene& scene, Entity entity, const Matrix4x4& world,
                                                        bool sends_collision_messages);

    // 種を決め、時刻 0 から始めて、再生中にする。前の粒は消える。
    // sends_collision_messages が偽なら、Send Collision Messages がオンでも知らせをためない。
    void StartParticleInstance(Scene& scene, Entity entity, ParticleInstance& instance, const Vector3& gravity,
                               bool sends_collision_messages);

    // Simulation Speed を掛け、長いフレームは分けて進める。通った道のために、今の行列を覚える。
    // sends_collision_messages は、StartParticleInstance と同じ。
    void AdvanceParticleInstance(Scene& scene, Entity entity, ParticleInstance& instance, const Vector3& gravity,
                                 const FrameTime& time, bool sends_collision_messages);

    // 行を作り、有効になったか無効になったかを見て、Play On Awake を始める。無効なら nullptr。
    // Particle System を持つ、生きているエンティティだけを渡す。返す値は、次に行を足すか消すまで使える。
    [[nodiscard]] ParticleInstance* PrepareParticleInstance(Scene& scene, Entity entity, const Vector3& gravity);
}
