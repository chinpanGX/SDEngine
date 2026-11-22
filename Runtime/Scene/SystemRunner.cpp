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

    void SystemRunner::Run(Scene& scene, FrameAdvance advance)
    {
        TaskScheduler& scheduler = TaskScheduler::GetCurrent();
        const auto now = std::chrono::steady_clock::now();
        // コマ送りの 1 フレームは、実際の経過時間ではなく固定の時間を渡す（止めていた時間で結果が変わらないように）。
        const double delta_seconds = advance.is_step ? STEP_DELTA_SECONDS
                                     : this->has_run ? std::chrono::duration<double>(now - this->last_run_time).count()
                                                     : 0.0;
        this->last_run_time = now;
        this->has_run = true;

        SystemContext context{scene, delta_seconds, scheduler.GetFrameCount()};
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
