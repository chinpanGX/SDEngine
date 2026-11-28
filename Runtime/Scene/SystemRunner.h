#pragma once

#include <array>
#include <chrono>
#include <memory>
#include <string>
#include <vector>

#include "Core/FrameTiming.h"
#include "Scene/GameClock.h"
#include "Scene/PlayController.h"
#include "Scene/SystemSchedule.h"

namespace SDEngine::Scene
{
    class Scene;
    struct PlayInput;

    // 毎フレーム、段階の順にシステムを実行する。並列にはしない。
    // システムの実体は作るときに作って持ち、Run では確保しない。
    class SystemRunner
    {
      public:
        explicit SystemRunner(const SystemSchedule& schedule);

        // メインスレッドで、フレームの最初の TaskScheduler::BeginFrame() のあとに呼ぶ。
        // 各段階の前に、その段階で再開を待つタスクを再開する。
        // is_playing が偽のとき（FrameAdvance では run_play_only が偽のとき）は、PlayingOnly
        // のシステムを飛ばす。 advance.is_step のフレームは、経過時間を STEP_DELTA_SECONDS にする。
        // システムに渡す経過時間には、GameClock の Time Scale を掛ける。
        void Run(Scene& scene, bool is_playing);
        // play_input は、SystemContext::play_input としてシステムに渡す（無ければ nullptr）。
        void Run(Scene& scene, FrameAdvance advance, PlayInput* play_input = nullptr);
        // 前のフレームからの経過時間（コマ送りのフレームでは使わない）を外から渡す。テストは固定の値で回せる。
        void Run(Scene& scene, FrameAdvance advance, float raw_delta_seconds, PlayInput* play_input = nullptr);

        // Time Scale を持つ時計。EditorLink が SetTimeScale を受けて、フレームの先頭で値を変える。
        [[nodiscard]] GameClock& GetGameClock();

        [[nodiscard]] std::array<std::vector<std::string>, FRAME_TIMING_COUNT> GetExecutionOrder() const;

      private:
        struct Entry
        {
            std::string name;
            SystemRunMode run_mode = SystemRunMode::PlayingOnly;
            std::unique_ptr<ISystem> system;
        };

        std::array<std::vector<Entry>, FRAME_TIMING_COUNT> stages;
        GameClock game_clock;
        std::chrono::steady_clock::time_point last_run_time;
        bool has_run = false;
    };
}
