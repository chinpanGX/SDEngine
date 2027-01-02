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
    // ほかの部品の Sub Emitters に登録された部品は、自分では出さず、停止にする。
    // sends_collision_messages が偽なら、Send Collision Messages がオンでも知らせをためない。
    void StartParticleInstance(Scene& scene, Entity entity, ParticleInstance& instance, const Vector3& gravity,
                               bool sends_collision_messages);

    // Simulation Speed を掛け、長いフレームは分けて進める。通った道のために、今の行列を覚える。
    // sends_collision_messages は、StartParticleInstance と同じ。
    void AdvanceParticleInstance(Scene& scene, Entity entity, ParticleInstance& instance, const Vector3& gravity,
                                 const FrameTime& time, bool sends_collision_messages);

    // 停止か一時停止から、再生中にする。止まっているあいだに動いた道に、粒を並べない。
    void EnterPlaying(ParticleInstance& instance);

    // 登録された部品の一時停止を解く。粒があれば再生中、無ければ停止にする。
    void ResumeRegisteredInstance(ParticleInstance& instance);

    // シーンの全部の部品で、Sub Emitters の登録の表を作る。
    void BuildSubEmitterLinks(Scene& scene);

    // 登録が変わったときの切り替え。starts は、登録が無くなったときに自分で出し始めるか。
    void UpdateRegistration(Scene& scene, Entity entity, ParticleInstance& instance, bool starts);

    // 輪になっている行を持つ部品ごとに、警告を 1 回出す。全部の部品を用意したあとに呼ぶ。
    void WarnSubEmitterCycles(Scene& scene);

    // 要求を先頭から順に出す。出した粒が作った要求も、同じ呼び出しの中で出す。
    void ApplySubSpawns(Scene& scene, const Vector3& gravity, const FrameTime& time, bool sends_collision_messages);

    // 登録された部品で、再生中で粒が 0 のものを、停止にする。
    void FinishSubEmitters(Scene& scene);

    // 行を作り、有効になったか無効になったかを見て、Play On Awake を始める。無効なら nullptr。
    // Particle System を持つ、生きているエンティティだけを渡す。返す値は、次に行を足すか消すまで使える。
    [[nodiscard]] ParticleInstance* PrepareParticleInstance(Scene& scene, Entity entity, const Vector3& gravity);
}
