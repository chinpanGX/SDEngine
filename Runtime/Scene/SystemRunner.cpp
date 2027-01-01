#include "pch.h"
#include "Scene/SystemRunner.h"

#include "Core/Assert.h"
#include "Core/TaskScheduler.h"
#include "Scene/Physics/PhysicsScene.h"
#include "Scene/PlayerPrefs.h"
#include "Scene/Scene.h"
#include "Scene/SceneManager.h"

namespace SDEngine::Scene
{
    SystemRunner::SystemRunner(const SystemSchedule& schedule)
    {
        for (uint32_t stage = 0; stage < FRAME_TIMING_COUNT; ++stage)
        {
            const auto descs = schedule.GetSystems(static_cast<FrameTiming>(stage));
            this->stages[stage].reserve(descs.size());
            for (const SystemDesc& desc : descs)
            {
                Check(static_cast<bool>(desc.factory), "システムを作る関数が無い");
                this->stages[stage].push_back(Entry{desc.name, desc.run_mode, desc.factory()});
            }
        }
    }

    void SystemRunner::Run(Scene& scene, bool is_playing)
    {
        this->Run(scene, FrameAdvance{.run_play_only = is_playing, .is_step = false});
    }

    void SystemRunner::Run(Scene& scene, FrameAdvance advance, PlayInput* play_input)
    {
        const auto now = std::chrono::steady_clock::now();
        const float real_delta_seconds =
            this->has_run ? std::chrono::duration<float>(now - this->last_run_time).count() : 0.0f;
        this->last_run_time = now;
        this->has_run = true;
        this->Run(scene, advance, real_delta_seconds, play_input);
    }

    GameClock& SystemRunner::GetGameClock()
    {
        return this->game_clock;
    }

    FixedStepClock& SystemRunner::GetFixedStepClock()
    {
        return this->fixed_step_clock;
    }

    void SystemRunner::SetPhysicsSettings(const Asset::PhysicsManagerSettings& settings)
    {
        this->physics_settings = settings;
        this->fixed_step_clock.SetStepSeconds(settings.fixed_timestep);
    }

    void SystemRunner::RunStage(FrameTiming timing, SystemContext& context, bool run_play_only)
    {
        // 待っているタスクの続きも、この段階の経過時間を読む。
        context.scene.SetStageDeltaSeconds(context.time.delta_seconds);
        // 待っているタスクの続きが、その段階のシステムより先に動く。
        TaskScheduler::GetCurrent().RunTiming(timing);
        for (Entry& entry : this->stages[static_cast<uint32_t>(timing)])
        {
            if (run_play_only || entry.run_mode == SystemRunMode::Always)
            {
                entry.system->Update(context);
            }
        }
    }

    void SystemRunner::Run(Scene& scene, FrameAdvance advance, float raw_delta_seconds, PlayInput* play_input)
    {
        // シーンの切り替えと新しい再生が値を使うより前に、前の再生の値を書く。
        if (advance.restarts_play)
        {
            ReleasePlayerPrefs();
            // 前の再生で変えたグループの値を、次の再生に持ち込まない。
            this->audio_output.GetMixers().Reset();
        }
        // コマ送りの 1 フレームは、実際の経過時間ではなく固定の時間を渡す（止めていた時間で結果が変わらないように）。
        // 時計を進める前に切り替える。待っているタスクの再開と Initialization が、新しいシーンで動くようにするため。
        if (this->scene_manager != nullptr)
        {
            this->scene_manager->BeginFrame(scene, advance);
        }
        // 再生していないフレームでも、前のフレームの知らせを残さない。
        if (PhysicsScene* physics = scene.GetPhysicsScene(); physics != nullptr)
        {
            physics->BeginFrame();
        }
        const float delta_seconds = advance.is_step ? STEP_DELTA_SECONDS : raw_delta_seconds;

        const FrameTime time = this->game_clock.Advance(delta_seconds);

        if (advance.restarts_play)
        {
            this->fixed_step_clock.Reset();
        }
        // 刻みの回数と 1 刻みの時間は、ここで一緒に決める。システムが途中で刻みの時間を変えても、
        // 回数 × 渡す時間が、ためた時間から引いた分と合う。
        const float step_seconds = this->fixed_step_clock.GetStepSeconds();
        const uint32_t step_count = advance.run_play_only ? this->fixed_step_clock.Advance(time.delta_seconds) : 0;

        SystemContext context{
            scene, time, advance.run_play_only, play_input, &this->fixed_step_clock, &this->physics_settings};
        // 1 刻みにかかる実時間は、刻みの時間を Time Scale で割った値。Time Scale が 0 のフレームは刻まないので、
        // 値は使われない。0 で割らないように、0 を入れる。
        const float time_scale = this->game_clock.GetTimeScale();
        const float unscaled_step_seconds = time_scale > 0.0f ? step_seconds / time_scale : 0.0f;
        SystemContext fixed_context{scene,
                                    FrameTime{step_seconds, time.frame_index, unscaled_step_seconds},
                                    advance.run_play_only,
                                    play_input,
                                    &this->fixed_step_clock,
                                    &this->physics_settings};

        context.scene_manager = this->scene_manager;
        fixed_context.scene_manager = this->scene_manager;
        context.is_step = advance.is_step;
        fixed_context.is_step = advance.is_step;
        context.audio_output = &this->audio_output;
        fixed_context.audio_output = &this->audio_output;

        // Simulation より前の段のスクリプトも、このフレームの重力で粒を始められるようにする。
        scene.SetGravity(this->physics_settings.gravity);
        // 再生中のフレームだけ、最初の刻みより前の物理の検索が、世界を作れるようにする。
        scene.SetPlayPhysicsSettings(advance.run_play_only ? &this->physics_settings : nullptr);
        this->RunStage(FrameTiming::Initialization, context, advance.run_play_only);
        // 刻まないフレームでは、待っているタスクも再開しない（再生していないときに、物理の続きを動かさない）。
        for (uint32_t step = 0; step < step_count; ++step)
        {
            // システムにはできない。待っていたコルーチンは、その段階のどのシステムよりも先に動くため。
            if (PhysicsScene* physics = scene.GetPhysicsScene(); physics != nullptr)
            {
                physics->RestoreStepPoses();
                physics->SetInFixedUpdate(true);
            }
            this->RunStage(FrameTiming::FixedUpdate, fixed_context, advance.run_play_only);
        }
        // 世界は、刻みの途中でできることがあるので、引き直す。
        if (PhysicsScene* physics = scene.GetPhysicsScene(); physics != nullptr)
        {
            physics->SetInFixedUpdate(false);
        }
        this->RunStage(FrameTiming::Simulation, context, advance.run_play_only);
        this->RunStage(FrameTiming::Presentation, context, advance.run_play_only);
        scene.SetStageDeltaSeconds(0.0f);
        // Scene がこの SystemRunner より長く残っても、消えた設定を指さないようにする。
        scene.SetPlayPhysicsSettings(nullptr);
    }

    void SystemRunner::SetSceneManager(SceneManager* manager) noexcept
    {
        this->scene_manager = manager;
    }

    AudioOutput& SystemRunner::GetAudioOutput() noexcept
    {
        return this->audio_output;
    }

    std::array<std::vector<std::string>, FRAME_TIMING_COUNT> SystemRunner::GetExecutionOrder() const
    {
        std::array<std::vector<std::string>, FRAME_TIMING_COUNT> order;
        for (uint32_t stage = 0; stage < FRAME_TIMING_COUNT; ++stage)
        {
            for (const Entry& entry : this->stages[stage])
            {
                order[stage].push_back(entry.name);
            }
        }
        return order;
    }
}
