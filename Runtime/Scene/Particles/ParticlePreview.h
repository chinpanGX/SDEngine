#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include <entt/entity/entity.hpp>

#include "Core/Guid.h"
#include "Scene/Particles/ParticleScene.h"

namespace SDEngine::Scene
{
    class Scene;

    // 停止中に、選んだ Particle System の組を進める。部品の値は読むだけで、変えない。
    // 粒は、シーンの ParticleScene に入れる。再生を始める前に、自分が足した行を消す。
    class ParticlePreview
    {
      public:
        // 選んだ組が無いときの Play、Pause、Restart、Stop は、何もしない。
        void Play();
        void Pause();
        void Restart();
        void Stop();
        // 0〜MAX_SPEED に収める。有限でない値は無視する。組を選び直しても残る。
        void SetSpeed(float value);

        // 毎フレーム、SystemRunner::Run の前に呼ぶ。再生を始めたフレームに、試し再生の粒を残さないため。
        // is_stopped が偽（再生中か一時停止）なら、選択が無いときと同じに扱う。
        void Update(Scene& scene, std::span<const Guid> selection, bool is_stopped, float delta_seconds);

        // 選んだ組があるか。
        [[nodiscard]] bool IsActive() const noexcept;
        [[nodiscard]] ParticlePlayState GetPlayState() const noexcept;
        // 組を始めてから進めた秒数。速さを掛けたあとの値。
        [[nodiscard]] float GetTime() const noexcept;
        [[nodiscard]] float GetSpeed() const noexcept;

        // 大きい速さで、1 フレームに何千回も計算して止まるのを防ぐ。
        static constexpr float MAX_SPEED = 100.0f;

      private:
        // 組の部品を targets に集める。
        void CollectTargets(Scene& scene, std::span<const Guid> selection);
        void RemoveRows(Scene& scene, std::span<const entt::entity> entities);

        ParticlePlayState play_state = ParticlePlayState::Stopped;
        float speed = 1.0f;
        float time = 0.0f;
        bool restarts = false;
        // 前のフレームの組。毎フレーム確保しないように、2 つの配列を入れ替えて使い回す。
        // Entity で持たない。消えたエンティティの番号は読めず、シーンを作り直すと、Entity
        // の中のポインタが無効になるため。
        std::vector<entt::entity> previous_targets;
        std::vector<entt::entity> targets;
        // 前に組を集めたシーンの Scene::GetId。作り直したシーンの同じ番号を、同じ部品と見誤らないため。
        uint64_t scene_id = 0;
        std::vector<Guid> walk_stack;
    };
}
