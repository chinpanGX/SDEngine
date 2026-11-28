#pragma once

#include "Scene/FrameTime.h"

namespace SDEngine::Scene
{
    class Scene;
    struct PlayInput;

    // システムの Update に渡す、そのフレームの情報。
    // Scene& はフレームごとに渡し、システムは持ち続けない（全体送りで Scene を持ち替えるため）。
    // time の経過時間は、Time Scale を掛けたあと。
    struct SystemContext
    {
        Scene& scene;
        FrameTime time;
        // 再生中か（Always のシステムが、停止中は状態を進めないために見る）。
        bool is_playing = false;
        // 再生中の入力。渡されないとき（テスト、入力の無い実行）は nullptr。
        PlayInput* play_input = nullptr;
    };

    class ISystem
    {
      public:
        ISystem() = default;
        ISystem(const ISystem&) = delete;
        ISystem& operator=(const ISystem&) = delete;
        virtual ~ISystem() = default;

        virtual void Update(SystemContext& context) = 0;
    };
}
