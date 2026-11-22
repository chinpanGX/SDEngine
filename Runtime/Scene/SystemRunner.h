#pragma once

#include <array>
#include <chrono>
#include <memory>
#include <string>
#include <vector>

#include "Core/FrameTiming.h"
#include "Scene/PlayController.h"
#include "Scene/SystemSchedule.h"

namespace SDEngine::Scene
{
    class Scene;

    // 毎フレーム、段階の順にシステムを実行する。並列にはしない（Q-ECS-04）。
    // システムの実体は作るときに作って持ち、Run では確保しない（D-ENG-37）。
    class SystemRunner
    {
      public:
        explicit SystemRunner(const SystemSchedule& schedule);

        // メインスレッドで、フレームの最初の TaskScheduler::BeginFrame() のあとに呼ぶ。
        // 各段階の前に、その段階で再開を待つタスクを再開する（FR-TASK-03）。
        // is_playing が偽のとき（FrameAdvance では run_play_only が偽のとき）は、PlayingOnly
        // のシステムを飛ばす（D-ECS-09）。 advance.is_step のフレームは、経過時間を STEP_DELTA_SECONDS にする。
        void Run(Scene& scene, bool is_playing);
        void Run(Scene& scene, FrameAdvance advance);

        [[nodiscard]] std::array<std::vector<std::string>, FRAME_TIMING_COUNT> GetExecutionOrder() const;

      private:
        struct Entry
        {
            std::string name;
            SystemRunMode run_mode = SystemRunMode::PlayingOnly;
            std::unique_ptr<ISystem> system;
        };

        std::array<std::vector<Entry>, FRAME_TIMING_COUNT> stages;
        std::chrono::steady_clock::time_point last_run_time;
        bool has_run = false;
    };
}
