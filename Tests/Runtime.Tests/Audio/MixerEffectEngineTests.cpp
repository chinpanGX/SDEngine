#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Audio/MixerEffectTestSupport.h"
#include "Common/AllocationCounter.h"

// 加工を、AudioEngine を通して動かすテスト。
namespace
{
    using namespace SDEngine::Tests::Audio;
    using SDEngine::Audio::MixerGroupDesc;

    constexpr uint32_t LOOP_FRAMES = 48000;
    const std::array<MixerGroupDesc, 1> MASTER{{{.id = 1}}};

    [[nodiscard]] MixerEffectDesc Effect(uint32_t id, MixerEffectType type, const EffectParameters& parameters,
                                         uint32_t group = 0)
    {
        return MixerEffectDesc{.id = id, .group = group, .type = type, .parameters = parameters};
    }

    // 960 フレームで、480 番目だけ value。声の倍率が上がりきったあとに、1 標本だけ鳴る。
    [[nodiscard]] VoiceId PlayPulse(AudioEngine& engine, float value, uint32_t group_id = 1)
    {
        std::vector<float> samples(960, 0.0f);
        samples[480] = value;
        return Play(engine, VoiceDesc{.clip = AudioClipData::CreateFromSamples(std::move(samples), 1, SAMPLE_RATE),
                                      .parameters = {.group_id = group_id}});
    }

    [[nodiscard]] VoiceId PlaySine(AudioEngine& engine, double frequency, double amplitude, uint32_t group_id = 1)
    {
        return Play(engine, VoiceDesc{.clip = MakeSineClip(frequency, amplitude, LOOP_FRAMES),
                                      .parameters = {.is_looping = true, .group_id = group_id}});
    }

    void Append(std::vector<float>& output, const std::vector<float>& more)
    {
        output.insert(output.end(), more.begin(), more.end());
    }

    // 左の絶対値がいちばん大きいフレーム。
    [[nodiscard]] size_t PeakFrame(std::span<const float> interleaved)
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

    [[nodiscard]] double RootMeanSquare(std::span<const float> interleaved, size_t begin_frame, size_t end_frame)
    {
        double sum = 0.0;
        for (size_t frame = begin_frame; frame < end_frame; ++frame)
        {
            sum += static_cast<double>(interleaved[frame * 2]) * interleaved[frame * 2];
        }
        return std::sqrt(sum / static_cast<double>(end_frame - begin_frame));
    }

    const std::array<MixerEffectDesc, 1> DARK_LOW_PASS{{Effect(1, MixerEffectType::LowPass, {100.0f, 1.0f})}};

    // Master の Low Pass（Cutoff 100）に、5 kHz の音を鳴らした初めの 4800 フレーム。
    [[nodiscard]] std::vector<float> RenderDarkSine(AudioEngine& engine)
    {
        (void)PlaySine(engine, 5000.0, 0.5);
        return RenderFrames(engine, 4800);
    }

    [[nodiscard]] std::vector<float> RenderFreshDarkSine()
    {
        AudioEngine engine{AudioEngineDesc{}};
        engine.SetMixerGroups(MASTER, DARK_LOW_PASS);
        engine.Update(0.0);
        return RenderDarkSine(engine);
    }
}

TEST_CASE("mixer effect: order changes the result")
{
    // 10 ms の 5 kHz の音を鳴らし、Echo の待ちのあいだに Low Pass を閉じる。
    // Low Pass が前なら、音は閉じる前に通り抜けている。後ろなら、遅れて出た音が削られる。
    const auto render = [](bool is_low_pass_first) {
        AudioEngine engine{AudioEngineDesc{}};
        const auto effects = [is_low_pass_first](float cutoff) {
            const MixerEffectDesc echo = Effect(1, MixerEffectType::Echo, {200.0f, 0.0f, 0.0f, 1.0f});
            const MixerEffectDesc low_pass = Effect(2, MixerEffectType::LowPass, {cutoff, 1.0f});
            return is_low_pass_first ? std::array{low_pass, echo} : std::array{echo, low_pass};
        };
        engine.SetMixerGroups(MASTER, effects(20000.0f));
        (void)Play(engine, VoiceDesc{.clip = MakeSineClip(5000.0, 0.5, 480), .parameters = {.group_id = 1}});
        std::vector<float> output = RenderFrames(engine, 4800);
        engine.SetMixerGroups(MASTER, effects(500.0f));
        Append(output, RenderFrames(engine, 9600));
        return RootMeanSquare(output, 9600, 10080);
    };
    const double original = 0.5 / std::sqrt(2.0);

    CHECK(render(true) >= original * 0.5);
    CHECK(render(false) <= original * 0.05);
}

TEST_CASE("mixer effect: the volume keeps its place")
{
    // Echo の待ちのあいだに gain を下げる。gain のあとの Echo には、下げる前の音が入っている。
    const auto render = [](bool applies_after_gain) {
        AudioEngine engine{AudioEngineDesc{}};
        std::array<MixerEffectDesc, 1> effects{{Effect(1, MixerEffectType::Echo, {200.0f, 0.0f, 0.0f, 1.0f})}};
        effects[0].applies_after_gain = applies_after_gain;
        engine.SetMixerGroups(MASTER, effects);
        (void)PlayPulse(engine, 1.0f);
        std::vector<float> output = RenderFrames(engine, 4800);
        engine.SetMixerGroups(std::array<MixerGroupDesc, 1>{{{.id = 1, .gain = 0.1f}}}, effects);
        Append(output, RenderFrames(engine, 9600));
        CHECK(PeakFrame(output) == 10080);
        return MaxLevel(output, 0, output.size() / 2);
    };

    CHECK(std::abs(render(true) - 1.0f) <= 0.001f);
    CHECK(std::abs(render(false) - 0.1f) <= 0.001f);
}

TEST_CASE("mixer effect: bypass returns the same samples")
{
    const std::array<MixerGroupDesc, 1> groups{{{.id = 1, .gain = 0.5f}}};
    std::array<MixerEffectDesc, 3> effects{{
        Effect(1, MixerEffectType::LowPass, {500.0f, 2.0f}),
        Effect(2, MixerEffectType::Echo, {100.0f, 0.5f, 1.0f, 1.0f}),
        Effect(3, MixerEffectType::HighPass, {2000.0f, 1.0f}),
    }};
    effects[1].applies_after_gain = true;
    effects[2].applies_after_gain = true;
    for (MixerEffectDesc& effect : effects)
    {
        effect.is_bypassed = true;
    }
    AudioEngine plain{AudioEngineDesc{}};
    plain.SetMixerGroups(groups);
    (void)PlaySine(plain, 440.0, 0.5);
    AudioEngine bypassed{AudioEngineDesc{}};
    bypassed.SetMixerGroups(groups, effects);
    (void)PlaySine(bypassed, 440.0, 0.5);

    const std::vector<float> expected = RenderFrames(plain, 48000);
    CHECK(MaxLevel(expected, 0, 48000) > 0.2f);
    CHECK(RenderFrames(bypassed, 48000) == expected);
}

TEST_CASE("mixer effect: the first sound after an advance is processed")
{
    const std::vector<float> expected = RenderFreshDarkSine();
    // 5 kHz は、ほとんど通らない。
    CHECK(MaxLevel(expected, 0, 4800) <= 0.01f);

    AudioEngine engine{AudioEngineDesc{}};
    engine.SetMixerGroups(MASTER, DARK_LOW_PASS);
    for (int i = 0; i < 5; ++i)
    {
        engine.Update(0.1);
    }
    CHECK(RenderDarkSine(engine) == expected);
}

TEST_CASE("mixer effect: bypass changed in silence takes effect at once")
{
    const std::vector<float> expected = RenderFreshDarkSine();
    AudioEngine engine{AudioEngineDesc{}};
    std::array<MixerEffectDesc, 1> effects = DARK_LOW_PASS;
    effects[0].is_bypassed = true;
    engine.SetMixerGroups(MASTER, effects);
    CHECK(IsAllZero(RenderFrames(engine, 4800)));
    engine.SetMixerGroups(MASTER, DARK_LOW_PASS);
    CHECK(IsAllZero(RenderFrames(engine, 480)));

    CHECK(RenderDarkSine(engine) == expected);
}

TEST_CASE("mixer effect: no allocation while mixing")
{
    AudioEngine engine{AudioEngineDesc{}};
    std::array<MixerGroupDesc, 4> groups;
    std::array<MixerEffectDesc, 12> effects;
    for (uint32_t group = 0; group < groups.size(); ++group)
    {
        groups[group] = {.id = group + 1, .parent = group == 0 ? -1 : 0};
        effects[group * 3] = Effect(group * 3 + 1, MixerEffectType::LowPass, {5000.0f, 1.0f}, group);
        effects[group * 3 + 1] = Effect(group * 3 + 2, MixerEffectType::HighPass, {100.0f, 1.0f}, group);
        effects[group * 3 + 2] = Effect(group * 3 + 3, MixerEffectType::Echo, {100.0f, 0.5f, 1.0f, 0.5f}, group);
        (void)PlaySine(engine, 440.0 * (group + 1), 0.1, group + 1);
    }
    std::vector<float> output(CHUNK_FRAMES * 2);
    const auto run = [&](uint32_t count) {
        for (uint32_t i = 0; i < count; ++i)
        {
            for (uint32_t group = 0; group < groups.size(); ++group)
            {
                effects[group * 3].parameters[0] = 500.0f + 20.0f * static_cast<float>(i);
                effects[group * 3 + 1].parameters[1] = 1.0f + 0.01f * static_cast<float>(i);
                effects[group * 3 + 2].parameters[0] = 50.0f + static_cast<float>(i);
                effects[group * 3 + 2].is_bypassed = (i / 10) % 2 == 1;
            }
            engine.SetMixerGroups(groups, effects);
            engine.Update(0.0);
            engine.Render(output);
        }
    };
    run(10);
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    run(200);
    const uint64_t allocations = SDEngine::Tests::GetThreadAllocationCount() - before;

    // Debug では、標準ライブラリの検査が確保することがある。
#ifdef NDEBUG
    CHECK(allocations == 0);
#else
    MESSAGE("allocations while mixing: " << allocations);
#endif
    CHECK(MaxLevel(output, 0, CHUNK_FRAMES) > 0.01f);
}

TEST_CASE("mixer effect: the tail ends in exact zeros")
{
    AudioEngine engine{AudioEngineDesc{}};
    const std::array<MixerEffectDesc, 2> effects{{
        Effect(1, MixerEffectType::Echo, {100.0f, 0.5f, 1.0f, 1.0f}),
        Effect(2, MixerEffectType::LowPass, {5000.0f, 1.0f}),
    }};
    engine.SetMixerGroups(MASTER, effects);
    const VoiceId voice = PlaySine(engine, 440.0, 0.5);
    (void)RenderFrames(engine, 4800);
    engine.DestroyVoice(voice);
    const std::vector<float> tail = RenderFrames(engine, 240000);

    CHECK(MaxLevel(tail, 4800, 5280) > 0.01f);
    CHECK(std::ranges::all_of(tail, [](float value) { return std::isfinite(value); }));
    CHECK(IsAllZero(std::span<const float>(tail).last(48000 * 2)));
}

TEST_CASE("mixer effect: pausing holds the tail")
{
    const std::array<MixerEffectDesc, 1> effects{{Effect(1, MixerEffectType::Echo, {200.0f, 0.0f, 0.0f, 1.0f})}};
    AudioEngine plain{AudioEngineDesc{}};
    plain.SetMixerGroups(MASTER, effects);
    (void)PlayPulse(plain, 0.5f);
    const std::vector<float> expected = RenderFrames(plain, 14400);
    REQUIRE(PeakFrame(expected) == 10080);

    AudioEngine engine{AudioEngineDesc{}};
    engine.SetMixerGroups(MASTER, effects);
    (void)PlayPulse(engine, 0.5f);
    std::vector<float> output = RenderFrames(engine, 5280);
    engine.SetMixerEffectsPaused(true);
    Append(output, RenderFrames(engine, 48000));
    engine.SetMixerEffectsPaused(false);
    Append(output, RenderFrames(engine, 9600));

    CHECK(IsAllZero(std::span<const float>(output).subspan(5520 * 2, (53280 - 5520) * 2)));
    // 止めるときに 240 フレームだけ進む。戻した 4560 フレーム後に出る。
    CHECK(PeakFrame(output) == 57840);
    CHECK(std::abs(output[57840 * 2] - expected[10080 * 2]) <= 0.001f);
    CHECK(std::abs(expected[10080 * 2]) > 0.4f);
}

TEST_CASE("mixer effect: parents process their children")
{
    AudioEngine engine{AudioEngineDesc{}};
    const std::array<MixerGroupDesc, 2> groups{{{.id = 1}, {.id = 2, .parent = 0}}};
    const std::array<MixerEffectDesc, 1> effects{{Effect(1, MixerEffectType::LowPass, {1000.0f, 1.0f})}};
    engine.SetMixerGroups(groups, effects);
    (void)PlaySine(engine, 10000.0, 0.5, 2);
    (void)RenderFrames(engine, 4800);
    (void)engine.TakeGroupPeak(1);
    (void)engine.TakeGroupPeak(2);
    const std::vector<float> output = RenderFrames(engine, 4800);

    CHECK(MaxLevel(output, 0, 4800) <= 0.001f);
    CHECK(std::abs(engine.TakeGroupPeak(2) - 0.5f) <= 0.001f);
    CHECK(engine.TakeGroupPeak(1) <= 0.001f);
}

TEST_CASE("mixer effect: meters read the processed wave")
{
    AudioEngine engine{AudioEngineDesc{}};
    engine.SetMixerGroups(MASTER, DARK_LOW_PASS);
    (void)PlaySine(engine, 1000.0, 0.5);
    (void)RenderFrames(engine, 4800);
    (void)engine.TakeGroupPeak(1);
    const std::vector<float> output = RenderFrames(engine, 4800);
    const float level = MaxLevel(output, 0, 4800);

    // 4 次の Low Pass なので、1 kHz は約 -80 dB になる。
    CHECK(level > 0.00001f);
    CHECK(level < 0.001f);
    CHECK(std::abs(engine.TakeGroupPeak(1) - level) <= 0.0001f);
}

TEST_CASE("mixer effect: removed effects are kept until the mix moves on")
{
    AudioEngine engine{AudioEngineDesc{}};
    const std::array<MixerEffectDesc, 1> effects{{Effect(1, MixerEffectType::Echo, {100.0f, 0.0f, 0.0f, 1.0f})}};
    engine.SetMixerGroups(MASTER, effects);
    (void)PlayPulse(engine, 0.5f);
    std::vector<float> output = RenderFrames(engine, 960);
    REQUIRE(engine.GetMixerEffectCount() == 1);

    SUBCASE("a removed effect is freed after the next mix")
    {
        engine.SetMixerGroups(MASTER);
        engine.Update(0.0);
        CHECK(engine.GetMixerEffectCount() == 1);
        (void)RenderOnly(engine, 480);
        CHECK(engine.GetMixerEffectCount() == 1);
        engine.Update(0.0);
        CHECK(engine.GetMixerEffectCount() == 0);
    }
    SUBCASE("an effect that comes back keeps its tail")
    {
        SUBCASE("after an update")
        {
            engine.SetMixerGroups(MASTER);
            engine.Update(0.0);
            engine.SetMixerGroups(MASTER, effects);
            engine.Update(0.0);
        }
        SUBCASE("before an update")
        {
            engine.SetMixerGroups(MASTER);
            engine.SetMixerGroups(MASTER, effects);
        }
        CHECK(engine.GetMixerEffectCount() == 1);
        Append(output, RenderFrames(engine, 9600));
        engine.Update(0.0);
        CHECK(engine.GetMixerEffectCount() == 1);
        CHECK(PeakFrame(output) == 5280);
        CHECK(std::abs(output[5280 * 2] - 0.5f) <= 0.001f);
    }
}

TEST_CASE("mixer effect: bad effects are refused")
{
    ThrowingAssertionHandler handler;
    AudioEngine engine{AudioEngineDesc{}};
    const std::array<MixerGroupDesc, 2> groups{{{.id = 1}, {.id = 2, .parent = 0}}};
    const EffectParameters values{1000.0f, 1.0f};
    std::vector<MixerEffectDesc> many;
    for (uint32_t id = 1; id <= SDEngine::Audio::MAX_MIXER_EFFECTS + 1; ++id)
    {
        many.push_back(Effect(id, MixerEffectType::LowPass, values));
    }
    using Two = std::array<MixerEffectDesc, 2>;
    using One = std::array<MixerEffectDesc, 1>;

    CHECK_THROWS(engine.SetMixerGroups(groups, many));
    CHECK_THROWS(engine.SetMixerGroups(groups, One{{Effect(0, MixerEffectType::LowPass, values)}}));
    CHECK_THROWS(engine.SetMixerGroups(
        groups, Two{{Effect(1, MixerEffectType::LowPass, values), Effect(1, MixerEffectType::HighPass, values)}}));
    CHECK_THROWS(engine.SetMixerGroups(groups, One{{Effect(1, MixerEffectType::LowPass, values, 2)}}));
    CHECK_THROWS(engine.SetMixerGroups(
        groups, Two{{Effect(1, MixerEffectType::LowPass, values, 1), Effect(2, MixerEffectType::LowPass, values, 0)}}));
    CHECK_THROWS(engine.SetMixerGroups(
        groups, One{{Effect(1, MixerEffectType::LowPass, {std::numeric_limits<float>::quiet_NaN(), 1.0f})}}));
    CHECK(engine.GetMixerEffectCount() == 0);

    // 同じ番号の種類は変えられない。中の入れ物が、種類ごとに違うため。
    engine.SetMixerGroups(groups, One{{Effect(1, MixerEffectType::LowPass, values)}});
    CHECK_THROWS(engine.SetMixerGroups(groups, One{{Effect(1, MixerEffectType::HighPass, values)}}));
    CHECK(engine.GetMixerEffectCount() == 1);
}

TEST_CASE("mixer effect: a full mix is timed")
{
    using Clock = std::chrono::steady_clock;
    const auto measure = [](bool has_effects) {
        AudioEngine engine{AudioEngineDesc{}};
        std::array<MixerGroupDesc, 8> groups;
        std::vector<MixerEffectDesc> effects;
        for (uint32_t group = 0; group < groups.size(); ++group)
        {
            groups[group] = {.id = group + 1, .parent = group == 0 ? -1 : 0};
            if (has_effects)
            {
                effects.push_back(Effect(group * 3 + 1, MixerEffectType::LowPass, {2000.0f, 2.0f}, group));
                effects.push_back(Effect(group * 3 + 2, MixerEffectType::HighPass, {200.0f, 1.0f}, group));
                effects.push_back(Effect(group * 3 + 3, MixerEffectType::Echo, {250.0f, 0.5f, 1.0f, 0.5f}, group));
            }
        }
        const Clock::time_point setup_start = Clock::now();
        engine.SetMixerGroups(groups, effects);
        const double setup_ms = std::chrono::duration<double, std::milli>(Clock::now() - setup_start).count();
        for (uint32_t voice = 0; voice < SDEngine::Audio::MAX_MIXED_VOICES; ++voice)
        {
            (void)PlaySine(engine, 220.0 + 20.0 * voice, 0.02, voice % 8 + 1);
        }
        std::vector<float> output(CHUNK_FRAMES * 2);
        double total_ms = 0.0;
        double max_ms = 0.0;
        for (uint32_t i = 0; i < 200; ++i)
        {
            engine.Update(0.0);
            const Clock::time_point start = Clock::now();
            engine.Render(output);
            const double elapsed_ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
            total_ms += elapsed_ms;
            max_ms = std::max(max_ms, elapsed_ms);
        }
        const std::string title = has_effects ? "32 voices and 24 effects (8 echoes)" : "32 voices and no effects";
        MESSAGE(title << ": average " << total_ms / 200.0 << " ms, max " << max_ms
                      << " ms per 480 frames. SetMixerGroups " << setup_ms << " ms");
        CHECK(std::ranges::all_of(output, [](float value) { return std::isfinite(value); }));
        CHECK(MaxLevel(output, 0, CHUNK_FRAMES) > 0.001f);
        CHECK(std::isfinite(total_ms));
    };
    measure(false);
    measure(true);
}
