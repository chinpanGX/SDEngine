#pragma once

#include "Scene/System.h"

namespace SDEngine::Scene
{
    // Game View の入力を、SystemContext::play_input に写す（FR-PLAY-01）。
    // Initialization の段階で、停止中も動く（Always）。再生中（コマ送りのフレームを含む）で、Game View
    // にフォーカスがあるときだけ値を入れ、ほかのときは空にする。停止中にたまった入力は、毎フレーム捨てる
    // （再生を始めたフレームに流れ込まないように）。play_input が無ければ何もしない。
    class PlayInputSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;
    };
}
