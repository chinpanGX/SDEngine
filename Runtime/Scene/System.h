#pragma once

#include "Scene/FrameTime.h"

namespace SDEngine::Asset
{
    struct PhysicsManagerSettings;
}

namespace SDEngine::Scene
{
    class AudioOutput;
    class FixedStepClock;
    class Scene;
    class SceneManager;
    struct PlayInput;

    // システムの Update に渡す、そのフレームの情報。
    // Scene& はフレームごとに渡し、システムは持ち続けない（全体送りで Scene を持ち替えるため）。
    // time の経過時間は、Time Scale を掛けたあと。FixedUpdate の段階では、1 刻みの時間。
    struct SystemContext
    {
        Scene& scene;
        FrameTime time;
        // 再生中か（Always のシステムが、停止中は状態を進めないために見る）。
        bool is_playing = false;
        // 再生中の入力。渡されないとき（テスト、入力の無い実行）は nullptr。
        PlayInput* play_input = nullptr;
        // 一定の時間刻みの時計（補間が、割合とためた時間を読む）。SystemRunner を通さずに作ったときは nullptr。
        const FixedStepClock* fixed_clock = nullptr;
        // 物理の設定。SystemRunner を通せば、設定を読んでいなくても既定の値を指す。通さずに作ったときは nullptr。
        const Asset::PhysicsManagerSettings* physics_settings = nullptr;
        // シーンの切り替え。SystemRunner を通せば、実行の入口がつないだものを指す。つないでいなければ nullptr。
        SceneManager* scene_manager = nullptr;
        // コマ送りのフレームか。
        bool is_step = false;
        // 音の出口。SystemRunner を通さずに作ったときは nullptr。
        AudioOutput* audio_output = nullptr;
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
