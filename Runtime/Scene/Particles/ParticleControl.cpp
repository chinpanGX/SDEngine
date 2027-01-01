#include "pch.h"
#include "Scene/Particles/ParticleControl.h"

#include <algorithm>
#include <format>

#include "Core/Log.h"
#include "Scene/Hierarchy.h"
#include "Scene/Particles/ParticlePlayback.h"
#include "Scene/Scene.h"

namespace SDEngine::Scene
{
    namespace
    {
        void WarnOnce(Scene& scene, Entity entity, ParticleWarningReason reason, std::string_view text)
        {
            if (scene.GetOrCreateParticleScene().RecordWarning(entity, reason))
            {
                LogWarning("Particles", std::format("ParticleControl: {}。何もしない。", text));
            }
        }

        // 使えない相手なら、要る警告を出して nullptr を返す。
        [[nodiscard]] ParticleInstance* FindTarget(Scene& scene, Entity entity)
        {
            if (!entity.IsValid())
            {
                WarnOnce(scene, entity, ParticleWarningReason::Destroyed, "消したエンティティ");
                return nullptr;
            }
            if (!entity.Has<ParticleSystem>())
            {
                WarnOnce(scene, entity, ParticleWarningReason::NoParticleSystem, "Particle System が無い");
                return nullptr;
            }
            ParticleInstance* const instance = PrepareParticleInstance(scene, entity, scene.GetGravity());
            if (instance == nullptr)
            {
                WarnOnce(scene, entity, ParticleWarningReason::Disabled, "無効な Particle System");
            }
            return instance;
        }

        void PushChildren(std::vector<Guid>& walk_stack, Entity entity)
        {
            if (entity.Has<Children>())
            {
                const std::vector<Guid>& children = entity.Read<Children>().children;
                walk_stack.insert(walk_stack.end(), children.rbegin(), children.rend());
            }
        }

        // 自分と、targets で決まる子孫の部品に、function(Entity, ParticleInstance&) を呼ぶ。偽を返すと、そこで終える。
        // 行を足すと前の行の参照が無効になるので、部品ごとに引き直す。
        template <typename Function>
        void VisitTargets(Scene& scene, Entity entity, ParticleTargets targets, Function&& function)
        {
            ParticleInstance* const self = FindTarget(scene, entity);
            if (self == nullptr || !function(entity, *self) || targets == ParticleTargets::SelfOnly)
            {
                return;
            }
            std::vector<Guid>& walk_stack = scene.GetOrCreateParticleScene().GetWalkStack();
            walk_stack.clear();
            PushChildren(walk_stack, entity);
            while (!walk_stack.empty())
            {
                const std::optional<Entity> child = scene.FindEntity(walk_stack.back());
                walk_stack.pop_back();
                if (!child.has_value())
                {
                    continue;
                }
                if (child->Has<ParticleSystem>())
                {
                    ParticleInstance* const instance = PrepareParticleInstance(scene, *child, scene.GetGravity());
                    if (instance != nullptr && !function(*child, *instance))
                    {
                        return;
                    }
                }
                PushChildren(walk_stack, *child);
            }
        }

        void PlayInstance(Scene& scene, Entity entity, ParticleInstance& instance)
        {
            if (!instance.has_started)
            {
                StartParticleInstance(scene, entity, instance, scene.GetGravity(), true);
                return;
            }
            UpdateRegistration(scene, entity, instance, false);
            if (instance.is_registered)
            {
                // ほかの部品の粒からだけ出すので、自分では出し始めない。
                if (instance.play_state == ParticlePlayState::Paused)
                {
                    ResumeRegisteredInstance(instance);
                }
                return;
            }
            if (instance.play_state == ParticlePlayState::Paused && !instance.restarts_on_play)
            {
                instance.simulation.ResumeEmitting();
                EnterPlaying(instance);
                return;
            }
            // 出しているあいだの Play は、粒を残すので、Prewarm をしない。
            const bool is_emitting =
                instance.play_state == ParticlePlayState::Playing && instance.simulation.IsEmitting();
            if (entity.Read<ParticleSystem>().prewarm && !is_emitting)
            {
                StartParticleInstance(scene, entity, instance, scene.GetGravity(), true);
                return;
            }
            instance.simulation.Restart();
            instance.is_stop_action_pending = true;
            // 出すのをやめたあとも、粒が残るあいだは再生中のまま。そのあいだに動いた道にも、粒を並べない。
            if (!is_emitting)
            {
                instance.has_previous_world = false;
            }
            EnterPlaying(instance);
        }

        void PauseInstance(ParticleInstance& instance)
        {
            if (instance.play_state == ParticlePlayState::Stopped)
            {
                instance.restarts_on_play = true;
            }
            instance.play_state = ParticlePlayState::Paused;
        }

        void StopInstance(ParticleInstance& instance, ParticleStopMode mode)
        {
            instance.simulation.StopEmitting();
            if (mode == ParticleStopMode::StopEmittingAndClear)
            {
                instance.simulation.Clear();
                instance.play_state = ParticlePlayState::Stopped;
                instance.restarts_on_play = false;
            }
            else if (instance.play_state == ParticlePlayState::Paused)
            {
                instance.restarts_on_play = true;
            }
        }
    }

    ParticleControl::ParticleControl(Scene& target_scene, Entity target_entity)
        : scene(target_scene), entity(target_entity)
    {
    }

    void ParticleControl::Play(ParticleTargets targets)
    {
        VisitTargets(this->scene, this->entity, targets, [this](Entity target, ParticleInstance& instance) {
            PlayInstance(this->scene, target, instance);
            return true;
        });
    }

    void ParticleControl::Pause(ParticleTargets targets)
    {
        VisitTargets(this->scene, this->entity, targets, [](Entity, ParticleInstance& instance) {
            PauseInstance(instance);
            return true;
        });
    }

    void ParticleControl::Stop(ParticleTargets targets, ParticleStopMode mode)
    {
        VisitTargets(this->scene, this->entity, targets, [mode](Entity, ParticleInstance& instance) {
            StopInstance(instance, mode);
            return true;
        });
    }

    void ParticleControl::Clear(ParticleTargets targets)
    {
        VisitTargets(this->scene, this->entity, targets, [](Entity, ParticleInstance& instance) {
            instance.simulation.Clear();
            return true;
        });
    }

    void ParticleControl::Emit(uint32_t count)
    {
        ParticleInstance* const instance = FindTarget(this->scene, this->entity);
        if (instance == nullptr || count == 0)
        {
            return;
        }
        const Vector3 gravity = this->scene.GetGravity();
        if (!instance->has_started)
        {
            StartParticleInstance(this->scene, this->entity, *instance, gravity, true);
            instance->simulation.StopEmitting();
            // Prewarm の粒を残さない。
            instance->simulation.Clear();
            // Sub Emitters に登録された部品は、停止で始まる。
            EnterPlaying(*instance);
        }
        else if (instance->play_state != ParticlePlayState::Playing)
        {
            instance->simulation.StopEmitting();
            instance->is_stop_action_pending = true;
            EnterPlaying(*instance);
        }
        const Matrix4x4 world = ComputeParticleWorld(this->scene, this->entity);
        instance->simulation.Emit(this->entity.Read<ParticleSystem>(), count,
                                  MakeParticleStep(this->scene, this->entity, world, world, gravity, 0.0f));
    }

    bool ParticleControl::IsPlaying() const
    {
        const ParticleInstance* const instance = FindTarget(this->scene, this->entity);
        return instance != nullptr && instance->play_state == ParticlePlayState::Playing;
    }

    bool ParticleControl::IsEmitting() const
    {
        const ParticleInstance* const instance = FindTarget(this->scene, this->entity);
        return instance != nullptr && instance->play_state == ParticlePlayState::Playing &&
               instance->simulation.IsEmitting();
    }

    bool ParticleControl::IsAlive(ParticleTargets targets) const
    {
        bool is_alive = false;
        VisitTargets(this->scene, this->entity, targets, [&is_alive](Entity, const ParticleInstance& instance) {
            // 停止でも、スクリプトが書いた粒は残る。
            is_alive = instance.play_state != ParticlePlayState::Stopped || !instance.simulation.GetParticles().empty();
            return !is_alive;
        });
        return is_alive;
    }

    uint32_t ParticleControl::GetParticleCount() const
    {
        const ParticleInstance* const instance = FindTarget(this->scene, this->entity);
        return instance == nullptr ? 0 : static_cast<uint32_t>(instance->simulation.GetParticles().size());
    }

    uint32_t ParticleControl::GetParticles(std::span<Particle> particles) const
    {
        const ParticleInstance* const instance = FindTarget(this->scene, this->entity);
        if (instance == nullptr)
        {
            return 0;
        }
        const std::span<const Particle> source = instance->simulation.GetParticles();
        const size_t count = std::min(source.size(), particles.size());
        std::copy_n(source.begin(), count, particles.begin());
        return static_cast<uint32_t>(count);
    }

    void ParticleControl::SetParticles(std::span<const Particle> particles)
    {
        ParticleInstance* const instance = FindTarget(this->scene, this->entity);
        if (instance == nullptr)
        {
            return;
        }
        if (!instance->has_started)
        {
            // 粒の配列と種を用意するために始めるが、再生の状態は変えない。
            const ParticlePlayState play_state = instance->play_state;
            const bool restarts_on_play = instance->restarts_on_play;
            StartParticleInstance(this->scene, this->entity, *instance, this->scene.GetGravity(), true);
            instance->simulation.StopEmitting();
            // Prewarm の粒を残さない。
            instance->simulation.Clear();
            instance->play_state = play_state;
            instance->restarts_on_play = restarts_on_play;
            // 再生していない部品で、粒が 0 になっても、Stop Action を行わない。
            instance->is_stop_action_pending = false;
        }
        instance->simulation.SetParticles(particles);
    }
}
