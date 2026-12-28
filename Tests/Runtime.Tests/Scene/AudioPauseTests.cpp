#include <functional>
#include <memory>

#include <doctest/doctest.h>

#include "Scene/AudioTestHelpers.h"

using SDEngine::Tests::AudioFixture;
using SDEngine::Tests::CENTER_LEVEL;
using SDEngine::Tests::DEFAULT_AUDIO_CLIP;
using SDEngine::Tests::Near;
using SDEngine::Tests::Audio::IsAllZero;
namespace Scene = SDEngine::Scene;

namespace
{
    constexpr double POSITION_TOLERANCE = 0.02;

    std::function<void(Scene::SystemContext&)> pause_script;

    struct AudioPauseScriptSystem final : Scene::ISystem
    {
        void Update(Scene::SystemContext& context) override
        {
            if (pause_script)
            {
                pause_script(context);
            }
        }
    };

    // エディタと同じく、PlayController が決めた回し方で進める。
    class EditorPlay : public AudioFixture
    {
      public:
        EditorPlay()
        {
            this->AddListener();
            this->controller.SetState(Scene::PlayState::Playing);
        }

        ~EditorPlay()
        {
            pause_script = nullptr;
        }

        // frame_count フレーム進める。どのフレームの波形も 0 だったら true。
        bool Advance(uint32_t frame_count, bool steps = false)
        {
            bool is_silent = true;
            for (uint32_t frame = 0; frame < frame_count; ++frame)
            {
                if (steps)
                {
                    this->controller.RequestStep();
                }
                this->Run(1, this->controller.BeginFrame());
                is_silent = is_silent && IsAllZero(this->runner->GetAudioOutput().GetLastMix());
            }
            return is_silent;
        }

        Scene::PlayController controller;
    };
}

SDENGINE_SYSTEM(AudioPauseScriptSystem, SDEngine::FrameTiming::Simulation)

TEST_CASE("audio pause: pausing the editor holds the position")
{
    EditorPlay play;
    const Scene::Entity source = play.AddSource();
    CHECK_FALSE(play.Advance(30));
    CHECK(Near(play.PositionOf(source), 0.5, POSITION_TOLERANCE));

    play.controller.SetState(Scene::PlayState::Paused);
    // 止めた最初のフレームは、ノイズを出さないために、短い時間で 0 まで下げる。
    static_cast<void>(play.Advance(1));
    CHECK(play.Advance(29));
    CHECK(play.VoiceCount() == 1);
    CHECK(Near(play.PositionOf(source), 0.5, POSITION_TOLERANCE));

    play.controller.SetState(Scene::PlayState::Playing);
    CHECK_FALSE(play.Advance(6));
    CHECK(Near(play.PositionOf(source), 0.6, POSITION_TOLERANCE));
    CHECK(Near(play.LastPair().left, CENTER_LEVEL));
}

TEST_CASE("audio pause: stepping plays nothing")
{
    EditorPlay play;
    const Scene::Entity source = play.AddSource();
    static_cast<void>(play.Advance(30));
    play.controller.SetState(Scene::PlayState::Paused);
    static_cast<void>(play.Advance(1));

    uint32_t call_count = 0;
    pause_script = [&](Scene::SystemContext& context) {
        if (call_count++ == 0)
        {
            context.scene.GetOrCreateAudioScene().PlayOneShot(source, DEFAULT_AUDIO_CLIP);
        }
    };
    CHECK(play.Advance(10, true));
    // コマ送りのフレームで、スクリプトのシステムが動いている。
    CHECK(call_count == 10);
    CHECK(Near(play.PositionOf(source), 0.5, POSITION_TOLERANCE));

    play.controller.SetState(Scene::PlayState::Playing);
    CHECK_FALSE(play.Advance(10));
    CHECK(play.VoiceCount() == 2);
    CHECK(Near(play.LastPair().left, CENTER_LEVEL * 2.0f));
}

TEST_CASE("audio mute: muted output is silent but advances")
{
    EditorPlay play;
    Scene::AudioOutput& output = play.runner->GetAudioOutput();
    output.SetMuted(true);
    CHECK(output.IsMuted());
    const Scene::Entity source = play.AddSource();
    CHECK(play.Advance(30));
    CHECK(Near(play.PositionOf(source), 0.5, POSITION_TOLERANCE));

    play.holder.Replace(std::make_unique<Scene::Scene>());
    play.AddListener();
    const Scene::Entity next = play.AddSource();
    CHECK(play.Advance(10));
    CHECK(output.IsMuted());
    CHECK(play.PositionOf(next) > 0.1);

    output.SetMuted(false);
    CHECK_FALSE(play.Advance(10));
    CHECK(Near(play.LastPair().left, CENTER_LEVEL));
}
