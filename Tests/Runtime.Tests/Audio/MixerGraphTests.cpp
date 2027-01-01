#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include <doctest/doctest.h>

#include "Audio/AudioTestSupport.h"
#include "Audio/MixerGraph.h"

namespace
{
    using namespace SDEngine::Tests::Audio;
    using SDEngine::Audio::MixerGraph;
    using SDEngine::Audio::MixerGroupDesc;

    constexpr uint32_t LOOP_FRAMES = 48000;

    [[nodiscard]] float DecibelsToGain(float decibels)
    {
        return std::pow(10.0f, decibels / 20.0f);
    }

    [[nodiscard]] VoiceId PlayLoop(AudioEngine& engine, float value, uint32_t group_id)
    {
        return Play(engine, VoiceDesc{.clip = MakeConstantClip(value, LOOP_FRAMES),
                                      .parameters = {.is_looping = true, .group_id = group_id}});
    }

    // Update のあと、frame_counts の長さに分けて混ぜ、つないで返す。
    [[nodiscard]] std::vector<float> RenderSegments(AudioEngine& engine, std::span<const uint32_t> frame_counts)
    {
        engine.Update(0.0);
        std::vector<float> output;
        for (const uint32_t frame_count : frame_counts)
        {
            const std::vector<float> segment = RenderOnly(engine, frame_count);
            output.insert(output.end(), segment.begin(), segment.end());
        }
        return output;
    }

    // 同じ側の隣り合う標本の差の、いちばん大きい値。first は、前の区切りの最後の組。
    [[nodiscard]] float MaxStep(std::span<const float> first, std::span<const float> interleaved)
    {
        float max_step = 0.0f;
        float left = first[0];
        float right = first[1];
        for (size_t index = 0; index + 1 < interleaved.size(); index += 2)
        {
            max_step =
                std::max({max_step, std::abs(interleaved[index] - left), std::abs(interleaved[index + 1] - right)});
            left = interleaved[index];
            right = interleaved[index + 1];
        }
        return max_step;
    }

    [[nodiscard]] std::span<const float> LastPair(const std::vector<float>& interleaved)
    {
        return std::span<const float>(interleaved).last(2);
    }

    // グループ 1（倍率 1）、2（0.5）、3（0.25）。どれも出力へ出す。
    constexpr std::array<MixerGroupDesc, 3> FLAT_GROUPS{{
        {.id = 1, .gain = 1.0f},
        {.id = 2, .gain = 0.5f},
        {.id = 3, .gain = 0.25f},
    }};
}

TEST_CASE("mixer graph: gains multiply down to the output")
{
    // 3 段の木。-6 dB、-6 dB、-80 dB（0 にする）。
    const std::array<MixerGroupDesc, 3> groups{{
        {.id = 1, .parent = -1, .gain = DecibelsToGain(-6.0f)},
        {.id = 2, .parent = 0, .gain = DecibelsToGain(-6.0f)},
        {.id = 3, .parent = 1, .gain = 0.0f},
    }};
    const std::array<float, 3> expected{0.5012f, 0.2512f, 0.0f};
    MixerGraph graph;

    for (uint32_t index = 0; index < groups.size(); ++index)
    {
        CAPTURE(index);
        graph.BeginSegment(groups, 480);
        float* const input = graph.FindInput(groups[index].id);
        REQUIRE(input != nullptr);
        std::fill_n(input, 960, 0.25f);
        std::vector<float> output(960, 0.0f);
        graph.MixInto(output);

        CHECK(std::abs(output.front() / 0.25f - expected[index]) <= 0.001f);
        CHECK(std::abs(output.back() / 0.25f - expected[index]) <= 0.001f);
    }

    CHECK(graph.FindInput(0) == nullptr);
    CHECK(graph.FindInput(9) == nullptr);
}

TEST_CASE("mixer graph: sums are clipped only at the output")
{
    AudioEngine engine{AudioEngineDesc{}};
    float value = 0.0f;
    float expected = 0.0f;
    std::vector<MixerGroupDesc> groups;
    uint32_t group_id = 1;
    SUBCASE("a loud group under a quiet parent is not clipped")
    {
        value = 0.1f;
        groups = {{.id = 1, .gain = DecibelsToGain(-20.0f)}, {.id = 2, .parent = 0, .gain = DecibelsToGain(20.0f)}};
        group_id = 2;
        expected = 0.8f;
    }
    SUBCASE("a sum above 1 is not clipped before the gain")
    {
        value = 0.2f;
        groups = {{.id = 1, .gain = DecibelsToGain(-20.0f)}};
        expected = 0.16f;
    }
    SUBCASE("the output is clipped")
    {
        value = 0.2f;
        groups = {{.id = 1, .gain = 1.0f}};
        expected = 1.0f;
    }
    engine.SetMixerGroups(groups);
    for (uint32_t voice = 0; voice < 8; ++voice)
    {
        (void)PlayLoop(engine, value, group_id);
    }

    const std::vector<float> output = RenderFrames(engine, 960);

    CHECK(output.back() == doctest::Approx(expected).epsilon(0.001));
}

TEST_CASE("mixer graph: the wave stays the same without groups")
{
    AudioEngine engine{AudioEngineDesc{}};
    SUBCASE("no groups")
    {
    }
    SUBCASE("a silent group that no voice uses")
    {
        const std::array<MixerGroupDesc, 1> groups{{{.id = 1, .gain = 0.0f}}};
        engine.SetMixerGroups(groups);
    }
    // i 番目の値が i ÷ 65536 の波形。どの値も 2 のべきの分数なので、丸めが出ない。
    std::vector<float> ramp(LOOP_FRAMES);
    for (uint32_t i = 0; i < LOOP_FRAMES; ++i)
    {
        ramp[i] = static_cast<float>(i) / 65536.0f;
    }
    const auto ramp_clip = AudioClipData::CreateFromSamples(std::move(ramp), 1, SAMPLE_RATE);
    (void)Play(engine, VoiceDesc{.clip = MakeConstantClip(0.25f, LOOP_FRAMES),
                                 .parameters = {.left_gain = 0.5f, .right_gain = 0.25f, .is_looping = true}});
    (void)Play(engine, VoiceDesc{.clip = ramp_clip, .parameters = {.is_looping = true}});
    (void)Play(engine,
               VoiceDesc{.clip = ramp_clip, .parameters = {.pitch = 2.0f, .right_gain = 0.5f, .is_looping = true}});

    const std::vector<float> output = RenderFrames(engine, 960);

    for (uint32_t n = 0; n < 960; ++n)
    {
        CAPTURE(n);
        const float left = 0.125f + 3.0f * static_cast<float>(n) / 65536.0f;
        const float right = 0.0625f + 2.0f * static_cast<float>(n) / 65536.0f;
        if (n >= 240)
        {
            REQUIRE(output[n * 2] == left);
            REQUIRE(output[n * 2 + 1] == right);
        }
        else
        {
            const float ramp_gain = static_cast<float>(n) / 240.0f;
            REQUIRE(std::abs(output[n * 2] - ramp_gain * left) <= 0.00001f);
            REQUIRE(std::abs(output[n * 2 + 1] - ramp_gain * right) <= 0.00001f);
        }
    }
}

TEST_CASE("mixer graph: gain changes are smooth")
{
    AudioEngine engine{AudioEngineDesc{}};
    engine.SetMixerGroups(std::array<MixerGroupDesc, 1>{{{.id = 1, .gain = 1.0f}}});
    (void)PlayLoop(engine, 0.5f, 1);
    const std::vector<float> before = RenderFrames(engine, 960);
    REQUIRE(before.back() == doctest::Approx(0.5f));

    // 0 dB から -80 dB（0 にする）へ。
    engine.SetMixerGroups(std::array<MixerGroupDesc, 1>{{{.id = 1, .gain = 0.0f}}});
    const std::vector<float> after = RenderFrames(engine, 960);

    CHECK(MaxStep(LastPair(before), after) <= 0.5f / 200.0f);
    CHECK(after.back() == 0.0f);
}

TEST_CASE("mixer graph: a group change waits for the fade in short segments")
{
    AudioEngine engine{AudioEngineDesc{}};
    engine.SetMixerGroups(FLAT_GROUPS);
    const VoiceId voice = PlayLoop(engine, 0.5f, 1);
    const std::vector<float> before = RenderFrames(engine, 960);
    REQUIRE(before.back() == doctest::Approx(0.5f));

    engine.SetVoiceParameters(voice, VoiceParameters{.is_looping = true, .group_id = 2});
    const std::vector<float> after = RenderSegments(engine, std::array<uint32_t, 5>{20, 100, 100, 480, 480});

    CHECK(MaxStep(LastPair(before), after) <= 0.0022f);
    CHECK(after.back() == doctest::Approx(0.25f).epsilon(0.001));
}

TEST_CASE("mixer graph: the last group wins during a fade")
{
    AudioEngine engine{AudioEngineDesc{}};
    engine.SetMixerGroups(FLAT_GROUPS);
    const VoiceId voice = PlayLoop(engine, 0.5f, 1);
    const std::vector<float> before = RenderFrames(engine, 960);

    engine.SetVoiceParameters(voice, VoiceParameters{.is_looping = true, .group_id = 2});
    const std::vector<float> first = RenderSegments(engine, std::array<uint32_t, 1>{20});
    engine.SetVoiceParameters(voice, VoiceParameters{.is_looping = true, .group_id = 3});
    const std::vector<float> after = RenderSegments(engine, std::array<uint32_t, 4>{100, 100, 480, 480});

    CHECK(MaxStep(LastPair(before), first) <= 0.0022f);
    CHECK(MaxStep(LastPair(first), after) <= 0.0022f);
    CHECK(after.back() == doctest::Approx(0.125f).epsilon(0.001));
}

TEST_CASE("mixer graph: going back to the group in use restores the gain")
{
    AudioEngine engine{AudioEngineDesc{}};
    engine.SetMixerGroups(FLAT_GROUPS);
    const VoiceId voice = PlayLoop(engine, 0.5f, 1);
    const std::vector<float> before = RenderFrames(engine, 960);

    engine.SetVoiceParameters(voice, VoiceParameters{.is_looping = true, .group_id = 2});
    const std::vector<float> first = RenderSegments(engine, std::array<uint32_t, 1>{100});
    engine.SetVoiceParameters(voice, VoiceParameters{.is_looping = true, .group_id = 1});
    const std::vector<float> after = RenderSegments(engine, std::array<uint32_t, 1>{480});

    CHECK(MaxStep(LastPair(before), first) <= 0.0022f);
    CHECK(MaxStep(LastPair(first), after) <= 0.0022f);
    CHECK(after.back() == doctest::Approx(0.5f).epsilon(0.001));
}

TEST_CASE("mixer graph: a voice of a removed group is silent")
{
    AudioEngine engine{AudioEngineDesc{}};
    engine.SetMixerGroups(FLAT_GROUPS);
    const VoiceId voice = PlayLoop(engine, 0.5f, 2);
    REQUIRE(RenderFrames(engine, 960).back() == doctest::Approx(0.25f));

    SUBCASE("the voice keeps the removed group")
    {
        engine.SetMixerGroups(std::span<const MixerGroupDesc>(FLAT_GROUPS).first(1));
        // グループを通さない 0.5 を出さない。
        CHECK(RenderFrames(engine, 480).back() == 0.0f);
    }
    SUBCASE("the voice moves out of the removed group")
    {
        engine.SetMixerGroups(std::span<const MixerGroupDesc>(FLAT_GROUPS).first(1));
        engine.SetVoiceParameters(voice, VoiceParameters{.is_looping = true});
        const std::vector<float> after = RenderFrames(engine, 480);
        // 0 から上げ直す。途中で、グループを通さない大きさを超えない。
        CHECK(after.front() == 0.0f);
        CHECK(*std::ranges::max_element(after) <= 0.5f);
        CHECK(after.back() == doctest::Approx(0.5f).epsilon(0.001));
    }
}

TEST_CASE("mixer graph: a new voice starts in its group")
{
    AudioEngine engine{AudioEngineDesc{}};
    engine.SetMixerGroups(FLAT_GROUPS);
    // 枠を 1 回使い終える。
    const VoiceId old_voice =
        Play(engine, VoiceDesc{.clip = MakeConstantClip(0.5f, 100), .parameters = {.group_id = 1}});
    (void)RenderFrames(engine, 480);
    engine.Update(0.0);
    REQUIRE(engine.GetVoiceStatus(old_voice).is_finished);
    engine.DestroyVoice(old_voice);
    (void)RenderFrames(engine, 480);

    (void)PlayLoop(engine, 0.5f, 2);
    const std::vector<float> output = RenderFrames(engine, 480);

    CHECK(output.back() == doctest::Approx(0.25f).epsilon(0.001));
}

TEST_CASE("mixer graph: bad groups are refused")
{
    ThrowingAssertionHandler handler;
    AudioEngine engine{AudioEngineDesc{}};

    CHECK_THROWS(engine.SetMixerGroups(std::vector<MixerGroupDesc>(SDEngine::Audio::MAX_MIXER_GROUPS + 1, {.id = 1})));
    CHECK_THROWS(engine.SetMixerGroups(std::array<MixerGroupDesc, 1>{{{.id = 0}}}));
    CHECK_THROWS(engine.SetMixerGroups(std::array<MixerGroupDesc, 2>{{{.id = 1}, {.id = 1}}}));
    CHECK_THROWS(engine.SetMixerGroups(std::array<MixerGroupDesc, 2>{{{.id = 1, .parent = 1}, {.id = 2}}}));
    CHECK_THROWS(engine.SetMixerGroups(std::array<MixerGroupDesc, 1>{{{.id = 1, .gain = -1.0f}}}));
    CHECK_THROWS(engine.SetMixerGroups(std::array<MixerGroupDesc, 1>{{{.id = 1, .gain = std::nanf("")}}}));
}

TEST_CASE("mixer graph: a reused place starts from zero")
{
    const std::array<MixerGroupDesc, 1> first{{{.id = 1, .gain = 1.0f}}};
    const std::array<MixerGroupDesc, 1> second{{{.id = 2, .gain = 1.0f}}};
    MixerGraph graph;
    std::vector<float> output(960, 0.0f);

    graph.BeginSegment(first, 480);
    std::fill_n(graph.FindInput(1), 960, 0.5f);
    graph.MixInto(output);
    // 添字で引くと、グループ 1 の値が返る。
    CHECK(graph.TakePeak(2) == 0.0f);

    graph.BeginSegment(second, 480);
    graph.MixInto(output);
    CHECK(graph.TakePeak(2) == 0.0f);
    // 上書きされた添字の、まだ読んでいない値は捨てる。
    CHECK(graph.TakePeak(1) == 0.0f);
    CHECK(graph.TakePeak(0) == 0.0f);
}

TEST_CASE("mixer graph: silent advance keeps the peak")
{
    AudioEngine engine{AudioEngineDesc{}};
    std::array<MixerGroupDesc, 1> groups{{{.id = 1, .gain = 1.0f}}};
    engine.SetMixerGroups(groups);
    const VoiceId voice = PlayLoop(engine, 0.5f, 1);
    REQUIRE(voice.IsValid());
    const std::array<uint32_t, 2> frame_counts{480, 480};
    const std::vector<float> rendered = RenderSegments(engine, frame_counts);
    REQUIRE(std::abs(rendered.back() - 0.5f) <= 0.001f);

    groups[0].gain = 0.25f;
    engine.SetMixerGroups(groups);
    // 装置が無いので、音を出さずに 480 フレーム進む。
    engine.Update(0.01);

    CHECK(std::abs(engine.TakeGroupPeak(1) - 0.5f) <= 0.001f);
    CHECK(engine.TakeGroupPeak(1) == 0.0f);
}

TEST_CASE("mixer graph: taking a peak resets it")
{
    const std::array<MixerGroupDesc, 1> groups{{{.id = 1, .gain = 0.5f}}};
    MixerGraph graph;
    std::vector<float> output(960, 0.0f);
    const auto mix = [&](float value) {
        graph.BeginSegment(groups, 480);
        std::fill_n(graph.FindInput(1), 960, value);
        graph.MixInto(output);
    };

    mix(-0.8f);
    mix(0.2f);
    CHECK(std::abs(graph.TakePeak(1) - 0.4f) <= 0.001f);
    CHECK(graph.TakePeak(1) == 0.0f);

    mix(0.2f);
    CHECK(std::abs(graph.TakePeak(1) - 0.1f) <= 0.001f);
}
