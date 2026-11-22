#pragma once

#include "Scene/PlayState.h"

namespace SDEngine::Scene
{
    // コマ送りの 1 フレームでシステムに渡す経過時間（秒）。固定の 1/60 秒（60 fps の 1 フレーム。NFR-07）。
    // 実際の経過時間は使わない（止めていた時間の長さで結果が変わるため）。Time Scale は GameClock が掛ける
    // （FR-TIME-03）。
    inline constexpr float STEP_DELTA_SECONDS = 1.0f / 60.0f;

    // そのフレームの回し方。
    struct FrameAdvance
    {
        // 「再生中だけ」のシステムを回すか（D-ECS-09）。「常に」のシステムは、これに関わらず回す。
        bool run_play_only = false;
        // コマ送りの 1 フレームか（経過時間は STEP_DELTA_SECONDS にする）。
        bool is_step = false;
    };

    // 再生の状態を持ち、フレームごとにシステムの回し方を決める。毎フレーム呼ばれるので、確保しない（D-ENG-37）。
    class PlayController
    {
      public:
        void SetState(PlayState new_state);
        [[nodiscard]] PlayState GetState() const;

        // Paused のときだけ受ける（ほかの状態では何もしない）。次の BeginFrame が 1 フレームだけ進める。
        void RequestStep();

        // フレームの先頭で 1 回呼ぶ。
        [[nodiscard]] FrameAdvance BeginFrame();

      private:
        PlayState state = PlayState::Stopped;
        bool step_requested = false;
    };
}
