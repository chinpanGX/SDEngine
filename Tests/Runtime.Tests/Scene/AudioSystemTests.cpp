#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <vector>

#include <doctest/doctest.h>

#include "Audio/AudioFileTestSupport.h"
#include "Common/AllocationCounter.h"
#include "Scene/AudioTestHelpers.h"
#include "Scene/GameClock.h"

using SDEngine::AssetRef;
using SDEngine::Tests::AUDIO_FRAME_SECONDS;
using SDEngine::Tests::AudioFixture;
using SDEngine::Tests::AudioLogCapture;
using SDEngine::Tests::CENTER_LEVEL;
using SDEngine::Tests::DEFAULT_AUDIO_CLIP;
using SDEngine::Tests::Near;
using SDEngine::Tests::StereoPair;
using SDEngine::Tests::TestGuid;
using SDEngine::Tests::Audio::FakeAudioDevice;
using SDEngine::Tests::Audio::MakeConstantClip;
using SDEngine::Tests::Audio::SAMPLE_RATE;
namespace Scene = SDEngine::Scene;

namespace
{
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    constexpr float POSITIVE_INFINITY = std::numeric_limits<float>::infinity();
    const AssetRef OTHER_CLIP{TestGuid(4901), 0};
    const AssetRef SILENT_CLIP{TestGuid(4902), 0};

    Scene::AudioSource DefaultSource()
    {
        return Scene::AudioSource{.audio_clip = DEFAULT_AUDIO_CLIP};
    }

    // 新しいシーンで source を 10 フレーム鳴らした、最後の組。大きさの滑らかな変化が終わったあとの値になる。
    StereoPair Measure(const std::function<void(Scene::AudioSource&)>& configure,
                       std::shared_ptr<const SDEngine::Audio::AudioClipData> clip = nullptr)
    {
        AudioFixture fixture;
        if (clip != nullptr)
        {
            fixture.provider.Set(DEFAULT_AUDIO_CLIP, std::move(clip));
        }
        fixture.AddListener();
        Scene::AudioSource source = DefaultSource();
        configure(source);
        fixture.AddSource(source);
        fixture.Run(10);
        return fixture.LastPair();
    }

    void CheckPair(StereoPair actual, float left, float right)
    {
        CAPTURE(actual.left);
        CAPTURE(actual.right);
        CHECK(Near(actual.left, left));
        CHECK(Near(actual.right, right));
    }

    // 行の声が消えるまでのフレーム数。
    uint32_t FramesUntilSilent(float pitch)
    {
        AudioFixture fixture;
        fixture.AddListener();
        Scene::AudioSource source = DefaultSource();
        source.pitch = pitch;
        fixture.AddSource(source);
        uint32_t frames = 0;
        do
        {
            fixture.Run(1);
            ++frames;
        } while (fixture.VoiceCount() > 0 && frames < 200);
        return frames;
    }

    constexpr Scene::FrameAdvance EDITING{.run_play_only = false, .is_step = false};
}

TEST_CASE("audio source: default values play the clip")
{
    SUBCASE("波形を残す")
    {
        AudioFixture fixture;
        fixture.AddListener();
        fixture.AddSource();
        fixture.Run(10);
        CheckPair(fixture.LastPair(), CENTER_LEVEL, CENTER_LEVEL);
        fixture.Run(49);
        CHECK(fixture.VoiceCount() == 1);
        fixture.Run(1);
        CHECK(fixture.VoiceCount() == 0);
    }
    SUBCASE("波形を残さない")
    {
        AudioFixture fixture(false);
        fixture.AddListener();
        fixture.AddSource();
        fixture.Run(59);
        CHECK(fixture.VoiceCount() == 1);
        fixture.Run(1);
        CHECK(fixture.VoiceCount() == 0);
    }
}

TEST_CASE("audio source: mute and volume scale the wave")
{
    CheckPair(Measure([](Scene::AudioSource& source) { source.mute = true; }), 0.0f, 0.0f);
    CheckPair(Measure([](Scene::AudioSource& source) { source.volume = 0.5f; }), 0.08839f, 0.08839f);
    CheckPair(Measure([](Scene::AudioSource& source) { source.volume = 3.0f; }), CENTER_LEVEL, CENTER_LEVEL);
    CheckPair(Measure([](Scene::AudioSource& source) { source.volume = -1.0f; }), 0.0f, 0.0f);
    CheckPair(Measure([](Scene::AudioSource& source) { source.volume = NOT_A_NUMBER; }), CENTER_LEVEL, CENTER_LEVEL);
}

TEST_CASE("audio source: stereo pan of a mono clip")
{
    const auto pan = [](float value) { return Measure([value](Scene::AudioSource& s) { s.stereo_pan = value; }); };
    CheckPair(pan(-1.0f), 0.25f, 0.0f);
    CheckPair(pan(0.5f), 0.125f, 0.21651f);
    CheckPair(pan(1.0f), 0.0f, 0.25f);
    CheckPair(pan(5.0f), 0.0f, 0.25f);
    CheckPair(pan(-5.0f), 0.25f, 0.0f);
    CheckPair(pan(NOT_A_NUMBER), CENTER_LEVEL, CENTER_LEVEL);
    CheckPair(pan(POSITIVE_INFINITY), 0.0f, 0.25f);
}

TEST_CASE("audio source: stereo pan of a stereo clip")
{
    const auto pan = [](float value) {
        std::vector<float> samples(static_cast<size_t>(SAMPLE_RATE) * 2);
        for (size_t frame = 0; frame < SAMPLE_RATE; ++frame)
        {
            samples[frame * 2] = 0.25f;
            samples[frame * 2 + 1] = 0.125f;
        }
        return Measure([value](Scene::AudioSource& s) { s.stereo_pan = value; },
                       SDEngine::Audio::AudioClipData::CreateFromSamples(std::move(samples), 2, SAMPLE_RATE));
    };
    CheckPair(pan(0.0f), 0.25f, 0.125f);
    CheckPair(pan(0.5f), 0.125f, 0.125f);
    CheckPair(pan(-1.0f), 0.25f, 0.0f);
}

TEST_CASE("audio source: pitch changes the length")
{
    CHECK(std::abs(static_cast<int>(FramesUntilSilent(2.0f)) - 30) <= 1);
    CHECK(std::abs(static_cast<int>(FramesUntilSilent(5.0f)) - 20) <= 1);
    CHECK(std::abs(static_cast<int>(FramesUntilSilent(NOT_A_NUMBER)) - 60) <= 1);
}

TEST_CASE("audio source: negative pitch needs a loop or a position")
{
    AudioFixture fixture;
    // 1 秒で 0 から 0.5 に増える音。
    std::vector<float> samples(SAMPLE_RATE);
    for (uint32_t i = 0; i < SAMPLE_RATE; ++i)
    {
        samples[i] = 0.5f * static_cast<float>(i) / static_cast<float>(SAMPLE_RATE);
    }
    fixture.provider.Set(DEFAULT_AUDIO_CLIP,
                         SDEngine::Audio::AudioClipData::CreateFromSamples(std::move(samples), 1, SAMPLE_RATE));
    fixture.AddListener();
    Scene::AudioSource source = DefaultSource();
    source.pitch = -1.0f;
    SUBCASE("くり返しあり")
    {
        source.loop = true;
        const Scene::Entity entity = fixture.AddSource(source);
        fixture.Run(15);
        CHECK(Near(fixture.PositionOf(entity), 0.75, 0.02));
    }
    SUBCASE("くり返しなし")
    {
        fixture.AddSource(source);
        fixture.Run(1);
        CHECK(fixture.VoiceCount() == 0);
    }
}

TEST_CASE("audio source: pitch is clamped at the lower end")
{
    for (const float pitch : {-3.0f, -5.0f})
    {
        CAPTURE(pitch);
        AudioFixture fixture;
        fixture.AddListener();
        Scene::AudioSource source = DefaultSource();
        source.loop = true;
        source.pitch = pitch;
        const Scene::Entity entity = fixture.AddSource(source);
        fixture.Run(10);
        CHECK(Near(fixture.PositionOf(entity), 0.5, 0.02));
    }
}

TEST_CASE("audio source: negative pitch on a long clip warns once")
{
    bool loops = false;
    SUBCASE("Loop オン")
    {
        loops = true;
    }
    SUBCASE("Loop オフ")
    {
    }
    AudioLogCapture log;
    AudioFixture fixture;
    constexpr uint32_t LONG_SAMPLE_RATE = 8000;
    const std::vector<float> samples(static_cast<size_t>(LONG_SAMPLE_RATE) * 12, 0.25f);
    fixture.provider.Set(DEFAULT_AUDIO_CLIP, SDEngine::Tests::Audio::LoadClip(
                                                 SDEngine::Tests::Audio::MakeWavBytes(samples, 1, LONG_SAMPLE_RATE),
                                                 SDEngine::Audio::AudioFileFormat::Wav));
    fixture.AddListener();
    Scene::AudioSource source = DefaultSource();
    source.pitch = -1.0f;
    source.loop = loops;
    fixture.AddSource(source);
    for (int frame = 0; frame < 60; ++frame)
    {
        fixture.Run(1);
        const StereoPair pair = fixture.LastPair();
        REQUIRE(pair.left == 0.0f);
        REQUIRE(pair.right == 0.0f);
    }
    CHECK(fixture.VoiceCount() == 0);
    CHECK(log.warnings.size() == 1);
}

TEST_CASE("audio source: loop and play on awake")
{
    AudioFixture fixture;
    fixture.AddListener();
    Scene::AudioSource source = DefaultSource();
    SUBCASE("Loop オン")
    {
        source.loop = true;
        const Scene::Entity entity = fixture.AddSource(source);
        fixture.Run(90);
        CHECK(Near(fixture.PositionOf(entity), 0.5, 0.02));
    }
    SUBCASE("Play On Awake オフ")
    {
        source.play_on_awake = false;
        fixture.AddSource(source);
        fixture.Run(10);
        CHECK(fixture.VoiceCount() == 0);
    }
}

namespace
{
    // 0 の波形で、混ぜる声の上限より 1 つ少ない数を埋める。
    void AddSilentSources(AudioFixture& fixture)
    {
        fixture.provider.Set(SILENT_CLIP, MakeConstantClip(0.0f, SAMPLE_RATE));
        for (uint32_t i = 0; i + 1 < SDEngine::Audio::MAX_MIXED_VOICES; ++i)
        {
            fixture.AddSource(Scene::AudioSource{.audio_clip = SILENT_CLIP, .priority = 0});
        }
    }
}

TEST_CASE("audio source: priority is clamped before the voice choice")
{
    AudioFixture fixture;
    fixture.AddListener();
    AddSilentSources(fixture);
    Scene::AudioSource a = DefaultSource();
    a.priority = 999;
    fixture.AddSource(a);
    Scene::AudioSource b = DefaultSource();
    b.priority = 256;
    b.volume = 0.5f;
    fixture.AddSource(b);
    fixture.Run(10);
    CheckPair(fixture.LastPair(), CENTER_LEVEL, CENTER_LEVEL);
}

TEST_CASE("audio source: a negative priority is clamped to zero")
{
    AudioFixture fixture;
    fixture.AddListener();
    AddSilentSources(fixture);
    Scene::AudioSource a = DefaultSource();
    a.priority = 0;
    a.volume = 0.8f;
    fixture.AddSource(a);
    Scene::AudioSource b = DefaultSource();
    b.priority = -5;
    b.volume = 0.5f;
    fixture.AddSource(b);
    fixture.Run(10);
    CheckPair(fixture.LastPair(), 0.14142f, 0.14142f);
}

TEST_CASE("audio source: field changes apply on the next frame")
{
    AudioFixture fixture;
    fixture.AddListener();
    const Scene::Entity entity = fixture.AddSource();
    fixture.Run(10);
    entity.Get<Scene::AudioSource>().volume = 0.5f;
    fixture.Run(1);
    CHECK(fixture.LastPair().left < CENTER_LEVEL - 0.001f);
    fixture.Run(4);
    CheckPair(fixture.LastPair(), 0.08839f, 0.08839f);
}

TEST_CASE("audio system: time scale does not slow the sound")
{
    AudioFixture fixture;
    fixture.AddListener();
    const Scene::Entity entity = fixture.AddSource();
    fixture.runner->GetGameClock().SetTimeScale(0.0f);
    fixture.Run(30);
    CHECK(Near(fixture.PositionOf(entity), 0.5, 0.02));
}

TEST_CASE("audio system: editing never plays or opens the device")
{
    AudioFixture fixture(false);
    auto device = std::make_unique<FakeAudioDevice>(std::vector<bool>{});
    const auto device_log = device->GetLog();
    fixture.runner->GetAudioOutput().UseDevice(std::move(device));
    fixture.AddListener();
    fixture.AddSource();
    for (int frame = 0; frame < 10; ++frame)
    {
        fixture.Run(1, EDITING);
        REQUIRE_FALSE(fixture.runner->GetAudioOutput().HasEngine());
        REQUIRE(fixture.GetScene().GetAudioScene() == nullptr);
        REQUIRE(device_log->open_count == 0);
    }
    fixture.Run(1);
    CHECK(fixture.runner->GetAudioOutput().HasEngine());
    SDEngine::Tests::Audio::WaitForDeviceOpen(*fixture.runner->GetAudioOutput().GetOrCreateEngine());
    CHECK(device_log->open_count == 1);
    CHECK(fixture.VoiceCount() == 1);
}

TEST_CASE("audio system: holding keeps the voice and resumes")
{
    Scene::FrameAdvance hold = EDITING;
    SUBCASE("再生していない")
    {
    }
    SUBCASE("コマ送り")
    {
        hold = Scene::FrameAdvance{.run_play_only = true, .is_step = true};
    }
    AudioFixture fixture;
    fixture.AddListener();
    const Scene::Entity entity = fixture.AddSource();
    fixture.Run(10);
    fixture.Run(10, hold);
    CHECK(fixture.VoiceCount() == 1);
    CHECK(Near(fixture.PositionOf(entity), 10.0 / 60.0, 0.02));
    CheckPair(fixture.LastPair(), 0.0f, 0.0f);
    fixture.Run(10);
    CHECK(Near(fixture.PositionOf(entity), 20.0 / 60.0, 0.02));
    CheckPair(fixture.LastPair(), CENTER_LEVEL, CENTER_LEVEL);
}

TEST_CASE("audio system: disabling stops and enabling restarts")
{
    enum class Target
    {
        Enabled,
        SelfActive,
        ParentActive,
    };
    Target target = Target::Enabled;
    bool plays_on_awake = true;
    SUBCASE("enabled、Play On Awake オン")
    {
    }
    SUBCASE("enabled、Play On Awake オフ")
    {
        plays_on_awake = false;
    }
    SUBCASE("自分の is_active、Play On Awake オン")
    {
        target = Target::SelfActive;
    }
    SUBCASE("自分の is_active、Play On Awake オフ")
    {
        target = Target::SelfActive;
        plays_on_awake = false;
    }
    SUBCASE("親の is_active、Play On Awake オン")
    {
        target = Target::ParentActive;
    }
    SUBCASE("親の is_active、Play On Awake オフ")
    {
        target = Target::ParentActive;
        plays_on_awake = false;
    }

    AudioFixture fixture;
    fixture.AddListener();
    const Scene::Entity parent = fixture.AddEntity();
    const Scene::Entity entity = fixture.AddSource();
    REQUIRE(fixture.GetScene().SetParent(entity, parent, 0).has_value());
    const auto set = [&](bool value) {
        switch (target)
        {
        case Target::Enabled:
            entity.Get<Scene::AudioSource>().enabled = value;
            break;
        case Target::SelfActive:
            entity.Get<Scene::EntityInfo>().is_active = value;
            break;
        case Target::ParentActive:
            parent.Get<Scene::EntityInfo>().is_active = value;
            break;
        }
    };

    fixture.Run(10);
    if (!plays_on_awake)
    {
        entity.Get<Scene::AudioSource>().play_on_awake = false;
        fixture.Run(1);
    }
    CHECK(fixture.VoiceCount() == 1);
    set(false);
    fixture.Run(1);
    CHECK(fixture.VoiceCount() == 0);
    set(true);
    fixture.Run(1);
    if (plays_on_awake)
    {
        CHECK(fixture.VoiceCount() == 1);
        CHECK(Near(fixture.PositionOf(entity), AUDIO_FRAME_SECONDS));
        return;
    }
    CHECK(fixture.VoiceCount() == 0);
    for (int frame = 0; frame < 9; ++frame)
    {
        fixture.Run(1);
        REQUIRE(fixture.VoiceCount() == 0);
    }
    CheckPair(fixture.LastPair(), 0.0f, 0.0f);
}

TEST_CASE("audio system: destroying the entity stops the sound")
{
    AudioFixture fixture;
    fixture.AddListener();
    const Scene::Entity entity = fixture.AddSource();
    fixture.Run(10);
    REQUIRE(fixture.VoiceCount() == 1);
    fixture.GetScene().DestroyEntity(entity);
    fixture.Run(5);
    CHECK(fixture.VoiceCount() == 0);
    CheckPair(fixture.LastPair(), 0.0f, 0.0f);
}

TEST_CASE("audio system: no listener is silent but advances")
{
    AudioLogCapture log;
    AudioFixture fixture;
    const Scene::Entity entity = fixture.AddSource();
    for (int frame = 0; frame < 30; ++frame)
    {
        fixture.Run(1);
        const StereoPair pair = fixture.LastPair();
        REQUIRE(pair.left == 0.0f);
        REQUIRE(pair.right == 0.0f);
    }
    CHECK(Near(fixture.PositionOf(entity), 0.5, 0.02));
    CHECK(log.warnings.size() == 1);

    const Scene::Entity listener = fixture.AddListener();
    fixture.Run(1);
    CHECK(log.warnings.size() == 1);
    fixture.GetScene().DestroyEntity(listener);
    fixture.Run(1);
    CHECK(log.warnings.size() == 2);
}

TEST_CASE("audio system: two listeners use the first in the hierarchy")
{
    AudioLogCapture log;
    AudioFixture fixture;
    fixture.AddListener();
    fixture.AddSource();
    const Scene::Entity second = fixture.AddListener();
    fixture.GetScene().MoveToRoot(second, 0);
    fixture.Run(60);
    const auto found = Scene::FindAudioListener(fixture.GetScene());
    REQUIRE(found.has_value());
    CHECK(found->GetGuid() == second.GetGuid());
    CHECK(log.warnings.size() == 1);
}

TEST_CASE("audio system: replacing the scene removes the voices")
{
    AudioFixture fixture;
    fixture.AddListener();
    fixture.AddSource();
    fixture.Run(10);
    const auto engine = fixture.runner->GetAudioOutput().GetOrCreateEngine();
    REQUIRE(engine->GetVoiceCount() == 1);
    SUBCASE("Scene を先に壊す")
    {
        fixture.holder.Replace(std::make_unique<Scene::Scene>());
        CHECK(engine->GetVoiceCount() == 0);
        fixture.Run(1);
        CHECK(fixture.VoiceCount() == 0);
    }
    SUBCASE("SystemRunner を先に壊す")
    {
        fixture.runner.reset();
        CHECK(engine->GetVoiceCount() == 1);
        fixture.holder.Replace(std::make_unique<Scene::Scene>());
        CHECK(engine->GetVoiceCount() == 0);
    }
}

TEST_CASE("audio system: changing the clip stops it")
{
    AudioFixture fixture;
    fixture.provider.Set(OTHER_CLIP, MakeConstantClip(0.5f, SAMPLE_RATE));
    fixture.AddListener();
    const Scene::Entity entity = fixture.AddSource();
    fixture.Run(10);
    REQUIRE(fixture.VoiceCount() == 1);
    SUBCASE("別の音")
    {
        entity.Get<Scene::AudioSource>().audio_clip = OTHER_CLIP;
        fixture.Run(5);
        CHECK(fixture.VoiceCount() == 0);
    }
    SUBCASE("同じ音")
    {
        entity.Get<Scene::AudioSource>().audio_clip = DEFAULT_AUDIO_CLIP;
        fixture.Run(5);
        CHECK(fixture.VoiceCount() == 1);
        CHECK(Near(fixture.PositionOf(entity), 15.0 / 60.0, 0.02));
    }
    SUBCASE("空")
    {
        entity.Get<Scene::AudioSource>().audio_clip = AssetRef{};
        fixture.Run(5);
        CHECK(fixture.VoiceCount() == 0);
    }
}

TEST_CASE("audio system: a loading clip starts when it is ready")
{
    AudioFixture fixture;
    fixture.AddListener();
    SUBCASE("5 フレーム待つ")
    {
        fixture.provider.Set(DEFAULT_AUDIO_CLIP, MakeConstantClip(0.25f, SAMPLE_RATE), 5);
        const Scene::Entity entity = fixture.AddSource();
        for (int frame = 0; frame < 5; ++frame)
        {
            fixture.Run(1);
            REQUIRE(fixture.VoiceCount() == 0);
            REQUIRE(fixture.LastPair().left == 0.0f);
        }
        fixture.Run(1);
        CHECK(fixture.VoiceCount() == 1);
        CHECK(Near(fixture.PositionOf(entity), AUDIO_FRAME_SECONDS));
    }
    SUBCASE("読めない")
    {
        fixture.provider.Set(DEFAULT_AUDIO_CLIP, nullptr);
        fixture.AddSource();
        fixture.Run(10);
        CHECK(fixture.VoiceCount() == 0);
    }
}

TEST_CASE("audio system: changing the clip while loading cancels it")
{
    AudioFixture fixture;
    fixture.provider.Set(DEFAULT_AUDIO_CLIP, MakeConstantClip(0.25f, SAMPLE_RATE), 5);
    fixture.provider.Set(OTHER_CLIP, MakeConstantClip(0.5f, SAMPLE_RATE));
    fixture.AddListener();
    const Scene::Entity entity = fixture.AddSource();
    fixture.Run(2);
    const auto stays_silent = [&fixture]() {
        for (int frame = 0; frame < 10; ++frame)
        {
            fixture.Run(1);
            REQUIRE(fixture.VoiceCount() == 0);
            REQUIRE(fixture.LastPair().left == 0.0f);
        }
    };
    SUBCASE("別の音")
    {
        entity.Get<Scene::AudioSource>().audio_clip = OTHER_CLIP;
        stays_silent();
        entity.Get<Scene::AudioSource>().enabled = false;
        fixture.Run(1);
        entity.Get<Scene::AudioSource>().enabled = true;
        fixture.Run(10);
        CHECK(fixture.VoiceCount() == 1);
        CheckPair(fixture.LastPair(), 0.5f * 0.70711f, 0.5f * 0.70711f);
    }
    SUBCASE("空")
    {
        entity.Get<Scene::AudioSource>().audio_clip = AssetRef{};
        stays_silent();
    }
    SUBCASE("同じ音を入れ直す")
    {
        entity.Get<Scene::AudioSource>().audio_clip = DEFAULT_AUDIO_CLIP;
        fixture.Run(3);
        CHECK(fixture.VoiceCount() == 0);
        fixture.Run(1);
        CHECK(fixture.VoiceCount() == 1);
    }
}

TEST_CASE("audio system: sources over the voice limit stay silent")
{
    AudioLogCapture log;
    AudioFixture fixture;
    fixture.AddListener();
    std::vector<Scene::Entity> entities;
    for (uint32_t i = 0; i < SDEngine::Audio::MAX_VOICES + 1; ++i)
    {
        Scene::AudioSource source = DefaultSource();
        source.loop = true;
        entities.push_back(fixture.AddSource(source));
    }
    fixture.Run(10);
    CHECK(fixture.VoiceCount() == SDEngine::Audio::MAX_VOICES);

    // 声のある 1 個を消しても、断られたものは鳴り始めない。
    fixture.GetScene().DestroyEntity(entities.front());
    fixture.Run(10);
    CHECK(fixture.VoiceCount() == SDEngine::Audio::MAX_VOICES - 1);

    const Scene::Entity refused = entities.back();
    REQUIRE(fixture.PositionOf(refused) == 0.0);
    refused.Get<Scene::AudioSource>().enabled = false;
    fixture.Run(1);
    refused.Get<Scene::AudioSource>().enabled = true;
    fixture.Run(1);
    CHECK(fixture.VoiceCount() == SDEngine::Audio::MAX_VOICES);
    CHECK(log.warnings.size() == 1);
}

TEST_CASE("audio system: replacing every source in one frame stays under the voice limit")
{
    constexpr uint32_t SOURCE_COUNT = 300;
    AudioLogCapture log;
    AudioFixture fixture;
    fixture.AddListener();
    const auto add_sources = [&fixture] {
        std::vector<Scene::Entity> entities;
        for (uint32_t i = 0; i < SOURCE_COUNT; ++i)
        {
            Scene::AudioSource source = DefaultSource();
            source.loop = true;
            entities.push_back(fixture.AddSource(source));
        }
        return entities;
    };
    const std::vector<Scene::Entity> old_entities = add_sources();
    fixture.Run(10);
    REQUIRE(fixture.VoiceCount() == SOURCE_COUNT);

    // 古い声を先に消さないと、古い 300 と新しい 300 が重なり、上限の 512 を超える。
    for (const Scene::Entity entity : old_entities)
    {
        fixture.GetScene().DestroyEntity(entity);
    }
    const std::vector<Scene::Entity> new_entities = add_sources();
    fixture.Run(1);
    CHECK(fixture.VoiceCount() == SOURCE_COUNT);
    CHECK(log.warnings.empty());
}

TEST_CASE("audio system: reloading the clip with other channels keeps the playing gains")
{
    AudioFixture fixture;
    fixture.AddListener();
    Scene::AudioSource source = DefaultSource();
    source.loop = true;
    fixture.AddSource(source);
    fixture.Run(10);
    CheckPair(fixture.LastPair(), CENTER_LEVEL, CENTER_LEVEL);

    // 鳴っている声は、前のモノラルの音を使い続ける。ステレオの式に替わると、中央の大きさが 0.25 に跳ねる。
    std::vector<float> samples(static_cast<size_t>(SAMPLE_RATE) * 2, 0.25f);
    fixture.provider.Set(DEFAULT_AUDIO_CLIP,
                         SDEngine::Audio::AudioClipData::CreateFromSamples(std::move(samples), 2, SAMPLE_RATE));
    fixture.Run(10);
    CHECK(fixture.VoiceCount() == 1);
    CheckPair(fixture.LastPair(), CENTER_LEVEL, CENTER_LEVEL);
}

TEST_CASE("audio system: 1000 entities leave no voice")
{
    AudioLogCapture log;
    AudioFixture fixture;
    fixture.AddListener();
    for (int i = 0; i < 1000; ++i)
    {
        const Scene::Entity entity = fixture.AddSource();
        fixture.Run(1);
        fixture.GetScene().DestroyEntity(entity);
        fixture.Run(1);
    }
    fixture.Run(5);
    CHECK(fixture.VoiceCount() == 0);
    CHECK(log.warnings.empty());
}

TEST_CASE("audio output: scenes without sources never create an engine")
{
    AudioLogCapture log;
    AudioFixture fixture(false);
    auto device = std::make_unique<FakeAudioDevice>(std::vector<bool>{});
    const auto device_log = device->GetLog();
    fixture.runner->GetAudioOutput().UseDevice(std::move(device));
    const auto count_open_lines = [&log]() { return std::ranges::count(log.infos, "音の装置を開く"); };

    fixture.Run(10);
    fixture.AddListener();
    fixture.Run(10);
    CHECK_FALSE(fixture.runner->GetAudioOutput().HasEngine());
    CHECK(device_log->open_count == 0);
    CHECK(count_open_lines() == 0);

    fixture.AddSource();
    fixture.Run(1);
    CHECK(fixture.runner->GetAudioOutput().HasEngine());
    SDEngine::Tests::Audio::WaitForDeviceOpen(*fixture.runner->GetAudioOutput().GetOrCreateEngine());
    CHECK(device_log->open_count == 1);
    CHECK(count_open_lines() == 1);
}

TEST_CASE("audio output: the default never uses the device")
{
    AudioLogCapture log;
    AudioFixture fixture;
    fixture.AddListener();
    fixture.AddSource();
    fixture.Run(10);
    CHECK(fixture.runner->GetAudioOutput().HasEngine());
    // 波形を取り出せるのは、装置が無いときだけ。
    CHECK(fixture.runner->GetAudioOutput().GetLastMix().size() == 1600);
    CHECK(log.infos.empty());
}

TEST_CASE("audio system: steady playback does not allocate")
{
    AudioFixture fixture(false);
    fixture.AddListener();
    for (int i = 0; i < 100; ++i)
    {
        Scene::AudioSource source = DefaultSource();
        source.loop = true;
        fixture.AddSource(source);
    }
    fixture.Run(60);
    REQUIRE(fixture.VoiceCount() == 100);
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    fixture.Run(600);
    CHECK(SDEngine::Tests::GetThreadAllocationCount() - before == 0);
}
