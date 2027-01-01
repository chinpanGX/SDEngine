#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include <doctest/doctest.h>

#include "Audio/MixerEffectRunner.h"
#include "Audio/MixerEffectTestSupport.h"

// 加工を、エンジンを通さずに直に動かすテスト。
namespace
{
    using namespace SDEngine::Tests::Audio;
    using SDEngine::Audio::CreateMixerEffect;
    using SDEngine::Audio::MixerEffectRunner;

    constexpr size_t SECOND = 48000;

    [[nodiscard]] std::vector<float> Impulse(MixerEffectType type, const EffectParameters& parameters,
                                             size_t frame_count = SECOND)
    {
        const std::unique_ptr<IMixerEffect> effect = CreateMixerEffect(type);
        return RenderImpulse(*effect, parameters, frame_count);
    }

    // 初めの値で begin から change まで、次の値で end まで処理する。
    [[nodiscard]] std::vector<float> ProcessWithChange(MixerEffectType type, std::vector<float> samples,
                                                       const EffectParameters& before, const EffectParameters& after,
                                                       size_t change_frame)
    {
        const std::unique_ptr<IMixerEffect> effect = CreateMixerEffect(type);
        ProcessFrames(*effect, samples, before, 0, change_frame);
        ProcessFrames(*effect, samples, after, change_frame, samples.size() / 2);
        return samples;
    }
}

TEST_CASE("mixer effect: low pass matches the measured slope")
{
    const std::array<float, 3> cutoffs{1000.0f, 500.0f, 100.0f};
    const std::array<double, 3> expected{-85.5, -81.3, -80.0};
    for (size_t index = 0; index < cutoffs.size(); ++index)
    {
        CAPTURE(cutoffs[index]);
        const std::vector<float> response = Impulse(MixerEffectType::LowPass, {cutoffs[index], 1.0f});
        CHECK(std::abs(MagnitudeAt(response, cutoffs[index]) + 3.0) <= 1.0);
        CHECK(std::abs(MagnitudeAt(response, cutoffs[index] * 10.0) - expected[index]) <= 2.0);
        CHECK(std::abs(MagnitudeAt(response, cutoffs[index] / 10.0)) <= 0.1);
    }
}

TEST_CASE("mixer effect: high pass matches the measured slope")
{
    const std::array<float, 2> cutoffs{1000.0f, 5000.0f};
    const std::array<double, 2> expected{-40.0, -40.6};
    for (size_t index = 0; index < cutoffs.size(); ++index)
    {
        CAPTURE(cutoffs[index]);
        const std::vector<float> response = Impulse(MixerEffectType::HighPass, {cutoffs[index], 1.0f});
        CHECK(std::abs(MagnitudeAt(response, cutoffs[index]) + 3.0) <= 1.0);
        CHECK(std::abs(MagnitudeAt(response, cutoffs[index] / 10.0) - expected[index]) <= 2.0);
    }
}

TEST_CASE("mixer effect: resonance raises the cutoff")
{
    const std::array<float, 3> resonances{2.0f, 5.0f, 10.0f};
    const std::array<double, 3> expected{9.0, 24.9, 37.0};
    for (size_t index = 0; index < resonances.size(); ++index)
    {
        CAPTURE(resonances[index]);
        const std::vector<float> response = Impulse(MixerEffectType::LowPass, {1000.0f, resonances[index]});
        CHECK(std::abs(MagnitudeAt(response, 1000.0) - expected[index]) <= 1.0);
    }
}

TEST_CASE("mixer effect: echo times and levels")
{
    // 123.4 ms は 5923.2 標本。整数に丸めて 5923。
    const std::vector<float> output = Impulse(MixerEffectType::Echo, {123.4f, 0.5f, 1.0f, 1.0f}, 14400);
    const std::array<size_t, 3> frames{0, 5923, 11846};
    const std::array<float, 3> levels{1.0f, 1.0f, 0.5f};
    for (size_t frame = 0; frame < output.size() / 2; ++frame)
    {
        const auto found = std::ranges::find(frames, frame);
        const float expected = found == frames.end() ? 0.0f : levels[static_cast<size_t>(found - frames.begin())];
        if (std::abs(output[frame * 2] - expected) > 0.001f || output[frame * 2 + 1] != 0.0f)
        {
            FAIL_CHECK("frame " << frame << " left " << output[frame * 2] << " right " << output[frame * 2 + 1]);
            break;
        }
    }
}

TEST_CASE("mixer effect: echo defaults repeat once")
{
    const std::vector<float> output = Impulse(MixerEffectType::Echo, {500.0f, 0.0f, 1.0f, 1.0f}, SECOND + 480);
    CHECK(output[24000 * 2] == doctest::Approx(1.0f).epsilon(0.001));
    CHECK(output[SECOND * 2] == 0.0f);
}

TEST_CASE("mixer effect: values outside the range are clamped")
{
    CHECK(Impulse(MixerEffectType::LowPass, {1.0f, 1.0f}) == Impulse(MixerEffectType::LowPass, {10.0f, 1.0f}));
    CHECK(Impulse(MixerEffectType::LowPass, {30000.0f, 1.0f}) == Impulse(MixerEffectType::LowPass, {22000.0f, 1.0f}));
    CHECK(Impulse(MixerEffectType::HighPass, {1000.0f, 50.0f}) == Impulse(MixerEffectType::HighPass, {1000.0f, 10.0f}));
    CHECK(Impulse(MixerEffectType::Echo, {6000.0f, 0.5f, 1.0f, 1.0f}, SECOND * 6) ==
          Impulse(MixerEffectType::Echo, {5000.0f, 0.5f, 1.0f, 1.0f}, SECOND * 6));
    CHECK(Impulse(MixerEffectType::Echo, {100.0f, 1.5f, 1.0f, 1.0f}) ==
          Impulse(MixerEffectType::Echo, {100.0f, 1.0f, 1.0f, 1.0f}));
    // 収めた値が、実際に効いている。
    CHECK(Impulse(MixerEffectType::Echo, {5000.0f, 0.5f, 1.0f, 1.0f}, SECOND * 6)[SECOND * 5 * 2] ==
          doctest::Approx(1.0f).epsilon(0.001));
    CHECK(Impulse(MixerEffectType::LowPass, {10.0f, 1.0f}) != Impulse(MixerEffectType::LowPass, {20.0f, 1.0f}));
}

TEST_CASE("mixer effect: bypass toggles smoothly and restarts empty")
{
    std::vector<float> samples = MakeConstantInput(0.1f, SECOND * 4);
    MixerEffectRunner runner(MixerEffectType::Echo);
    MixerEffectDesc desc{.id = 1, .type = MixerEffectType::Echo, .parameters = {100.0f, 0.5f, 1.0f, 1.0f}};
    for (size_t frame = 0; frame < SECOND * 4; frame += CHUNK_FRAMES)
    {
        desc.is_bypassed = frame >= 96000 && frame < 144000;
        runner.Process(std::span<float>(samples).subspan(frame * 2, CHUNK_FRAMES * 2), desc, true);
    }

    CHECK(MaxFrameStep(samples, SECOND, SECOND * 4) <= 0.01f);
    CHECK(std::all_of(samples.begin() + 96240 * 2, samples.begin() + 144000 * 2,
                      [](float value) { return value == 0.1f; }));
    // 外しているあいだの音と、外す前の残りは出ない。
    for (size_t frame = 144240; frame < 148800; ++frame)
    {
        if (std::abs(samples[frame * 2] - 0.1f) > 0.0001f)
        {
            FAIL_CHECK("frame " << frame << " is " << samples[frame * 2]);
            break;
        }
    }
    CHECK(std::abs(samples[191999 * 2] - 0.3f) <= 0.001f);
    CHECK(std::abs(samples[95999 * 2] - 0.3f) <= 0.001f);
}

TEST_CASE("mixer effect: sudden filter changes stay small")
{
    struct Scene
    {
        MixerEffectType type;
        EffectParameters before;
        EffectParameters after;
    };
    const std::array<Scene, 5> scenes{{
        {MixerEffectType::LowPass, {10.0f, 1.0f}, {22000.0f, 1.0f}},
        {MixerEffectType::LowPass, {22000.0f, 1.0f}, {10.0f, 1.0f}},
        {MixerEffectType::LowPass, {5000.0f, 1.0f}, {5000.0f, 10.0f}},
        {MixerEffectType::HighPass, {10.0f, 1.0f}, {22000.0f, 1.0f}},
        {MixerEffectType::HighPass, {22000.0f, 1.0f}, {10.0f, 1.0f}},
    }};
    float largest = 0.0f;
    for (size_t scene = 0; scene < scenes.size(); ++scene)
    {
        // 1 kHz の 1 周期は 48 フレーム。変える時刻を、その 8 か所にずらす。
        for (size_t phase = 0; phase < 8; ++phase)
        {
            CAPTURE(scene);
            CAPTURE(phase);
            const size_t change_frame = 9600 + phase * 6;
            const std::vector<float> output =
                ProcessWithChange(scenes[scene].type, MakeSineInput(1000.0, 0.25, 19200), scenes[scene].before,
                                  scenes[scene].after, change_frame);
            const float step = MaxFrameStep(output, 4800, 19200);
            largest = std::max(largest, step);
            CHECK(step <= 0.1f);
            // 変更が効いている。変えたあとの大きさは、初めから変えたあとの値で通したときに近い。
            // 10 Hz の Low Pass は、前の音が消えるのに時間が掛かるので、広めに見る。
            const std::vector<float> settled = ProcessWithChange(scenes[scene].type, MakeSineInput(1000.0, 0.25, 19200),
                                                                 scenes[scene].after, scenes[scene].after, 0);
            CHECK(std::abs(MaxLevel(output, 16800, 19200) - MaxLevel(settled, 16800, 19200)) <= 0.02f);
        }
    }
    MESSAGE("largest step of the filters: " << largest);
}

TEST_CASE("mixer effect: sudden echo changes stay small")
{
    const size_t frame_count = SECOND * 4;
    float largest = 0.0f;
    const auto run = [&largest, frame_count](std::vector<float> input, const EffectParameters& before,
                                             const EffectParameters& after, size_t change_frame) {
        std::vector<float> output =
            ProcessWithChange(MixerEffectType::Echo, std::move(input), before, after, change_frame);
        const float step = MaxFrameStep(output, SECOND, frame_count);
        largest = std::max(largest, step);
        CHECK(step <= 0.01f);
        return output;
    };

    SUBCASE("dry mix")
    {
        const std::vector<float> output =
            run(MakeConstantInput(0.1f, frame_count), {100.0f, 0.0f, 1.0f, 1.0f}, {100.0f, 0.0f, 0.0f, 1.0f}, 96000);
        CHECK(std::abs(output[95999 * 2] - 0.2f) <= 0.0001f);
        CHECK(std::abs(output[191999 * 2] - 0.1f) <= 0.0001f);
    }
    SUBCASE("wet mix")
    {
        const std::vector<float> output =
            run(MakeConstantInput(0.1f, frame_count), {100.0f, 0.0f, 1.0f, 1.0f}, {100.0f, 0.0f, 1.0f, 0.0f}, 96000);
        CHECK(std::abs(output[95999 * 2] - 0.2f) <= 0.0001f);
        CHECK(std::abs(output[191999 * 2] - 0.1f) <= 0.0001f);
    }
    SUBCASE("decay")
    {
        const std::vector<float> output =
            run(MakeConstantInput(0.1f, frame_count), {100.0f, 0.0f, 1.0f, 1.0f}, {100.0f, 0.9f, 1.0f, 1.0f}, 96000);
        CHECK(std::abs(output[191999 * 2] - 0.978f) <= 0.001f);
    }
    // 405 ms は 100 Hz の 40.5 周期。100 ms とは逆の位相になり、滑らかにしないと、波の山で 0.2 の段差が出る。
    SUBCASE("longer delay")
    {
        const std::vector<float> output =
            run(MakeSineInput(100.0, 0.1, frame_count), {100.0f, 0.0f, 1.0f, 1.0f}, {405.0f, 0.0f, 1.0f, 1.0f}, 96120);
        CHECK(MaxLevel(output, 144000, frame_count) <= 0.0001f);
    }
    SUBCASE("shorter delay")
    {
        const std::vector<float> output =
            run(MakeSineInput(100.0, 0.1, frame_count), {405.0f, 0.0f, 1.0f, 1.0f}, {100.0f, 0.0f, 1.0f, 1.0f}, 96120);
        CHECK(std::abs(MaxLevel(output, 144000, frame_count) - 0.2f) <= 0.0001f);
    }
    MESSAGE("largest step of the echo: " << largest);
}

TEST_CASE("mixer effect: the last delay wins during a crossfade")
{
    const std::unique_ptr<IMixerEffect> effect = CreateMixerEffect(MixerEffectType::Echo);
    std::vector<float> samples(19200 * 2, 0.0f);
    samples[0] = 1.0f;
    ProcessFrames(*effect, samples, {100.0f, 0.0f, 0.0f, 1.0f}, 0, 100);
    ProcessFrames(*effect, samples, {200.0f, 0.0f, 0.0f, 1.0f}, 100, 200);
    ProcessFrames(*effect, samples, {300.0f, 0.0f, 0.0f, 1.0f}, 200, 19200);

    CHECK(std::abs(samples[14400 * 2] - 1.0f) <= 0.001f);
    samples[14400 * 2] = 0.0f;
    CHECK(MaxLevel(samples, 0, 19200) == 0.0f);
}
