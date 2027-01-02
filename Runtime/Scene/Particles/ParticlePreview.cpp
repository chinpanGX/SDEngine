#include "pch.h"
#include "Scene/Particles/ParticlePreview.h"

#include <algorithm>
#include <cmath>

#include "Scene/Entity.h"
#include "Scene/FrameTime.h"
#include "Scene/Hierarchy.h"
#include "Scene/Particles/ParticlePlayback.h"
#include "Scene/Particles/ParticleSystem.h"
#include "Scene/Scene.h"

namespace SDEngine::Scene
{
    namespace
    {
        [[nodiscard]] entt::entity ToRowKey(Entity entity)
        {
            return static_cast<entt::entity>(entity.GetPickId() - 1u);
        }

        [[nodiscard]] bool IsFinished(const ParticleInstance& instance)
        {
            return !instance.simulation.IsEmitting() && instance.simulation.GetParticles().empty();
        }
    }

    void ParticlePreview::Play()
    {
        if (!this->IsActive() || this->play_state == ParticlePlayState::Playing)
        {
            return;
        }
        // 一時停止は続きから、停止は時刻 0 から。
        this->restarts = this->restarts || this->play_state == ParticlePlayState::Stopped;
        this->play_state = ParticlePlayState::Playing;
    }

    void ParticlePreview::Pause()
    {
        if (this->IsActive() && this->play_state == ParticlePlayState::Playing)
        {
            this->play_state = ParticlePlayState::Paused;
        }
    }

    void ParticlePreview::Restart()
    {
        if (this->IsActive())
        {
            this->play_state = ParticlePlayState::Playing;
            this->restarts = true;
        }
    }

    void ParticlePreview::Stop()
    {
        if (this->IsActive())
        {
            this->play_state = ParticlePlayState::Stopped;
            this->restarts = true;
        }
    }

    void ParticlePreview::SetSpeed(float value)
    {
        if (std::isfinite(value))
        {
            this->speed = std::clamp(value, 0.0f, MAX_SPEED);
        }
    }

    bool ParticlePreview::IsActive() const noexcept
    {
        return !this->targets.empty();
    }

    ParticlePlayState ParticlePreview::GetPlayState() const noexcept
    {
        return this->play_state;
    }

    float ParticlePreview::GetTime() const noexcept
    {
        return this->time;
    }

    float ParticlePreview::GetSpeed() const noexcept
    {
        return this->speed;
    }

    void ParticlePreview::CollectTargets(Scene& scene, std::span<const Guid> selection)
    {
        for (const Guid& selected : selection)
        {
            std::optional<Entity> root = scene.FindEntity(selected);
            if (!root.has_value() || !root->Has<ParticleSystem>())
            {
                continue;
            }
            // 直の親が部品を持つあいだだけ上がる。間に部品の無い親があれば、別の組になる。
            while (root->Has<Parent>())
            {
                const std::optional<Entity> parent = scene.FindEntity(root->Read<Parent>().parent);
                if (!parent.has_value() || !parent->Has<ParticleSystem>())
                {
                    break;
                }
                root = parent;
            }
            this->walk_stack.clear();
            this->walk_stack.push_back(root->GetGuid());
            while (!this->walk_stack.empty())
            {
                const std::optional<Entity> entity = scene.FindEntity(this->walk_stack.back());
                this->walk_stack.pop_back();
                if (!entity.has_value())
                {
                    continue;
                }
                if (entity->Has<ParticleSystem>())
                {
                    this->targets.push_back(ToRowKey(*entity));
                }
                if (entity->Has<Children>())
                {
                    const std::vector<Guid>& children = entity->Read<Children>().children;
                    this->walk_stack.insert(this->walk_stack.end(), children.rbegin(), children.rend());
                }
            }
        }
        // 2 つの選択が同じ組を指しても、部品を 1 度だけ進める。
        std::ranges::sort(this->targets);
        const auto duplicates = std::ranges::unique(this->targets);
        this->targets.erase(duplicates.begin(), duplicates.end());
    }

    void ParticlePreview::RemoveRows(Scene& scene, std::span<const entt::entity> entities)
    {
        ParticleScene* const particles = scene.GetParticleScene();
        if (particles == nullptr)
        {
            return;
        }
        for (const entt::entity entity : entities)
        {
            particles->Remove(entity);
        }
    }

    void ParticlePreview::Update(Scene& scene, std::span<const Guid> selection, bool is_stopped, float delta_seconds)
    {
        std::swap(this->previous_targets, this->targets);
        this->targets.clear();
        if (scene.GetId() != this->scene_id)
        {
            // 前の行は、前のシーンと一緒に消えている。
            this->previous_targets.clear();
            this->scene_id = scene.GetId();
        }
        if (is_stopped)
        {
            this->CollectTargets(scene, selection);
        }

        if (this->targets != this->previous_targets)
        {
            // 消えたエンティティの番号から Entity を作れないので、番号のまま消す。
            bool has_overlap = false;
            ParticleScene* const particles = scene.GetParticleScene();
            for (const entt::entity previous : this->previous_targets)
            {
                if (std::ranges::binary_search(this->targets, previous))
                {
                    has_overlap = true;
                }
                else if (particles != nullptr)
                {
                    particles->Remove(previous);
                }
            }
            if (!has_overlap)
            {
                this->time = 0.0f;
                this->play_state = ParticlePlayState::Playing;
                this->restarts = false;
                // 再生が残した行があっても、その粒を引き継がない。
                this->RemoveRows(scene, this->targets);
            }
        }
        if (this->targets.empty())
        {
            this->play_state = ParticlePlayState::Stopped;
            this->time = 0.0f;
            this->restarts = false;
            return;
        }
        if (this->restarts)
        {
            this->RemoveRows(scene, this->targets);
            this->time = 0.0f;
            this->restarts = false;
        }

        const float seconds = delta_seconds * this->speed;
        const FrameTime frame_time{.delta_seconds = seconds, .unscaled_delta_seconds = seconds};
        const Vector3 gravity = scene.GetGravity();
        ParticleScene& particles = scene.GetOrCreateParticleScene();
        particles.ClearSubSpawns();
        // 組の外の部品には出さない。
        particles.GetSubEmitterLinks().Build(scene, this->targets);
        uint32_t enabled_count = 0;
        for (const entt::entity target : this->targets)
        {
            // このフレームに集めた番号なので、必ず見つかる。
            const Entity entity = *scene.FindEntityByPickId(static_cast<uint32_t>(entt::to_integral(target)) + 1u);
            if (!entity.Read<ParticleSystem>().enabled || !IsActiveInHierarchy(scene, entity))
            {
                particles.Remove(target);
                continue;
            }
            ++enabled_count;
            // 行を足すか消すと、前の行の参照が無効になるので、部品ごとに引き直す。
            const ParticleInstance* const existing = particles.Find(target);
            if (this->play_state == ParticlePlayState::Stopped && (existing == nullptr || !existing->has_started))
            {
                continue;
            }
            ParticleInstance& instance = particles.GetOrCreate(target);
            if (!instance.has_started)
            {
                // Play On Awake は見ない。選ぶと、いつも動く。
                StartParticleInstance(scene, entity, instance, gravity, false);
            }
            UpdateRegistration(scene, entity, instance, true);
            // 試し再生は、エンティティを無効にも破棄にもしない。
            instance.is_stop_action_pending = false;
            if (IsFinished(instance))
            {
                instance.play_state = ParticlePlayState::Stopped;
            }
            else
            {
                if (this->play_state == ParticlePlayState::Playing && instance.play_state != ParticlePlayState::Playing)
                {
                    // 一時停止中に動いた道に、粒を並べない。
                    instance.has_previous_world = false;
                }
                instance.play_state = this->play_state;
            }
            const ParticleScales scales = ComputeParticleScales(scene, entity);
            instance.size_scale = scales.draw_size;
            instance.position_scale = scales.draw_position;
            if (instance.play_state == ParticlePlayState::Playing)
            {
                AdvanceParticleInstance(scene, entity, instance, gravity, frame_time, false);
            }
        }
        WarnSubEmitterCycles(scene);
        ApplySubSpawns(scene, gravity, frame_time, false);
        FinishSubEmitters(scene);
        // 組だけの表を、再生に使わない。
        particles.GetSubEmitterLinks().Clear();
        if (this->play_state != ParticlePlayState::Playing)
        {
            return;
        }
        this->time += seconds;
        // 親の最後の粒が消えたフレームに、子の粒が出る。そのため、出したあとに数える。
        uint32_t finished_count = 0;
        for (const entt::entity target : this->targets)
        {
            // 無効な部品の行は、上で消した。
            const ParticleInstance* const instance = particles.Find(target);
            if (instance != nullptr && IsFinished(*instance))
            {
                ++finished_count;
            }
        }
        // 無効な部品は数えない。全部が無効なら、有効に戻したときに粒が出るように、再生中のままにする。
        if (enabled_count > 0 && finished_count == enabled_count)
        {
            this->play_state = ParticlePlayState::Stopped;
        }
    }
}
