#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AssetGuid.h"
#include "Asset/AssetRegistry.h"
#include "Asset/AudioMixerFile.h"
#include "Audio/AudioVoice.h"
#include "Common/AllocationCounter.h"
#include "Common/TemporaryDirectory.h"
#include "Common/TestFiles.h"
#include "Runtime/AudioMixerLibrary.h"
#include "Scene/Audio/AudioMixerControl.h"
#include "Scene/AudioTestHelpers.h"
#include "Scene/SceneManagerTestScene.h"

using SDEngine::AssetRef;
using SDEngine::Guid;
using SDEngine::Tests::AudioFixture;
using SDEngine::Tests::AudioLogCapture;
using SDEngine::Tests::CENTER_LEVEL;
using SDEngine::Tests::DEFAULT_AUDIO_CLIP;
using SDEngine::Tests::Near;
using SDEngine::Tests::SceneSwitchFixture;
using SDEngine::Tests::SwitchEntity;
using SDEngine::Tests::TestGuid;
namespace Asset = SDEngine::Asset;
namespace Scene = SDEngine::Scene;

namespace
{
    // グループと Snapshot の並びの番号。
    constexpr uint32_t MASTER = 0;
    constexpr uint32_t BGM = 1;
    constexpr uint32_t VOICE = 3;
    constexpr uint32_t S0 = 0;
    constexpr uint32_t S1 = 1;
    constexpr uint32_t S2 = 2;
    constexpr uint32_t S3 = 3;

    constexpr std::array<int64_t, 4> GROUP_FILE_IDS = {24300002, 24300010, 24300012, 24300014};
    constexpr int64_t NEW_GROUP_FILE_ID = 24300100;
    constexpr int64_t MIXER_FILE_ID = 24100000;
    constexpr uint32_t WARM_UP_FRAMES = 10;
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    constexpr float INFINITE_VALUE = std::numeric_limits<float>::infinity();

    const AssetRef MIXER{TestGuid(4970), MIXER_FILE_ID};
    const AssetRef MISSING_MIXER{TestGuid(4971), MIXER_FILE_ID};

    using MixerDesc = std::shared_ptr<Asset::AudioMixerDesc>;

    // Master > (Bgm、Se、Voice)。Snapshot は S0〜S3。
    [[nodiscard]] MixerDesc MakeMixer()
    {
        auto desc = std::make_shared<Asset::AudioMixerDesc>();
        desc->groups = {{.file_id = GROUP_FILE_IDS[0], .name = "Master", .parent = -1},
                        {.file_id = GROUP_FILE_IDS[1], .name = "Bgm", .parent = 0},
                        {.file_id = GROUP_FILE_IDS[2], .name = "Se", .parent = 0},
                        {.file_id = GROUP_FILE_IDS[3], .name = "Voice", .parent = 0}};
        desc->snapshots = {{.file_id = 24500006, .name = "S0", .volumes = {0.0f, 0.0f, 0.0f, 0.0f}},
                           {.file_id = 24500008, .name = "S1", .volumes = {0.0f, -20.0f, -10.0f, -12.0f}},
                           {.file_id = 24500010, .name = "S2", .volumes = {0.0f, -40.0f, -30.0f, -24.0f}},
                           {.file_id = 24500012, .name = "S3", .volumes = {0.0f, -80.0f, -10.0f, -12.0f}}};
        desc->start_snapshot = 0;
        desc->exposed_parameters = {{.name = "BgmVolume", .group = 1}, {.name = "SeVolume", .group = 2}};
        return desc;
    }

    // Bgm の音量に、名前を 2 つ付ける。
    [[nodiscard]] MixerDesc MakeTwoNameMixer(bool is_reversed = false)
    {
        MixerDesc desc = MakeMixer();
        desc->exposed_parameters = {{.name = "BgmVolume", .group = 1}, {.name = "BgmVolume2", .group = 1}};
        if (is_reversed)
        {
            std::ranges::reverse(desc->exposed_parameters);
        }
        return desc;
    }

    [[nodiscard]] AssetRef GroupRef(uint32_t group)
    {
        return AssetRef{MIXER.guid, GROUP_FILE_IDS[group]};
    }

    [[nodiscard]] double ToGain(double decibels)
    {
        return std::pow(10.0, decibels / 20.0);
    }

    [[nodiscard]] bool IsVolume(std::optional<float> actual, double expected)
    {
        return actual.has_value() && Near(*actual, expected, 0.01);
    }

    [[nodiscard]] bool IsGain(double actual, double expected)
    {
        return Near(actual, expected, std::max(expected * 0.05, 0.00001));
    }

    std::function<void(Scene::SystemContext&)> mixer_script;

    struct AudioMixerScriptSystem final : Scene::ISystem
    {
        void Update(Scene::SystemContext& context) override
        {
            if (mixer_script)
            {
                mixer_script(context);
            }
        }
    };

    // 1 つの Audio Source を鳴らして、呼び出しの前のフレームまで進めたところ。
    class MixerRig : public AudioFixture
    {
      public:
        explicit MixerRig(MixerDesc desc = MakeMixer(), uint32_t group = BGM, uint32_t warm_up_frames = WARM_UP_FRAMES)
        {
            this->mixers.Set(MIXER.guid, std::move(desc));
            this->AddListener();
            this->source = this->AddSource(
                Scene::AudioSource{.audio_clip = DEFAULT_AUDIO_CLIP, .output = GroupRef(group), .loop = true});
            this->Run(warm_up_frames);
        }

        ~MixerRig()
        {
            mixer_script = nullptr;
        }

        [[nodiscard]] Scene::AudioMixerControl& Mixers()
        {
            return this->runner->GetAudioOutput().GetMixers();
        }

        bool Set(float value, std::string_view name = "BgmVolume")
        {
            return this->Mixers().SetFloat(MIXER, name, value);
        }

        [[nodiscard]] std::optional<float> Get(std::string_view name = "BgmVolume")
        {
            return this->Mixers().GetFloat(MIXER, name);
        }

        bool Clear(std::string_view name = "BgmVolume")
        {
            return this->Mixers().ClearFloat(MIXER, name);
        }

        bool Move(std::string_view snapshot, float seconds)
        {
            return this->Mixers().TransitionTo(MIXER, snapshot, seconds);
        }

        // グループを通さないときに対する倍率。
        [[nodiscard]] double Gain()
        {
            return static_cast<double>(this->LastPair().left) / static_cast<double>(CENTER_LEVEL);
        }

        // エディタと同じく、PlayController が決めた回し方で進める。
        void Play(uint32_t frame_count)
        {
            for (uint32_t frame = 0; frame < frame_count; ++frame)
            {
                this->Run(1, this->controller.BeginFrame());
            }
        }

        std::optional<Scene::Entity> source;
        Scene::PlayController controller;
    };

    // frame_count フレーム進めて、1 フレームごとの変化のいちばん大きい値を返す。
    [[nodiscard]] double MaxStep(MixerRig& rig, uint32_t frame_count)
    {
        double max_step = 0.0;
        float previous = rig.Get().value_or(NOT_A_NUMBER);
        for (uint32_t frame = 0; frame < frame_count; ++frame)
        {
            rig.Run(1);
            const float current = rig.Get().value_or(NOT_A_NUMBER);
            max_step = std::max(max_step, static_cast<double>(std::abs(current - previous)));
            previous = current;
        }
        return max_step;
    }

    // Bgm が S0 で 0、S1 で -20 の .mixer。
    constexpr std::string_view MIXER_TEXT = "%YAML 1.1\n"
                                            "%TAG !u! tag:unity3d.com,2011:\n"
                                            "--- !u!241 &24100000\n"
                                            "AudioMixerController:\n"
                                            "  m_Name: Test\n"
                                            "  m_MasterGroup: {fileID: 24300002}\n"
                                            "  m_Snapshots:\n"
                                            "  - {fileID: 24500006}\n"
                                            "  - {fileID: 24500008}\n"
                                            "  m_StartSnapshot: {fileID: 24500006}\n"
                                            "  m_ExposedParameters:\n"
                                            "  - guid: b0000000000000000000000000000002\n"
                                            "    name: BgmVolume\n"
                                            "--- !u!243 &24300002\n"
                                            "AudioMixerGroupController:\n"
                                            "  m_Name: Master\n"
                                            "  m_Children:\n"
                                            "  - {fileID: 24300010}\n"
                                            "  m_Volume: b0000000000000000000000000000001\n"
                                            "--- !u!243 &24300010\n"
                                            "AudioMixerGroupController:\n"
                                            "  m_Name: Bgm\n"
                                            "  m_Children: []\n"
                                            "  m_Volume: b0000000000000000000000000000002\n"
                                            "--- !u!245 &24500006\n"
                                            "AudioMixerSnapshotController:\n"
                                            "  m_Name: S0\n"
                                            "  m_FloatValues:\n"
                                            "    b0000000000000000000000000000002: 0\n"
                                            "--- !u!245 &24500008\n"
                                            "AudioMixerSnapshotController:\n"
                                            "  m_Name: S1\n"
                                            "  m_FloatValues:\n"
                                            "    b0000000000000000000000000000002: -20\n";

    // 音と Audio Mixer の偽物を、自分が生きているあいだだけ入口に置く。
    struct FakeProviders
    {
        FakeProviders()
        {
            this->clips.Set(DEFAULT_AUDIO_CLIP,
                            SDEngine::Tests::Audio::MakeConstantClip(SDEngine::Tests::DEFAULT_AUDIO_VALUE,
                                                                     SDEngine::Tests::Audio::SAMPLE_RATE));
            this->mixers.Set(MIXER.guid, MakeMixer());
            Scene::SetAudioClipProvider(&this->clips);
            Scene::SetAudioMixerProvider(&this->mixers);
        }

        ~FakeProviders()
        {
            Scene::SetAudioClipProvider(nullptr);
            Scene::SetAudioMixerProvider(nullptr);
        }

        SDEngine::Tests::FakeAudioClipProvider clips;
        SDEngine::Tests::FakeAudioMixerProvider mixers;
    };

    // Listener と、Output が Bgm の Audio Source だけのシーン。
    [[nodiscard]] std::string MakeMusicScene(uint32_t listener, uint32_t music)
    {
        const std::array<SwitchEntity, 2> entities = {{
            {.id = listener, .name = "Listener"},
            {.id = music, .name = "Music"},
        }};
        return SDEngine::Tests::MakeSceneYaml(entities, {}, [&](Scene::Scene& scene) {
            scene.FindEntity(TestGuid(listener))->Add<Scene::AudioListener>(Scene::AudioListener{});
            scene.FindEntity(TestGuid(music))
                ->Add<Scene::AudioSource>(
                    Scene::AudioSource{.audio_clip = DEFAULT_AUDIO_CLIP, .output = GroupRef(BGM), .loop = true});
        });
    }
}

SDENGINE_SYSTEM(AudioMixerScriptSystem, SDEngine::FrameTiming::Simulation)

TEST_CASE("audio mixer control: set float changes the next frame")
{
    MixerRig rig;
    CHECK(rig.Set(-20.0f));
    CHECK(rig.Get() == -20.0f);
    rig.Run(1);
    CHECK(Near(rig.Gain(), 0.1));
    CHECK(rig.Get() == -20.0f);
}

TEST_CASE("audio mixer control: unknown names are refused")
{
    MixerRig rig;
    CHECK_FALSE(rig.Set(-20.0f, "Missing"));
    CHECK_FALSE(rig.Get("Missing").has_value());
    CHECK_FALSE(rig.Clear("Missing"));
    CHECK_FALSE(rig.Move("Missing", 0.0f));
    CHECK_FALSE(rig.Mixers().SetFloat(MISSING_MIXER, "BgmVolume", -20.0f));
    CHECK_FALSE(rig.Mixers().GetFloat(MISSING_MIXER, "BgmVolume").has_value());
    CHECK_FALSE(rig.Mixers().ClearFloat(MISSING_MIXER, "BgmVolume"));
    CHECK_FALSE(rig.Mixers().TransitionTo(MISSING_MIXER, "S1", 0.0f));
    rig.Run(1);
    CHECK_FALSE(rig.Get("Missing").has_value());
    CHECK(IsVolume(rig.Get(), 0.0));
    CHECK(Near(rig.Gain(), 1.0));
}

TEST_CASE("audio mixer control: values are clamped and must be finite")
{
    MixerRig rig;
    CHECK(rig.Set(30.0f));
    CHECK(rig.Get() == 20.0f);
    CHECK(rig.Set(-100.0f));
    CHECK(rig.Get() == -80.0f);
    rig.Run(1);
    CHECK(rig.Gain() == 0.0);

    CHECK(rig.Set(-20.0f));
    AudioLogCapture log;
    for (const float value : {NOT_A_NUMBER, INFINITE_VALUE, -INFINITE_VALUE})
    {
        CHECK_FALSE(rig.Set(value));
        CHECK(rig.Get() == -20.0f);
        rig.Run(1);
        CHECK(Near(rig.Gain(), 0.1));
    }
    CHECK(log.warnings.size() == 3);
}

TEST_CASE("audio mixer control: a transition is linear in decibels")
{
    MixerRig rig;
    CHECK(rig.Move("S1", 1.0f));
    for (const double expected : {-5.0, -10.0, -15.0, -20.0})
    {
        CAPTURE(expected);
        rig.Run(15);
        CHECK(IsVolume(rig.Get(), expected));
        CHECK(IsGain(rig.Gain(), ToGain(expected)));
    }
}

TEST_CASE("audio mixer control: calls from a script stage move in the same frame")
{
    MixerRig rig;
    std::function<void()> call;
    std::array<double, 3> expected = {};
    double expected_gain = 0.0;
    SUBCASE("transition")
    {
        call = [&] { CHECK(rig.Move("S1", 1.0f)); };
        expected = {0.0, 0.0, -1.0 / 3.0};
        expected_gain = 0.9624;
    }
    SUBCASE("set float")
    {
        call = [&] { CHECK(rig.Set(-20.0f)); };
        expected = {0.0, -20.0, -20.0};
        expected_gain = 0.1;
    }
    SUBCASE("clear float")
    {
        rig.Set(-20.0f);
        rig.Run(1);
        call = [&] { CHECK(rig.Clear()); };
        expected = {-20.0, -20.0, 0.0};
        expected_gain = 1.0;
    }

    std::vector<std::optional<float>> values;
    mixer_script = [&](Scene::SystemContext&) {
        values.push_back(rig.Get());
        if (values.size() == 1)
        {
            call();
            values.push_back(rig.Get());
        }
    };
    rig.Run(1);
    CHECK(Near(rig.Gain(), expected_gain));
    rig.Run(1);
    REQUIRE(values.size() == expected.size());
    for (size_t index = 0; index < expected.size(); ++index)
    {
        CAPTURE(index);
        CHECK(IsVolume(values[index], expected[index]));
    }
}

TEST_CASE("audio mixer control: groups without a name move too")
{
    const MixerDesc desc = MakeMixer();
    desc->snapshots[S1].volumes[MASTER] = -6.0f;
    MixerRig rig(desc, VOICE);
    CHECK(rig.Move("S1", 1.0f));
    rig.Run(30);
    CHECK(IsGain(rig.Gain(), 0.355));
    rig.Run(30);
    CHECK(IsGain(rig.Gain(), 0.126));
}

TEST_CASE("audio mixer control: play begins at the start snapshot")
{
    const MixerDesc desc = MakeMixer();
    desc->start_snapshot = static_cast<int32_t>(S1);
    MixerRig rig(desc);
    CHECK(IsVolume(rig.Get(), -20.0));
    CHECK(IsGain(rig.Gain(), 0.1));
}

TEST_CASE("audio mixer control: transitions reach the ends")
{
    struct Row
    {
        uint32_t frames;
        double volume;
        double gain;
    };
    MixerRig rig;
    const auto check = [&](const std::array<Row, 4>& rows) {
        for (const Row& row : rows)
        {
            CAPTURE(row.volume);
            rig.Run(row.frames);
            CHECK(IsVolume(rig.Get(), row.volume));
            CHECK(IsGain(rig.Gain(), row.gain));
        }
    };
    CHECK(rig.Move("S3", 1.0f));
    check({{{15, -20.0, 0.1}, {15, -40.0, 0.01}, {15, -60.0, 0.001}, {16, -80.0, 0.0}}});
    CHECK(rig.Move("S0", 1.0f));
    check({{{15, -60.0, 0.001}, {15, -40.0, 0.01}, {15, -20.0, 0.1}, {16, 0.0, 1.0}}});
}

TEST_CASE("audio mixer control: a transition starts in the next frame")
{
    MixerRig rig;
    CHECK(rig.Move("S1", 1.0f));
    CHECK(rig.Get() == 0.0f);
    rig.Run(1);
    CHECK(IsVolume(rig.Get(), -0.333));
}

TEST_CASE("audio mixer control: zero and broken times jump")
{
    for (const float seconds : {0.0f, -1.0f, NOT_A_NUMBER, INFINITE_VALUE})
    {
        CAPTURE(seconds);
        MixerRig rig;
        CHECK(rig.Move("S1", seconds));
        CHECK(rig.Get() == 0.0f);
        rig.Run(1);
        CHECK(rig.Get() == -20.0f);
        CHECK(Near(rig.Gain(), 0.1));
    }
}

TEST_CASE("audio mixer control: set float wins over a transition")
{
    MixerRig rig;
    rig.Set(-10.0f);
    CHECK(rig.Move("S1", 1.0f));
    for (const uint32_t frames : {30U, 60U})
    {
        rig.Run(frames);
        CHECK(rig.Get() == -10.0f);
        CHECK(IsGain(rig.Gain(), 0.316));
    }
}

TEST_CASE("audio mixer control: clear float returns to the running value")
{
    MixerRig rig;
    rig.Set(-10.0f);
    rig.Move("S1", 1.0f);
    rig.Run(42);
    CHECK(rig.Clear());
    CHECK(rig.Get() == -10.0f);
    rig.Run(1);
    CHECK(IsVolume(rig.Get(), -14.333));
    CHECK(IsGain(rig.Gain(), ToGain(-14.333)));
    rig.Run(17);
    CHECK(IsVolume(rig.Get(), -20.0));
}

TEST_CASE("audio mixer control: set float after clear float stays")
{
    MixerRig rig;
    rig.Set(-10.0f);
    rig.Run(1);
    CHECK(rig.Clear());
    CHECK(rig.Set(-3.0f));
    rig.Run(1);
    CHECK(rig.Get() == -3.0f);
    CHECK(IsGain(rig.Gain(), ToGain(-3.0)));
}

TEST_CASE("audio mixer control: changing the target does not jump")
{
    MixerRig rig;
    rig.Move("S1", 1.0f);
    CHECK(MaxStep(rig, 30) <= 0.51);
    CHECK(rig.Move("S2", 1.0f));
    CHECK(MaxStep(rig, 60) <= 0.51);
    CHECK(IsVolume(rig.Get(), -40.0));
}

TEST_CASE("audio mixer control: going back does not jump")
{
    MixerRig rig;
    rig.Move("S1", 1.0f);
    CHECK(MaxStep(rig, 30) <= 0.34);
    CHECK(rig.Move("S0", 1.0f));
    CHECK(MaxStep(rig, 60) <= 0.34);
    CHECK(IsVolume(rig.Get(), 0.0));
}

TEST_CASE("audio mixer control: the same target keeps the progress")
{
    struct Row
    {
        float seconds;
        int32_t arrival;
    };
    for (const Row& row : {Row{1.0f, 60}, Row{2.0f, 90}, Row{0.25f, 38}, Row{0.0f, 31}})
    {
        CAPTURE(row.seconds);
        MixerRig rig;
        rig.Move("S1", 1.0f);
        rig.Run(30);
        CHECK(rig.Move("S1", row.seconds));
        int32_t frame = 30;
        while (frame < 200 && !IsVolume(rig.Get(), -20.0))
        {
            rig.Run(1);
            ++frame;
        }
        CHECK(std::abs(frame - row.arrival) <= 1);
    }
}

TEST_CASE("audio mixer control: the last call in a frame wins")
{
    MixerRig rig;
    CHECK(rig.Move("S1", 1.0f));
    CHECK(rig.Move("S2", 2.0f));
    rig.Run(60);
    CHECK(IsVolume(rig.Get(), -20.0));
    rig.Run(60);
    CHECK(IsVolume(rig.Get(), -40.0));
}

TEST_CASE("audio mixer control: stopping restores the asset")
{
    const SDEngine::Tests::TemporaryDirectory directory;
    const std::filesystem::path file = directory.GetPath() / "Assets" / "Test.mixer";
    std::filesystem::create_directories(file.parent_path());
    SDEngine::Tests::WriteTextFile(file, MIXER_TEXT);
    SDEngine::Tests::WriteTextFile(directory.GetPath() / "Assets" / "Test.mixer.meta",
                                   "fileFormatVersion: 2\nguid: " + MIXER.guid.ToString() +
                                       "\nNativeFormatImporter:\n  mainObjectFileID: 24100000\n");
    Asset::AssetRegistry registry;
    registry.Scan(directory.GetPath());

    MixerRig rig(MakeMixer(), BGM, 0);
    SDEngine::AudioMixerLibrary library(registry, directory.GetPath());
    Scene::SetAudioMixerProvider(&library);
    const auto shared = library.FindAudioMixer(MIXER);
    REQUIRE(shared != nullptr);
    const Asset::AudioMixerDesc before = *shared;

    bool is_script_cleared = false;
    SUBCASE("while moving")
    {
        is_script_cleared = true;
    }
    SUBCASE("with a script value")
    {
    }
    rig.controller.SetState(Scene::PlayState::Playing);
    rig.Play(10);
    CHECK(rig.Set(-10.0f));
    CHECK(rig.Move("S1", 1.0f));
    rig.Play(30);
    CHECK(rig.Get() == -10.0f);
    if (is_script_cleared)
    {
        CHECK(rig.Clear());
        rig.Play(1);
        CHECK(IsVolume(rig.Get(), -10.333));
    }
    rig.controller.SetState(Scene::PlayState::Stopped);
    rig.Play(2);

    CHECK(SDEngine::Tests::ReadAllBytes(file) == MIXER_TEXT);
    const auto after = library.FindAudioMixer(MIXER);
    REQUIRE(after != nullptr);
    CHECK(*after == before);

    rig.controller.SetState(Scene::PlayState::Playing);
    rig.Play(10);
    CHECK(rig.Get() == 0.0f);
    CHECK(Near(rig.Gain(), 1.0));
}

TEST_CASE("audio mixer control: a scene switch keeps the values")
{
    constexpr uint32_t MUSIC_A = 4002;
    constexpr uint32_t MUSIC_B = 4004;
    // AudioFixture は使えない。TaskScheduler は同時に 1 つだけで、SceneSwitchFixture も持つため。
    FakeProviders providers;
    SceneSwitchFixture base{true};
    base.delta_seconds = SDEngine::Tests::AUDIO_FRAME_SECONDS;
    base.runner->GetAudioOutput().SetCaptureEnabled(true);
    base.AddScene("A", MakeMusicScene(4001, MUSIC_A));
    base.AddScene("B", MakeMusicScene(4003, MUSIC_B));
    base.Start("A");
    const auto run = [&](uint32_t frame_count) {
        for (uint32_t frame = 0; frame < frame_count; ++frame)
        {
            base.RunFrame();
        }
    };
    run(WARM_UP_FRAMES);
    Scene::AudioMixerControl& mixers = base.runner->GetAudioOutput().GetMixers();
    CHECK(mixers.SetFloat(MIXER, "BgmVolume", -10.0f));
    CHECK(mixers.TransitionTo(MIXER, "S1", 1.0f));
    run(30);
    REQUIRE(base.scene.FindEntity(TestGuid(MUSIC_A)).has_value());
    base.manager.LoadScene("B");

    struct Row
    {
        uint32_t frames;
        double se_volume;
    };
    for (const Row& row : {Row{1, -5.167}, Row{14, -7.5}, Row{15, -10.0}})
    {
        CAPTURE(row.se_volume);
        run(row.frames);
        CHECK(mixers.GetFloat(MIXER, "BgmVolume") == -10.0f);
        CHECK(IsVolume(mixers.GetFloat(MIXER, "SeVolume"), row.se_volume));
    }
    CHECK_FALSE(base.scene.FindEntity(TestGuid(MUSIC_A)).has_value());
    CHECK(base.scene.FindEntity(TestGuid(MUSIC_B)).has_value());
    const double gain = static_cast<double>(SDEngine::Tests::LastAudioPair(*base.runner).left) / CENTER_LEVEL;
    CHECK(IsGain(gain, 0.316));
}

TEST_CASE("audio mixer control: the clock is the scaled time")
{
    MixerRig rig;
    SUBCASE("half speed")
    {
        rig.runner->GetGameClock().SetTimeScale(0.5f);
        rig.Move("S1", 1.0f);
        rig.Run(60);
        CHECK(IsVolume(rig.Get(), -10.0));
    }
    SUBCASE("stopped time")
    {
        rig.runner->GetGameClock().SetTimeScale(0.0f);
        rig.Move("S1", 1.0f);
        rig.Run(60);
        CHECK(rig.Get() == 0.0f);
        rig.Set(-3.0f, "SeVolume");
        rig.Move("S1", 0.0f);
        rig.Run(1);
        CHECK(rig.Get("SeVolume") == -3.0f);
        CHECK(rig.Get() == -20.0f);
        CHECK(Near(rig.Gain(), 0.1));
        rig.Set(-6.0f);
        rig.Run(1);
        CHECK(IsGain(rig.Gain(), 0.501));
    }
    SUBCASE("all sounds are paused")
    {
        rig.GetScene().GetOrCreateAudioScene().SetGloballyPaused(true);
        rig.Move("S1", 1.0f);
        rig.Run(60);
        CHECK(IsVolume(rig.Get(), -20.0));
    }
    SUBCASE("no sound in the scene")
    {
        rig.source->Get<Scene::AudioSource>().enabled = false;
        rig.Move("S1", 1.0f);
        rig.Run(60);
        CHECK(IsVolume(rig.Get(), -20.0));
    }
}

TEST_CASE("audio mixer control: a saved asset keeps the script values")
{
    MixerRig rig;
    rig.Set(-3.0f, "SeVolume");
    rig.Move("S1", 1.0f);
    rig.Run(30);

    const MixerDesc saved = MakeMixer();
    saved->snapshots[S1].volumes[BGM] = -30.0f;
    saved->groups.push_back({.file_id = NEW_GROUP_FILE_ID, .name = "New", .parent = 0});
    for (Asset::AudioMixerSnapshotDesc& snapshot : saved->snapshots)
    {
        snapshot.volumes.push_back(0.0f);
    }
    saved->snapshots[S1].volumes.back() = -6.0f;
    rig.mixers.Set(MIXER.guid, saved);
    rig.source->Get<Scene::AudioSource>().output = AssetRef{MIXER.guid, NEW_GROUP_FILE_ID};

    rig.Run(1);
    CHECK(IsVolume(rig.Get(), -15.5));
    CHECK(rig.Get("SeVolume") == -3.0f);
    rig.Run(2);
    CHECK(IsGain(rig.Gain(), 0.501));
    rig.Run(12);
    CHECK(IsVolume(rig.Get(), -22.5));
    CHECK(rig.Get("SeVolume") == -3.0f);
    rig.Run(15);
    CHECK(IsVolume(rig.Get(), -30.0));
    CHECK(rig.Get("SeVolume") == -3.0f);
}

TEST_CASE("audio mixer control: a reordered asset keeps its links")
{
    MixerRig rig;
    rig.Set(-3.0f, "SeVolume");
    rig.Move("S1", 1.0f);
    rig.Run(30);

    const MixerDesc reordered = MakeMixer();
    std::reverse(reordered->groups.begin() + 1, reordered->groups.end());
    for (Asset::AudioMixerSnapshotDesc& snapshot : reordered->snapshots)
    {
        std::reverse(snapshot.volumes.begin() + 1, snapshot.volumes.end());
    }
    std::ranges::reverse(reordered->snapshots);
    reordered->start_snapshot = 3;
    reordered->exposed_parameters = {{.name = "SeVolume", .group = 2}, {.name = "BgmVolume", .group = 3}};
    rig.mixers.Set(MIXER.guid, reordered);

    rig.Run(1);
    CHECK(IsVolume(rig.Get(), -10.333));
    CHECK(rig.Get("SeVolume") == -3.0f);
    rig.Run(29);
    CHECK(IsVolume(rig.Get(), -20.0));
    CHECK(rig.Get("SeVolume") == -3.0f);
}

TEST_CASE("audio mixer control: removed entries are dropped safely")
{
    MixerRig rig;
    const MixerDesc edited = MakeMixer();
    SUBCASE("a name")
    {
        rig.Set(-10.0f);
        rig.Run(1);
        edited->exposed_parameters.erase(edited->exposed_parameters.begin());
        rig.mixers.Set(MIXER.guid, edited);
        rig.Run(1);
        CHECK_FALSE(rig.Get().has_value());
        CHECK_FALSE(rig.Set(-10.0f));
        CHECK(Near(rig.Gain(), 1.0));
        rig.mixers.Set(MIXER.guid, MakeMixer());
        rig.Run(1);
        CHECK(rig.Get() == 0.0f);
    }
    SUBCASE("the target of a transition")
    {
        rig.Move("S3", 1.0f);
        rig.Run(30);
        edited->snapshots.pop_back();
        edited->start_snapshot = static_cast<int32_t>(S2);
        rig.mixers.Set(MIXER.guid, edited);
        rig.Run(1);
        CHECK(IsVolume(rig.Get(), -20.667));
        CHECK_FALSE(rig.Move("S3", 1.0f));
        rig.Run(29);
        CHECK(IsVolume(rig.Get(), -40.0));
    }
    SUBCASE("the snapshot in use")
    {
        rig.Move("S3", 0.0f);
        rig.Run(1);
        CHECK(rig.Get() == -80.0f);
        edited->snapshots.pop_back();
        rig.mixers.Set(MIXER.guid, edited);
        rig.Run(1);
        CHECK(rig.Get() == 0.0f);
        CHECK(Near(rig.Gain(), 1.0));
    }
    SUBCASE("a group")
    {
        rig.Move("S1", 1.0f);
        rig.Run(30);
        edited->groups.erase(edited->groups.begin() + BGM);
        for (Asset::AudioMixerSnapshotDesc& snapshot : edited->snapshots)
        {
            snapshot.volumes.erase(snapshot.volumes.begin() + BGM);
        }
        edited->exposed_parameters = {{.name = "SeVolume", .group = 1}};
        rig.mixers.Set(MIXER.guid, edited);
        rig.Run(1);
        CHECK_FALSE(rig.Get().has_value());
        CHECK(IsVolume(rig.Get("SeVolume"), -5.167));
        rig.Run(29);
        CHECK(IsVolume(rig.Get("SeVolume"), -10.0));
    }
}

TEST_CASE("audio mixer control: the editor pause and steps")
{
    MixerRig rig(MakeMixer(), BGM, 0);
    rig.controller.SetState(Scene::PlayState::Playing);
    rig.Play(WARM_UP_FRAMES);
    rig.Move("S1", 1.0f);
    rig.Play(30);
    rig.controller.SetState(Scene::PlayState::Paused);
    rig.Play(30);
    CHECK(IsVolume(rig.Get(), -10.0));

    rig.controller.RequestStep();
    rig.scheduler.BeginFrame();
    rig.runner->Run(rig.GetScene(), rig.controller.BeginFrame(), 0.5f);
    CHECK(IsVolume(rig.Get(), -10.333));

    rig.controller.SetState(Scene::PlayState::Playing);
    rig.Play(1);
    CHECK(IsVolume(rig.Get(), -10.667));
}

TEST_CASE("audio mixer control: the first of two equal snapshot names is used")
{
    const MixerDesc desc = MakeMixer();
    desc->snapshots[S2].name = "S1";
    MixerRig rig(desc);
    CHECK(rig.Move("S1", 1.0f));
    rig.Run(60);
    CHECK(IsVolume(rig.Get(), -20.0));
}

TEST_CASE("audio mixer control: clear float without a value succeeds")
{
    MixerRig rig;
    CHECK(rig.Clear());
    rig.Run(1);
    CHECK(rig.Get() == 0.0f);
    rig.Move("S1", 1.0f);
    rig.Run(30);
    CHECK(rig.Clear());
    rig.Run(1);
    CHECK(IsVolume(rig.Get(), -10.333));
}

TEST_CASE("audio mixer control: the last listed of two names sounds")
{
    struct Row
    {
        std::string_view name;
        float value;
        float first;
        float second;
        double gain;
    };
    bool is_reversed = false;
    std::vector<Row> rows;
    SUBCASE("in the listed order")
    {
        rows = {{"BgmVolume", -10.0f, -10.0f, -10.0f, 0.316},
                {"BgmVolume2", -20.0f, -10.0f, -20.0f, 0.1},
                {"BgmVolume", -6.0f, -6.0f, -20.0f, 0.1}};
    }
    SUBCASE("in the reversed list")
    {
        is_reversed = true;
        rows = {{"BgmVolume", -10.0f, -10.0f, -10.0f, 0.316},
                {"BgmVolume2", -20.0f, -10.0f, -20.0f, 0.316},
                {"BgmVolume", -6.0f, -6.0f, -20.0f, 0.501}};
    }
    SUBCASE("the last listed name is written first")
    {
        rows = {{"BgmVolume2", -20.0f, -20.0f, -20.0f, 0.1}, {"BgmVolume", -10.0f, -10.0f, -20.0f, 0.1}};
    }
    AudioLogCapture log;
    MixerRig rig(MakeTwoNameMixer(is_reversed));
    for (const Row& row : rows)
    {
        CAPTURE(row.value);
        CHECK(rig.Set(row.value, row.name));
        rig.Run(1);
        CHECK(rig.Get("BgmVolume") == row.first);
        CHECK(rig.Get("BgmVolume2") == row.second);
        CHECK(IsGain(rig.Gain(), row.gain));
    }
    CHECK(log.warnings.empty());
}

TEST_CASE("audio mixer control: clearing one of two names keeps the other")
{
    MixerRig rig(MakeTwoNameMixer());
    const auto check = [&](float first, float second) {
        CHECK(rig.Get("BgmVolume") == first);
        CHECK(rig.Get("BgmVolume2") == second);
    };
    CHECK(rig.Set(-10.0f, "BgmVolume"));
    SUBCASE("the last listed name first")
    {
        CHECK(rig.Set(-20.0f, "BgmVolume2"));
        rig.Run(1);
        CHECK(rig.Clear("BgmVolume2"));
        check(-10.0f, -20.0f);
        rig.Run(1);
        check(-10.0f, -10.0f);
        CHECK(IsGain(rig.Gain(), 0.316));
        CHECK(rig.Clear("BgmVolume"));
        rig.Run(1);
        check(0.0f, 0.0f);
        CHECK(IsGain(rig.Gain(), 1.0));
    }
    SUBCASE("the first listed name first")
    {
        CHECK(rig.Set(-20.0f, "BgmVolume2"));
        rig.Run(1);
        CHECK(rig.Clear("BgmVolume"));
        check(-20.0f, -20.0f);
        rig.Run(1);
        check(-20.0f, -20.0f);
        CHECK(IsGain(rig.Gain(), 0.1));
        CHECK(rig.Clear("BgmVolume2"));
        rig.Run(1);
        check(0.0f, 0.0f);
    }
    SUBCASE("a name without a value")
    {
        rig.Run(1);
        CHECK(rig.Clear("BgmVolume2"));
        rig.Run(1);
        check(-10.0f, -10.0f);
    }
}

TEST_CASE("audio mixer control: two names stay over a transition")
{
    MixerRig rig(MakeTwoNameMixer());
    SUBCASE("with values")
    {
        rig.Set(-10.0f, "BgmVolume");
        rig.Set(-6.0f, "BgmVolume2");
        rig.Move("S1", 1.0f);
        rig.Run(30);
        CHECK(rig.Get("BgmVolume") == -10.0f);
        CHECK(rig.Get("BgmVolume2") == -6.0f);
        CHECK(IsGain(rig.Gain(), 0.501));
        CHECK(rig.Clear("BgmVolume"));
        CHECK(rig.Clear("BgmVolume2"));
        rig.Run(1);
        CHECK(IsVolume(rig.Get("BgmVolume"), -10.333));
        CHECK(IsVolume(rig.Get("BgmVolume2"), -10.333));
    }
    SUBCASE("without values")
    {
        rig.Move("S1", 0.0f);
        rig.Run(1);
        CHECK(rig.Get("BgmVolume") == -20.0f);
        CHECK(rig.Get("BgmVolume2") == -20.0f);
    }
}

TEST_CASE("audio mixer control: a group reference works as the mixer")
{
    MixerRig rig;
    const AssetRef bgm = GroupRef(BGM);
    CHECK(rig.Mixers().SetFloat(bgm, "BgmVolume", -20.0f));
    rig.Run(1);
    CHECK(rig.Get() == -20.0f);
    CHECK(rig.Mixers().GetFloat(bgm, "BgmVolume") == -20.0f);
    rig.Run(1);
    CHECK(rig.Get() == -20.0f);
    CHECK(rig.Mixers().ClearFloat(bgm, "BgmVolume"));
    rig.Run(1);
    CHECK(rig.Get() == 0.0f);
    CHECK(rig.Mixers().TransitionTo(bgm, "S1", 0.0f));
    rig.Run(1);
    CHECK(rig.Get() == -20.0f);
}

TEST_CASE("audio mixer control: too many groups are refused")
{
    const auto make_wide_mixer = [](uint32_t count) {
        MixerDesc desc = MakeMixer();
        while (desc->groups.size() < count)
        {
            desc->groups.push_back({.file_id = NEW_GROUP_FILE_ID + static_cast<int64_t>(desc->groups.size()),
                                    .name = "Child",
                                    .parent = static_cast<int32_t>(VOICE)});
        }
        for (Asset::AudioMixerSnapshotDesc& snapshot : desc->snapshots)
        {
            snapshot.volumes.resize(count, 0.0f);
        }
        return desc;
    };
    AudioLogCapture log;
    SUBCASE("over the limit")
    {
        MixerRig rig(make_wide_mixer(SDEngine::Audio::MAX_MIXER_GROUPS + 1), BGM, 0);
        for (uint32_t frame = 0; frame < 60; ++frame)
        {
            CHECK_FALSE(rig.Set(-20.0f));
            CHECK_FALSE(rig.Get().has_value());
            CHECK_FALSE(rig.Clear());
            CHECK_FALSE(rig.Move("S1", 0.0f));
            rig.Run(1);
        }
        CHECK(Near(rig.Gain(), 1.0));
        CHECK(log.warnings.size() == 1);
    }
    SUBCASE("at the limit")
    {
        MixerRig rig(make_wide_mixer(SDEngine::Audio::MAX_MIXER_GROUPS), BGM, 0);
        CHECK(rig.Set(-20.0f));
        CHECK(rig.Get() == -20.0f);
        CHECK(rig.Clear());
        CHECK(rig.Move("S1", 0.0f));
        rig.Run(1);
        CHECK(log.warnings.empty());
    }
}

TEST_CASE("audio mixer control: no allocation while moving")
{
    AudioFixture fixture(false);
    fixture.mixers.Set(MIXER.guid, MakeMixer());
    fixture.AddListener();
    fixture.AddSource(Scene::AudioSource{.audio_clip = DEFAULT_AUDIO_CLIP, .output = GroupRef(BGM), .loop = true});
    fixture.Run(60);
    Scene::AudioMixerControl& mixers = fixture.runner->GetAudioOutput().GetMixers();
    CHECK(mixers.TransitionTo(MIXER, "S1", 20.0f));
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    fixture.Run(600);
    CHECK(SDEngine::Tests::GetThreadAllocationCount() - before == 0);
    CHECK(IsVolume(mixers.GetFloat(MIXER, "BgmVolume"), -10.0));
}
