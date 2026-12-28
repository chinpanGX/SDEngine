#pragma once

#include <array>
#include <chrono>
#include <memory>
#include <string>
#include <vector>

#include "Asset/PhysicsManagerFile.h"
#include "Core/FrameTiming.h"
#include "Scene/Audio/AudioOutput.h"
#include "Scene/FixedStepClock.h"
#include "Scene/GameClock.h"
#include "Scene/PlayController.h"
#include "Scene/SystemSchedule.h"

namespace SDEngine::Scene
{
    class Scene;
    class SceneManager;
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
        // FixedUpdate の段階は、Initialization のあとに、ためた時間で刻める回数だけ回す。再生していないときは回さない。
        // 刻みの回数と、FixedUpdate に渡す 1
        // 刻みの時間は、フレームの始めに決める。途中で刻みの時間を変えても、次のフレームから効く。
        void Run(Scene& scene, bool is_playing);
        // play_input は、SystemContext::play_input としてシステムに渡す（無ければ nullptr）。
        void Run(Scene& scene, FrameAdvance advance, PlayInput* play_input = nullptr);
        // 前のフレームからの経過時間（コマ送りのフレームでは使わない）を外から渡す。テストは固定の値で回せる。
        void Run(Scene& scene, FrameAdvance advance, float raw_delta_seconds, PlayInput* play_input = nullptr);

        // Time Scale を持つ時計。EditorLink が SetTimeScale を受けて、フレームの先頭で値を変える。
        [[nodiscard]] GameClock& GetGameClock();

        // 一定の時間刻みの時計。1 刻みの時間を変えるときに使う。
        [[nodiscard]] FixedStepClock& GetFixedStepClock();

        // 物理の設定の写しを持ち、SystemContext::physics_settings としてシステムに渡す。1 刻みの時間は、FixedStepClock
        // に渡す。次の Run から効く。
        void SetPhysicsSettings(const Asset::PhysicsManagerSettings& settings);

        // Run の最初に manager の BeginFrame を呼び、SystemContext::scene_manager としてシステムに渡す。
        // manager は、この SystemRunner より長く残す。
        void SetSceneManager(SceneManager* manager) noexcept;

        // 音の出口。SystemContext::audio_output としてシステムに渡す。装置を使う実行は、最初の Run の前に
        // UseDevice を呼ぶ。
        [[nodiscard]] AudioOutput& GetAudioOutput() noexcept;

        [[nodiscard]] std::array<std::vector<std::string>, FRAME_TIMING_COUNT> GetExecutionOrder() const;

      private:
        struct Entry
        {
            std::string name;
            SystemRunMode run_mode = SystemRunMode::PlayingOnly;
            std::unique_ptr<ISystem> system;
        };

        void RunStage(FrameTiming timing, SystemContext& context, bool run_play_only);

        std::array<std::vector<Entry>, FRAME_TIMING_COUNT> stages;
        GameClock game_clock;
        FixedStepClock fixed_step_clock;
        Asset::PhysicsManagerSettings physics_settings;
        SceneManager* scene_manager = nullptr;
        AudioOutput audio_output;
        std::chrono::steady_clock::time_point last_run_time;
        bool has_run = false;
    };
}
