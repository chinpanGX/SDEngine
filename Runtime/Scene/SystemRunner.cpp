#include "pch.h"
#include "Scene/SystemRunner.h"

#include "Core/Assert.h"
#include "Core/TaskScheduler.h"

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

    void SystemRunner::Run(Scene& scene, FrameAdvance advance, float raw_delta_seconds, PlayInput* play_input)
    {
        TaskScheduler& scheduler = TaskScheduler::GetCurrent();
        // コマ送りの 1 フレームは、実際の経過時間ではなく固定の時間を渡す（止めていた時間で結果が変わらないように）。
        const float delta_seconds = advance.is_step ? STEP_DELTA_SECONDS : raw_delta_seconds;

        SystemContext context{scene, this->game_clock.Advance(delta_seconds), advance.run_play_only, play_input};
        for (uint32_t stage = 0; stage < FRAME_TIMING_COUNT; ++stage)
        {
            // 待っているタスクの続きが、その段階のシステムより先に動く（FR-TASK-03）。
            scheduler.RunTiming(static_cast<FrameTiming>(stage));
            for (Entry& entry : this->stages[stage])
            {
                if (advance.run_play_only || entry.run_mode == SystemRunMode::Always)
                {
                    entry.system->Update(context);
                }
            }
        }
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
