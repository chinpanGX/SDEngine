#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Audio/AudioEngine.h"
#include "Audio/MixerEffectTestSupport.h"
#include "Audio/ReverbEffect.h"
#include "Common/AllocationCounter.h"
#include "Scene/Audio/AudioMixerControl.h"
#include "Scene/AudioTestHelpers.h"

using SDEngine::AssetRef;
using SDEngine::Tests::AudioFixture;
using SDEngine::Tests::AudioLogCapture;
using SDEngine::Tests::DEFAULT_AUDIO_CLIP;
using SDEngine::Tests::TestGuid;
namespace Asset = SDEngine::Asset;
namespace Scene = SDEngine::Scene;
namespace TestAudio = SDEngine::Tests::Audio;

// Audio Mixer の加工を、場面のシステムを通して動かすテスト。
namespace
{
    constexpr int64_t MASTER_FILE_ID = 24300002;
    constexpr int64_t EFFECT_FILE_ID = 24400030;
    // 1 フレームに混ぜる標本の数（1 ÷ 60 秒）。
    constexpr size_t FRAME_SAMPLES = 800;
    // 中央に置いた音の、左右の倍率。
    constexpr float CENTER_GAIN = 0.70711f;

    const AssetRef MIXER{TestGuid(4990), 24100000};
    const AssetRef MASTER{MIXER.guid, MASTER_FILE_ID};
    const AssetRef TEST_CLIP{TestGuid(4991), 0};

    using MixerDesc = std::shared_ptr<Asset::AudioMixerDesc>;
    using Values = std::vector<std::vector<float>>;

    // Master だけ。snapshots の 1 つごとに、加工の値の並びを渡す。
    [[nodiscard]] MixerDesc MakeMixer(std::vector<Asset::AudioMixerEffectDesc> effects, std::vector<Values> snapshots)
    {
        auto desc = std::make_shared<Asset::AudioMixerDesc>();
        desc->groups = {{.file_id = MASTER_FILE_ID, .name = "Master", .parent = -1}};
        desc->effects = std::move(effects);
        for (size_t index = 0; index < snapshots.size(); ++index)
        {
            desc->snapshots.push_back({.file_id = 24500006 + static_cast<int64_t>(index) * 2,
                                       .name = "S" + std::to_string(index),
                                       .volumes = {0.0f},
                                       .effect_values = std::move(snapshots[index])});
        }
        return desc;
    }

    [[nodiscard]] Asset::AudioMixerEffectDesc Effect(Asset::AudioMixerEffectType type, int64_t file_id = EFFECT_FILE_ID)
    {
        return {.file_id = file_id, .group = 0, .type = type};
    }

    // 遅れた音だけを出す Echo（Delay 500 ms）。Wetmix に EchoWet の名前を付ける。
    [[nodiscard]] MixerDesc MakeEchoMixer()
    {
        MixerDesc desc = MakeMixer({Effect(Asset::AudioMixerEffectType::Echo)}, {{{500.0f, 0.0f, 0.0f, 1.0f}}});
        desc->exposed_parameters = {{.name = "EchoWet", .effect = 0, .parameter = 3}};
        return desc;
    }

    // 48000 フレームで、480 番目だけ 0.5。声の倍率が上がりきったあとに、1 標本だけ鳴る。
    void SetPulseClip(AudioFixture& fixture)
    {
        std::vector<float> samples(48000, 0.0f);
        samples[480] = 0.5f;
        fixture.provider.Set(TEST_CLIP, SDEngine::Audio::AudioClipData::CreateFromSamples(std::move(samples), 1,
                                                                                          TestAudio::SAMPLE_RATE));
    }

    [[nodiscard]] Scene::AudioMixerControl& Mixers(AudioFixture& fixture)
    {
        return fixture.runner->GetAudioOutput().GetMixers();
    }

    // フレームごとの波形をつなぐ。左右を交互に並べる。
    void RunAndCollect(AudioFixture& fixture, uint32_t frame_count, std::vector<float>& output,
                       Scene::FrameAdvance advance = {.run_play_only = true, .is_step = false})
    {
        for (uint32_t frame = 0; frame < frame_count; ++frame)
        {
            fixture.Run(1, advance);
            const std::span<const float> mix = fixture.runner->GetAudioOutput().GetLastMix();
            REQUIRE(mix.size() == FRAME_SAMPLES * 2);
            output.insert(output.end(), mix.begin(), mix.end());
        }
    }

    // 左の絶対値がいちばん大きい標本。
    [[nodiscard]] size_t PeakSample(std::span<const float> interleaved)
    {
        size_t peak = 0;
        for (size_t frame = 0; frame < interleaved.size() / 2; ++frame)
        {
            if (std::abs(interleaved[frame * 2]) > std::abs(interleaved[peak * 2]))
            {
                peak = frame;
            }
        }
        return peak;
    }
}

TEST_CASE("audio mixer effects: set float reaches the filter")
{
    AudioFixture fixture;
    MixerDesc desc = MakeMixer({Effect(Asset::AudioMixerEffectType::LowPass)}, {{{5000.0f, 1.0f}}});
    desc->exposed_parameters = {{.name = "Cutoff", .effect = 0, .parameter = 0}};
    fixture.mixers.Set(MIXER.guid, desc);
    fixture.provider.Set(TEST_CLIP, TestAudio::MakeSineClip(5000.0, 0.25, 48000));
    fixture.AddListener();
    fixture.AddSource(Scene::AudioSource{.audio_clip = TEST_CLIP, .output = MASTER, .loop = true});
    std::vector<float> output;
    RunAndCollect(fixture, 10, output);
    // Cutoff と同じ高さの音は -3 dB になる。
    CHECK(std::abs(TestAudio::MaxLevel(output, 9 * FRAME_SAMPLES, 10 * FRAME_SAMPLES) -
                   0.25f * CENTER_GAIN * CENTER_GAIN) <= 0.001f);

    // 音量と違い、-80〜20 に収めない。同じフレームの音から効く。
    CHECK(Mixers(fixture).SetFloat(MIXER, "Cutoff", 500.0f));
    CHECK(Mixers(fixture).GetFloat(MIXER, "Cutoff") == 500.0f);
    RunAndCollect(fixture, 1, output);
    CHECK(TestAudio::MaxLevel(output, 10 * FRAME_SAMPLES + 400, 11 * FRAME_SAMPLES) <= 0.001f);

    // 範囲の外の値は、そのまま持ち、鳴らすときに 22000 に収まる。
    CHECK(Mixers(fixture).SetFloat(MIXER, "Cutoff", 30000.0f));
    RunAndCollect(fixture, 1, output);
    CHECK(Mixers(fixture).GetFloat(MIXER, "Cutoff") == 30000.0f);
    CHECK(std::abs(TestAudio::MaxLevel(output, 11 * FRAME_SAMPLES + 400, 12 * FRAME_SAMPLES) - 0.25f * CENTER_GAIN) <=
          0.001f);
}

TEST_CASE("audio mixer effects: a transition is linear in hertz")
{
    AudioFixture fixture;
    MixerDesc desc = MakeMixer({Effect(Asset::AudioMixerEffectType::LowPass)}, {{{5000.0f, 1.0f}}, {{500.0f, 3.0f}}});
    desc->exposed_parameters = {{.name = "Cutoff", .effect = 0, .parameter = 0},
                                {.name = "Resonance", .effect = 0, .parameter = 1}};
    fixture.mixers.Set(MIXER.guid, desc);
    fixture.AddListener();
    fixture.AddSource(Scene::AudioSource{.audio_clip = DEFAULT_AUDIO_CLIP, .output = MASTER, .loop = true});
    fixture.Run(5);
    CHECK(Mixers(fixture).GetFloat(MIXER, "Cutoff") == 5000.0f);

    CHECK(Mixers(fixture).TransitionTo(MIXER, "S1", 1.0f));
    fixture.Run(30);
    CHECK(std::abs(*Mixers(fixture).GetFloat(MIXER, "Cutoff") - 2750.0f) <= 1.0f);
    CHECK(std::abs(*Mixers(fixture).GetFloat(MIXER, "Resonance") - 2.0f) <= 0.001f);
    fixture.Run(40);
    CHECK(Mixers(fixture).GetFloat(MIXER, "Cutoff") == 500.0f);
}

TEST_CASE("audio mixer effects: a reload keeps the tail and the values")
{
    AudioFixture fixture;
    fixture.mixers.Set(MIXER.guid, MakeEchoMixer());
    SetPulseClip(fixture);
    fixture.AddListener();
    fixture.AddSource(Scene::AudioSource{.audio_clip = TEST_CLIP, .output = MASTER});
    CHECK(Mixers(fixture).SetFloat(MIXER, "EchoWet", 0.5f));
    std::vector<float> output;
    RunAndCollect(fixture, 10, output);
    CHECK(TestAudio::IsAllZero(output));

    SUBCASE("the same effect keeps its id")
    {
        MixerDesc renamed = MakeEchoMixer();
        renamed->groups[0].name = "Main";
        fixture.mixers.Set(MIXER.guid, renamed);
        RunAndCollect(fixture, 30, output);

        CHECK(PeakSample(output) == 24480);
        CHECK(std::abs(output[24480 * 2] - 0.5f * CENTER_GAIN * 0.5f) <= 0.001f);
        output[24480 * 2] = 0.0f;
        output[24480 * 2 + 1] = 0.0f;
        CHECK(TestAudio::IsAllZero(output));
        CHECK(Mixers(fixture).GetFloat(MIXER, "EchoWet") == 0.5f);
    }
    SUBCASE("another type on the same file id starts empty")
    {
        fixture.mixers.Set(MIXER.guid, MakeMixer({Effect(Asset::AudioMixerEffectType::LowPass)}, {{{5000.0f, 1.0f}}}));
        RunAndCollect(fixture, 30, output);

        CHECK(TestAudio::IsAllZero(output));
        CHECK_FALSE(Mixers(fixture).GetFloat(MIXER, "EchoWet").has_value());
    }
}

TEST_CASE("audio mixer effects: a reload drops a value whose name changed its kind")
{
    AudioFixture fixture;
    MixerDesc desc = MakeMixer({Effect(Asset::AudioMixerEffectType::LowPass)}, {{{5000.0f, 1.0f}}});
    desc->exposed_parameters = {{.name = "X", .effect = 0, .parameter = 0}};
    fixture.mixers.Set(MIXER.guid, desc);
    fixture.AddListener();
    fixture.AddSource(Scene::AudioSource{.audio_clip = DEFAULT_AUDIO_CLIP, .output = MASTER, .loop = true});
    CHECK(Mixers(fixture).SetFloat(MIXER, "X", 500.0f));
    fixture.Run(2);

    SUBCASE("an effect parameter becomes a volume")
    {
        // 収めていない Cutoff の値が、音量（dB）として残ってはいけない。
        MixerDesc moved = MakeMixer({Effect(Asset::AudioMixerEffectType::LowPass)}, {{{5000.0f, 1.0f}}});
        moved->exposed_parameters = {{.name = "X", .group = 0}};
        fixture.mixers.Set(MIXER.guid, moved);
        fixture.Run(2);
        CHECK(Mixers(fixture).GetFloat(MIXER, "X") == 0.0f);
    }
    SUBCASE("another parameter of the same effect")
    {
        MixerDesc moved = MakeMixer({Effect(Asset::AudioMixerEffectType::LowPass)}, {{{5000.0f, 1.0f}}});
        moved->exposed_parameters = {{.name = "X", .effect = 0, .parameter = 1}};
        fixture.mixers.Set(MIXER.guid, moved);
        fixture.Run(2);
        CHECK(Mixers(fixture).GetFloat(MIXER, "X") == 1.0f);
    }
    SUBCASE("the same parameter keeps the value")
    {
        MixerDesc same = MakeMixer({Effect(Asset::AudioMixerEffectType::LowPass)}, {{{5000.0f, 1.0f}}});
        same->exposed_parameters = {{.name = "X", .effect = 0, .parameter = 0}};
        fixture.mixers.Set(MIXER.guid, same);
        fixture.Run(2);
        CHECK(Mixers(fixture).GetFloat(MIXER, "X") == 500.0f);
    }
}

TEST_CASE("audio mixer effects: no allocation while moving")
{
    AudioFixture fixture;
    MixerDesc desc = MakeMixer({Effect(Asset::AudioMixerEffectType::LowPass, 24400030),
                                Effect(Asset::AudioMixerEffectType::HighPass, 24400031),
                                Effect(Asset::AudioMixerEffectType::Echo, 24400032)},
                               {{{5000.0f, 1.0f}, {20.0f, 1.0f}, {100.0f, 0.2f, 1.0f, 0.5f}},
                                {{500.0f, 2.0f}, {200.0f, 1.5f}, {300.0f, 0.6f, 0.8f, 0.9f}}});
    desc->exposed_parameters = {{.name = "Cutoff", .effect = 0, .parameter = 0},
                                {.name = "EchoDelay", .effect = 2, .parameter = 0}};
    fixture.mixers.Set(MIXER.guid, desc);
    // 既定の音は同じ値が続く波形で、High Pass を通ると 0 になる。波形が出ていることを見るため、正弦波を使う。
    fixture.provider.Set(TEST_CLIP, TestAudio::MakeSineClip(440.0, 0.25, 48000));
    fixture.AddListener();
    fixture.AddSource(Scene::AudioSource{.audio_clip = TEST_CLIP, .output = MASTER, .loop = true});
    fixture.Run(60);
    Scene::AudioMixerControl& mixers = Mixers(fixture);
    CHECK(mixers.TransitionTo(MIXER, "S1", 20.0f));
    float last_delay = 0.0f;
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    for (uint32_t frame = 0; frame < 600; ++frame)
    {
        last_delay = 100.0f + static_cast<float>(frame);
        (void)mixers.SetFloat(MIXER, "EchoDelay", last_delay);
        fixture.Run(1);
    }
    const uint64_t allocations = SDEngine::Tests::GetThreadAllocationCount() - before;

    // Debug では、標準ライブラリの検査が確保することがある。
#ifdef NDEBUG
    CHECK(allocations == 0);
#else
    MESSAGE("allocations while moving: " << allocations);
#endif
    CHECK(std::abs(*mixers.GetFloat(MIXER, "Cutoff") - 2750.0f) <= 5.0f);
    CHECK(mixers.GetFloat(MIXER, "EchoDelay") == last_delay);
    CHECK_FALSE(TestAudio::IsAllZero(fixture.runner->GetAudioOutput().GetLastMix()));
}

TEST_CASE("audio mixer effects: too many effects are refused")
{
    AudioLogCapture log;
    AudioFixture fixture;
    MixerDesc desc = MakeMixer({Effect(Asset::AudioMixerEffectType::LowPass)}, {{{5000.0f, 1.0f}}});
    desc->exposed_parameters = {{.name = "Cutoff", .effect = 0, .parameter = 0}};
    fixture.mixers.Set(MIXER.guid, desc);
    fixture.AddListener();
    fixture.AddSource(Scene::AudioSource{.audio_clip = DEFAULT_AUDIO_CLIP, .output = MASTER, .loop = true});
    fixture.Run(5);
    REQUIRE(log.warnings.empty());

    std::vector<Asset::AudioMixerEffectDesc> effects;
    Values values;
    for (uint32_t index = 0; index <= SDEngine::Audio::MAX_MIXER_EFFECTS; ++index)
    {
        effects.push_back(Effect(Asset::AudioMixerEffectType::HighPass, EFFECT_FILE_ID + 100 + index));
        values.push_back({5000.0f, 1.0f});
    }
    fixture.mixers.Set(MIXER.guid, MakeMixer(std::move(effects), {std::move(values)}));
    fixture.Run(5);

    // 前の中身のまま鳴らす。
    REQUIRE(log.warnings.size() == 1);
    CHECK(log.warnings[0].find("加工") != std::string::npos);
    CHECK(Mixers(fixture).GetFloat(MIXER, "Cutoff") == 5000.0f);
    CHECK(fixture.runner->GetAudioOutput().GetOrCreateEngine()->GetMixerEffectCount() == 1);
    CHECK_FALSE(TestAudio::IsAllZero(fixture.runner->GetAudioOutput().GetLastMix()));
}

TEST_CASE("audio mixer effects: the global pause stops the tail")
{
    AudioFixture fixture;
    MixerDesc desc = MakeEchoMixer();
    fixture.mixers.Set(MIXER.guid, desc);
    SetPulseClip(fixture);
    fixture.AddListener();
    const Scene::Entity source = fixture.AddSource(Scene::AudioSource{.audio_clip = TEST_CLIP, .output = MASTER});
    std::vector<float> output;
    RunAndCollect(fixture, 10, output);
    const float expected = 0.5f * CENTER_GAIN;
    // 止めるときに 240 標本だけ進む。戻した 16240 標本後に出る。
    size_t expected_peak = 56240;

    SUBCASE("the global pause")
    {
        fixture.GetScene().GetOrCreateAudioScene().SetGloballyPaused(true);
        RunAndCollect(fixture, 40, output);
        fixture.GetScene().GetOrCreateAudioScene().SetGloballyPaused(false);
    }
    SUBCASE("the pause of the editor")
    {
        RunAndCollect(fixture, 40, output, {.run_play_only = false, .is_step = false});
    }
    SUBCASE("stepping frames")
    {
        RunAndCollect(fixture, 40, output, {.run_play_only = true, .is_step = true});
    }
    SUBCASE("the pause of one source does not stop the tail")
    {
        fixture.GetScene().GetOrCreateAudioScene().Pause(source);
        RunAndCollect(fixture, 40, output);
        fixture.GetScene().GetOrCreateAudioScene().UnPause(source);
        expected_peak = 24480;
    }
    RunAndCollect(fixture, 30, output);

    if (expected_peak == 56240)
    {
        CHECK(TestAudio::IsAllZero(std::span<const float>(output).subspan(8240 * 2, (40000 - 8240) * 2)));
    }
    CHECK(PeakSample(output) == expected_peak);
    CHECK(std::abs(output[expected_peak * 2] - expected) <= 0.001f);
}

TEST_CASE("audio mixer effects: the reverb gets every value")
{
    // 14 項目とも、既定値と違う値。取り違えると、直に動かした出力と合わない。
    const std::vector<float> values{-2000.0f, -500.0f, -1000.0f, 1.5f,  0.8f,    -700.0f,  0.03f,
                                    300.0f,   0.05f,   80.0f,    60.0f, 4000.0f, -1500.0f, 400.0f};
    constexpr uint32_t TAIL = 7;
    constexpr size_t PULSE_FRAME = 480;
    constexpr uint32_t FRAME_COUNT = 80;
    constexpr size_t DIRECT_FRAMES = FRAME_COUNT * FRAME_SAMPLES - PULSE_FRAME;

    const auto run = [&](bool sets_tail) {
        AudioFixture fixture;
        MixerDesc desc = MakeMixer({Effect(Asset::AudioMixerEffectType::Reverb)}, {{values}});
        desc->exposed_parameters = {{.name = "Tail", .effect = 0, .parameter = TAIL}};
        fixture.mixers.Set(MIXER.guid, desc);
        std::vector<float> samples(960, 0.0f);
        samples[PULSE_FRAME] = 0.5f;
        fixture.provider.Set(TEST_CLIP, SDEngine::Audio::AudioClipData::CreateFromSamples(std::move(samples), 1,
                                                                                          TestAudio::SAMPLE_RATE));
        fixture.AddListener();
        fixture.AddSource(Scene::AudioSource{.audio_clip = TEST_CLIP, .output = MASTER});
        std::vector<float> expected_values = values;
        if (sets_tail)
        {
            // 音量と違い、-80 に収めない。
            CHECK(Mixers(fixture).SetFloat(MIXER, "Tail", -1000.0f));
            expected_values[TAIL] = -1000.0f;
        }
        std::vector<float> output;
        RunAndCollect(fixture, FRAME_COUNT, output);
        if (sets_tail)
        {
            CHECK(Mixers(fixture).GetFloat(MIXER, "Tail") == -1000.0f);
        }

        SDEngine::Audio::ReverbEffect direct;
        const TestAudio::StereoSamples expected = TestAudio::RenderStereoImpulse(
            direct, expected_values, 0.5f * CENTER_GAIN, 0.5f * CENTER_GAIN, DIRECT_FRAMES);
        float max_difference = 0.0f;
        for (size_t frame = 0; frame < DIRECT_FRAMES; ++frame)
        {
            max_difference =
                std::max({max_difference, std::abs(output[(PULSE_FRAME + frame) * 2] - expected.left[frame]),
                          std::abs(output[(PULSE_FRAME + frame) * 2 + 1] - expected.right[frame])});
        }
        CHECK(max_difference <= 0.00001f);
        // 声の波形が終わったあとも、響きが続く。
        CHECK(TestAudio::MaxLevel(output, 24480, 24960) > 0.0f);
        return output;
    };

    const std::vector<float> plain = run(false);
    const std::vector<float> lowered = run(true);
    REQUIRE(plain.size() == lowered.size());
    float max_difference = 0.0f;
    for (size_t index = 0; index < plain.size(); ++index)
    {
        max_difference = std::max(max_difference, std::abs(plain[index] - lowered[index]));
    }
    CHECK(max_difference >= 0.0001f);
}
