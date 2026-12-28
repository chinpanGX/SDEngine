#include <array>
#include <optional>
#include <string>

#include <doctest/doctest.h>

#include "Scene/AudioTestHelpers.h"
#include "Scene/SceneManagerTestScene.h"

using SDEngine::FrameTiming;
using SDEngine::Tests::AUDIO_FRAME_SECONDS;
using SDEngine::Tests::AudioLogCapture;
using SDEngine::Tests::AudioPositionOf;
using SDEngine::Tests::AudioVoiceCount;
using SDEngine::Tests::CENTER_LEVEL;
using SDEngine::Tests::Near;
using SDEngine::Tests::SceneSwitchFixture;
using SDEngine::Tests::SwitchEntity;
using SDEngine::Tests::TestGuid;
namespace Scene = SDEngine::Scene;

namespace
{
    constexpr uint32_t LISTENER_A = 4001;
    constexpr uint32_t MUSIC = 4002;
    constexpr uint32_t LISTENER_B = 4003;

    std::string MakeAudioSwitchSceneA()
    {
        const std::array<SwitchEntity, 2> entities = {{
            {.id = LISTENER_A, .name = "Listener A"},
            {.id = MUSIC, .name = "Music"},
        }};
        return SDEngine::Tests::MakeSceneYaml(entities, {}, [](Scene::Scene& scene) {
            scene.FindEntity(TestGuid(LISTENER_A))->Add<Scene::AudioListener>(Scene::AudioListener{});
            scene.FindEntity(TestGuid(MUSIC))
                ->Add<Scene::AudioSource>(Scene::AudioSource{.audio_clip = SDEngine::Tests::DEFAULT_AUDIO_CLIP});
        });
    }

    std::string MakeAudioSwitchSceneB()
    {
        const std::array<SwitchEntity, 1> entities = {{{.id = LISTENER_B, .name = "Listener B"}}};
        return SDEngine::Tests::MakeSceneYaml(entities, {}, [](Scene::Scene& scene) {
            scene.FindEntity(TestGuid(LISTENER_B))->Add<Scene::AudioListener>(Scene::AudioListener{});
        });
    }

    // A で始めて、Music を 10 フレーム鳴らす。
    class AudioSwitchFixture
    {
      public:
        explicit AudioSwitchFixture(bool keeps_music)
        {
            this->provider.Set(SDEngine::Tests::DEFAULT_AUDIO_CLIP,
                               SDEngine::Tests::Audio::MakeConstantClip(SDEngine::Tests::DEFAULT_AUDIO_VALUE,
                                                                        SDEngine::Tests::Audio::SAMPLE_RATE));
            Scene::SetAudioClipProvider(&this->provider);
            this->base.delta_seconds = AUDIO_FRAME_SECONDS;
            this->base.runner->GetAudioOutput().SetCaptureEnabled(true);
            this->base.AddScene("A", MakeAudioSwitchSceneA());
            this->base.AddScene("B", MakeAudioSwitchSceneB());
            this->base.Start("A");
            if (keeps_music)
            {
                this->base.on_stage[static_cast<uint32_t>(FrameTiming::Simulation)] =
                    [this](Scene::SystemContext& context) { context.scene_manager->DontDestroyOnLoad(this->Music()); };
            }
            this->base.RunFrame();
            this->base.on_stage[static_cast<uint32_t>(FrameTiming::Simulation)] = {};
            for (int frame = 1; frame < 10; ++frame)
            {
                this->base.RunFrame();
            }
            REQUIRE(this->VoiceCount() == 1);
        }

        ~AudioSwitchFixture()
        {
            Scene::SetAudioClipProvider(nullptr);
        }

        // 次のフレームの Simulation で、切り替えを頼む。
        void RequestLoad(std::string name)
        {
            this->base.on_stage[static_cast<uint32_t>(FrameTiming::Simulation)] =
                [this, name = std::move(name)](Scene::SystemContext& context) {
                    context.scene_manager->LoadScene(name);
                    this->base.on_stage[static_cast<uint32_t>(FrameTiming::Simulation)] = {};
                };
        }

        [[nodiscard]] Scene::Entity Music()
        {
            return *this->base.scene.FindEntity(TestGuid(MUSIC));
        }

        [[nodiscard]] uint32_t VoiceCount()
        {
            return AudioVoiceCount(*this->base.runner);
        }

        [[nodiscard]] double MusicPosition()
        {
            return AudioPositionOf(*this->base.runner, this->base.scene, this->Music());
        }

        SDEngine::Tests::FakeAudioClipProvider provider;
        SceneSwitchFixture base{true};
    };
}

TEST_CASE("audio scene switch: a kept source continues")
{
    AudioLogCapture log;
    AudioSwitchFixture fixture(true);
    fixture.RequestLoad("B");
    double previous = fixture.MusicPosition();
    // 頼んだフレームと、切り替えたフレームから 5 フレーム。
    for (int frame = 0; frame < 6; ++frame)
    {
        fixture.base.RunFrame();
        const double position = fixture.MusicPosition();
        CHECK(Near(position - previous, AUDIO_FRAME_SECONDS));
        previous = position;
        for (const float value : fixture.base.runner->GetAudioOutput().GetLastMix())
        {
            REQUIRE(Near(value, CENTER_LEVEL));
        }
    }
    CHECK(fixture.base.scene.FindEntity(TestGuid(LISTENER_B)).has_value());
    CHECK_FALSE(fixture.base.scene.FindEntity(TestGuid(LISTENER_A)).has_value());
    CHECK(fixture.VoiceCount() == 1);
    CHECK(log.warnings.empty());
}

TEST_CASE("audio scene switch: other sources stop")
{
    AudioSwitchFixture fixture(false);
    fixture.RequestLoad("B");
    for (int frame = 0; frame < 6; ++frame)
    {
        fixture.base.RunFrame();
    }
    CHECK(fixture.base.scene.FindEntity(TestGuid(LISTENER_B)).has_value());
    CHECK(fixture.VoiceCount() == 0);
}

TEST_CASE("audio scene switch: reloading the same scene restarts")
{
    AudioSwitchFixture fixture(false);
    const uint32_t old_pick_id = fixture.Music().GetPickId();
    fixture.RequestLoad("A");
    // 頼んだフレームでは、まだ替わらない。
    fixture.base.RunFrame();
    REQUIRE(fixture.Music().GetPickId() == old_pick_id);
    fixture.base.RunFrame();
    REQUIRE(fixture.Music().GetPickId() != old_pick_id);
    CHECK(Near(fixture.MusicPosition(), AUDIO_FRAME_SECONDS));
    CHECK(fixture.VoiceCount() == 1);
}
