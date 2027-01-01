#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Audio/MixerEffectTestSupport.h"
#include "Audio/ReverbEffect.h"
#include "Common/AllocationCounter.h"

namespace
{
    using namespace SDEngine::Tests::Audio;
    using SDEngine::Audio::MixerGroupDesc;
    using SDEngine::Audio::ReverbEffect;
    using SDEngine::Audio::ReverbParameter;

    constexpr EffectParameters DEFAULTS{0.0f, -10000.0f, 0.0f,   1.0f,   0.5f,    -10000.0f, 0.02f,
                                        0.0f, 0.04f,     100.0f, 100.0f, 5000.0f, 0.0f,      250.0f};
    constexpr EffectParameters LOWEST{-10000.0f, -10000.0f, -10000.0f, 0.1f, 0.1f,  -10000.0f, 0.0f,
                                      -10000.0f, 0.0f,      0.0f,      0.0f, 20.0f, -10000.0f, 20.0f};
    constexpr EffectParameters HIGHEST{0.0f,    0.0f, 0.0f,   20.0f,  2.0f,     1000.0f, 0.3f,
                                       2000.0f, 0.1f, 100.0f, 100.0f, 20000.0f, 0.0f,    1000.0f};
    constexpr size_t PARAMETER_COUNT = DEFAULTS.size();

    [[nodiscard]] EffectParameters With(EffectParameters parameters, ReverbParameter parameter, float value)
    {
        parameters[static_cast<size_t>(parameter)] = value;
        return parameters;
    }

    // 後の響きだけを出す値。元の音を、測る値に混ぜない。高い音も同じ速さで減らす。
    [[nodiscard]] EffectParameters LateOnly()
    {
        EffectParameters parameters = DEFAULTS;
        parameters = With(parameters, ReverbParameter::DryLevel, -10000.0f);
        parameters = With(parameters, ReverbParameter::Room, 0.0f);
        return With(parameters, ReverbParameter::DecayHighFrequencyRatio, 1.0f);
    }

    [[nodiscard]] size_t FramesFor(float decay_time)
    {
        return static_cast<size_t>((decay_time * 2.0f + 1.0f) * SAMPLE_RATE);
    }

    [[nodiscard]] StereoSamples Impulse(const EffectParameters& parameters, size_t frame_count, float left = 1.0f,
                                        float right = 1.0f)
    {
        ReverbEffect effect;
        return RenderStereoImpulse(effect, parameters, left, right, frame_count);
    }

    [[nodiscard]] StereoSamples Impulse(const EffectParameters& parameters)
    {
        return Impulse(parameters, FramesFor(parameters[static_cast<size_t>(ReverbParameter::DecayTime)]));
    }

    [[nodiscard]] double EnergyDb(std::span<const float> samples)
    {
        double energy = 0.0;
        for (const float sample : samples)
        {
            energy += static_cast<double>(sample) * sample;
        }
        return 10.0 * std::log10(energy);
    }

    // from から後ろで、初めて 0 でない標本の位置。無ければ長さ。
    [[nodiscard]] size_t FirstNonZero(std::span<const float> samples, size_t from = 0)
    {
        for (size_t i = from; i < samples.size(); ++i)
        {
            if (samples[i] != 0.0f)
            {
                return i;
            }
        }
        return samples.size();
    }

    [[nodiscard]] float MaxAbs(std::span<const float> samples)
    {
        float level = 0.0f;
        for (const float sample : samples)
        {
            level = std::max(level, std::abs(sample));
        }
        return level;
    }

    [[nodiscard]] double Rms(std::span<const float> samples)
    {
        return std::sqrt(std::pow(10.0, EnergyDb(samples) / 10.0) / static_cast<double>(samples.size()));
    }

    // 左の出力の、その周波数の大きさ（dB）。
    [[nodiscard]] double LeftMagnitude(const EffectParameters& parameters, double frequency)
    {
        ReverbEffect effect;
        std::vector<float> interleaved(FramesFor(1.0f) * 2, 0.0f);
        interleaved[0] = 1.0f;
        interleaved[1] = 1.0f;
        ProcessFrames(effect, interleaved, parameters, 0, interleaved.size() / 2);
        return MagnitudeAt(interleaved, frequency);
    }

    // 種を固定した一様な乱数。-amplitude〜amplitude。
    [[nodiscard]] std::vector<float> MakeNoise(float amplitude, uint32_t seed, size_t count)
    {
        std::vector<float> samples(count);
        uint32_t state = seed * 2654435761u + 1u;
        for (float& sample : samples)
        {
            state = state * 1664525u + 1013904223u;
            sample = amplitude * (static_cast<float>(state >> 8) / 8388608.0f - 1.0f);
        }
        return samples;
    }

    // 左右に同じ雑音を入れた波形。
    [[nodiscard]] std::vector<float> MakeStereoNoise(float amplitude, size_t frame_count)
    {
        const std::vector<float> mono = MakeNoise(amplitude, 1, frame_count);
        std::vector<float> interleaved(frame_count * 2);
        for (size_t frame = 0; frame < frame_count; ++frame)
        {
            interleaved[frame * 2] = mono[frame];
            interleaved[frame * 2 + 1] = mono[frame];
        }
        return interleaved;
    }

    [[nodiscard]] std::vector<float> LeftOf(std::span<const float> interleaved)
    {
        std::vector<float> left(interleaved.size() / 2);
        for (size_t frame = 0; frame < left.size(); ++frame)
        {
            left[frame] = interleaved[frame * 2];
        }
        return left;
    }

    [[nodiscard]] MixerEffectDesc Effect(uint32_t id, const EffectParameters& parameters, uint32_t group = 0)
    {
        return MixerEffectDesc{.id = id, .group = group, .type = MixerEffectType::Reverb, .parameters = parameters};
    }

    // 時間と確保を測る場面の値。元の音だけで期待値を満たさないよう、元の音は出さない。
    [[nodiscard]] EffectParameters SceneParameters(bool is_second)
    {
        EffectParameters parameters = DEFAULTS;
        parameters = With(parameters, ReverbParameter::DryLevel, -10000.0f);
        parameters = With(parameters, ReverbParameter::Room, 0.0f);
        parameters = With(parameters, ReverbParameter::Reflections, 0.0f);
        parameters = With(parameters, ReverbParameter::RoomLowFrequency, -1000.0f);
        parameters = With(parameters, ReverbParameter::DecayTime, is_second ? 2.0f : 1.0f);
        parameters = With(parameters, ReverbParameter::RoomHighFrequency, is_second ? -2000.0f : -1000.0f);
        parameters = With(parameters, ReverbParameter::ReflectDelay, is_second ? 0.03f : 0.02f);
        return With(parameters, ReverbParameter::Density, is_second ? 50.0f : 100.0f);
    }

    // 親 1 つと、その子。子ごとに、雑音の声を 4 つ鳴らす。Reverb は、子ごとに 1 つ。
    struct EngineScene
    {
        std::vector<MixerGroupDesc> groups;
        std::vector<MixerEffectDesc> effects;
    };

    [[nodiscard]] EngineScene MakeScene(AudioEngine& engine, uint32_t child_count, bool has_reverbs)
    {
        EngineScene scene;
        scene.groups.push_back({.id = 1});
        for (uint32_t child = 0; child < child_count; ++child)
        {
            scene.groups.push_back({.id = child + 2, .parent = 0});
            if (has_reverbs)
            {
                scene.effects.push_back(Effect(child + 1, SceneParameters(false), child + 1));
            }
        }
        engine.SetMixerGroups(scene.groups, scene.effects);
        for (uint32_t voice = 0; voice < child_count * 4; ++voice)
        {
            (void)Play(engine, VoiceDesc{.clip = AudioClipData::CreateFromSamples(MakeNoise(0.02f, voice + 10, 48000),
                                                                                  1, SAMPLE_RATE),
                                         .parameters = {.is_looping = true, .group_id = voice / 4 + 2}});
        }
        return scene;
    }

    // 係数の計算し直しと、読む位置の混ぜ替えが、どの回にも入るように、2 組の値を入れ替える。
    void SwapParameters(AudioEngine& engine, EngineScene& scene, uint32_t turn)
    {
        for (MixerEffectDesc& effect : scene.effects)
        {
            effect.parameters = SceneParameters(turn % 2 == 1);
        }
        engine.SetMixerGroups(scene.groups, scene.effects);
    }

    // 子のグループの最大値のうち、いちばん小さいもの。
    [[nodiscard]] float LowestChildPeak(AudioEngine& engine, const EngineScene& scene)
    {
        float lowest = 1.0e9f;
        for (size_t group = 1; group < scene.groups.size(); ++group)
        {
            lowest = std::min(lowest, engine.TakeGroupPeak(scene.groups[group].id));
        }
        return lowest;
    }
}

TEST_CASE("reverb: the tail falls by 60 dB in the decay time")
{
    for (const float decay_time : {0.5f, 1.0f, 3.0f})
    {
        CAPTURE(decay_time);
        const StereoSamples output = Impulse(With(LateOnly(), ReverbParameter::DecayTime, decay_time));
        const double left = MeasureDecayTime(output.left);
        const double right = MeasureDecayTime(output.right);
        MESSAGE("decay time " << decay_time << ": measured " << left << " s (left), " << right << " s (right)");
        CHECK(left == doctest::Approx(decay_time).epsilon(0.2));
        CHECK(right == doctest::Approx(decay_time).epsilon(0.2));
    }
}

TEST_CASE("reverb: high frequencies die faster")
{
    const auto measure = [](const EffectParameters& parameters, double frequency) {
        return MeasureDecayTime(FilterBand(Impulse(parameters).left, frequency));
    };
    const EffectParameters damped = With(LateOnly(), ReverbParameter::DecayHighFrequencyRatio, 0.5f);
    const double damped_low = measure(damped, 1000.0);
    const double damped_high = measure(damped, 5000.0);
    const double damped_top = measure(damped, 10000.0);
    const double even_low = measure(LateOnly(), 1000.0);
    const double even_high = measure(LateOnly(), 5000.0);
    const double low_reference = measure(With(damped, ReverbParameter::HighFrequencyReference, 1000.0f), 1000.0);
    MESSAGE("ratio 0.5: 1 kHz " << damped_low << " s, 5 kHz " << damped_high << " s, 10 kHz " << damped_top
                                << " s. ratio 1: 1 kHz " << even_low << " s, 5 kHz " << even_high
                                << " s. reference 1000: 1 kHz " << low_reference << " s");

    CHECK(damped_high <= damped_low * 0.8);
    CHECK(even_high >= even_low * 0.9);
    CHECK(even_high <= even_low * 1.1);
    CHECK(low_reference <= 0.7);
}

TEST_CASE("reverb: density keeps the decay time")
{
    const EffectParameters sparse = With(LateOnly(), ReverbParameter::Density, 0.0f);
    for (const float decay_time : {0.5f, 1.0f, 3.0f})
    {
        CAPTURE(decay_time);
        const double measured = MeasureDecayTime(Impulse(With(sparse, ReverbParameter::DecayTime, decay_time)).left);
        MESSAGE("density 0, decay time " << decay_time << ": measured " << measured << " s");
        CHECK(measured == doctest::Approx(decay_time).epsilon(0.2));
    }

    // 動いているあいだに Density を変えても、倍率が新しい長さに合うこと。
    ReverbEffect effect;
    std::vector<float> silence(4800 * 2, 0.0f);
    ProcessFrames(effect, silence, LateOnly(), 0, 4800);
    ProcessFrames(effect, silence, sparse, 0, 4800);
    const StereoSamples output = RenderStereoImpulse(effect, sparse, 1.0f, 1.0f, FramesFor(1.0f));
    CHECK(MeasureDecayTime(output.left) == doctest::Approx(1.0).epsilon(0.2));
}

TEST_CASE("reverb: density changes the spacing")
{
    const EffectParameters sharp = With(LateOnly(), ReverbParameter::Diffusion, 0.0f);
    const std::vector<float> sparse = Impulse(With(sharp, ReverbParameter::Density, 0.0f)).left;
    const std::vector<float> dense = Impulse(sharp).left;

    CHECK(FirstNonZero(sparse) == 4238);
    CHECK(FirstNonZero(dense) == 4238);
    CHECK(FirstNonZero(sparse, 4239) == 4238 + 147);
    CHECK(FirstNonZero(dense, 4239) == 4238 + 294);
}

TEST_CASE("reverb: diffusion spreads the peaks")
{
    const float sharp = MaxAbs(Impulse(With(LateOnly(), ReverbParameter::Diffusion, 0.0f)).left);
    const float spread = MaxAbs(Impulse(LateOnly()).left);
    MESSAGE("peak: diffusion 0 " << sharp << ", diffusion 100 " << spread);
    CHECK(spread > 0.0f);
    CHECK(sharp >= spread * 2.0f);
}

TEST_CASE("reverb: levels scale their own parts")
{
    const auto energy = [](const EffectParameters& parameters) { return EnergyDb(Impulse(parameters).left); };
    const double late = energy(LateOnly());
    CHECK(late - energy(With(LateOnly(), ReverbParameter::Reverb, -1000.0f)) == doctest::Approx(10.0).epsilon(0.01));
    CHECK(late - energy(With(LateOnly(), ReverbParameter::Room, -1000.0f)) == doctest::Approx(10.0).epsilon(0.01));

    const EffectParameters early = With(LateOnly(), ReverbParameter::Reverb, -10000.0f);
    const double early_full = energy(With(early, ReverbParameter::Reflections, 0.0f));
    const double early_lowered = energy(With(early, ReverbParameter::Reflections, -1000.0f));
    MESSAGE("energy: late " << late << " dB, early " << early_full << " dB");
    CHECK(std::abs(early_full - 3.0) <= 1.0);
    CHECK(std::abs(early_lowered + 7.0) <= 1.0);

    const EffectParameters both = With(LateOnly(), ReverbParameter::Reflections, 0.0f);
    CHECK(energy(both) - energy(With(both, ReverbParameter::Room, -1000.0f)) == doctest::Approx(10.0).epsilon(0.01));
}

TEST_CASE("reverb: room shelves follow their references")
{
    const auto difference = [](const EffectParameters& parameters, double frequency) {
        return LeftMagnitude(parameters, frequency) - LeftMagnitude(LateOnly(), frequency);
    };
    const EffectParameters high = With(LateOnly(), ReverbParameter::RoomHighFrequency, -1000.0f);
    CHECK(std::abs(difference(high, 100.0) - 0.0) <= 0.2);
    CHECK(std::abs(difference(high, 5000.0) + 5.0) <= 0.2);
    CHECK(std::abs(difference(high, 20000.0) + 9.9) <= 0.2);
    CHECK(std::abs(difference(With(high, ReverbParameter::HighFrequencyReference, 1000.0f), 1000.0) + 5.0) <= 0.2);

    const EffectParameters low = With(LateOnly(), ReverbParameter::RoomLowFrequency, -1000.0f);
    CHECK(std::abs(difference(low, 20.0) + 9.9) <= 0.2);
    CHECK(std::abs(difference(low, 250.0) + 5.0) <= 0.2);
    CHECK(std::abs(difference(low, 5000.0) - 0.0) <= 0.2);
    CHECK(std::abs(difference(With(low, ReverbParameter::LowFrequencyReference, 1000.0f), 1000.0) + 5.0) <= 0.2);
}

TEST_CASE("reverb: the level does not follow the decay time")
{
    for (const float decay_time : {0.1f, 0.5f, 1.0f, 3.0f})
    {
        CAPTURE(decay_time);
        const double energy = EnergyDb(Impulse(With(LateOnly(), ReverbParameter::DecayTime, decay_time)).left);
        MESSAGE("decay time " << decay_time << ": energy " << energy << " dB");
        if (decay_time >= 0.5f)
        {
            CHECK(std::abs(energy - 3.0) <= 1.0);
        }
    }
}

TEST_CASE("reverb: the parts start at their delays")
{
    EffectParameters early = With(LateOnly(), ReverbParameter::Reflections, 0.0f);
    early = With(early, ReverbParameter::Reverb, -10000.0f);
    const size_t early_start = FirstNonZero(Impulse(early).left);
    const size_t late_start = FirstNonZero(Impulse(LateOnly()).left);
    MESSAGE("start: early " << early_start << ", late " << late_start << " frames");

    CHECK(std::abs(static_cast<double>(early_start) - 960.0) <= 48.0);
    CHECK(std::abs(static_cast<double>(late_start) - 2880.0) <= 144.0);
}

TEST_CASE("reverb: both ears hear a one sided sound")
{
    const StereoSamples one_sided = Impulse(LateOnly(), FramesFor(1.0f), 1.0f, 0.0f);
    const StereoSamples both = Impulse(LateOnly());
    const double left = EnergyDb(one_sided.left);

    CHECK(std::abs(EnergyDb(one_sided.right) - left) <= 1.0);
    CHECK(std::abs(EnergyDb(both.left) - left - 6.0) <= 0.5);
}

TEST_CASE("reverb: the lowest room is the dry sound")
{
    const auto render = [](const EffectParameters* parameters) {
        AudioEngine engine{AudioEngineDesc{}};
        const std::array<MixerGroupDesc, 1> master{{{.id = 1}}};
        if (parameters != nullptr)
        {
            const std::array<MixerEffectDesc, 1> effects{{Effect(1, *parameters)}};
            engine.SetMixerGroups(master, effects);
        }
        else
        {
            engine.SetMixerGroups(master);
        }
        (void)Play(engine, VoiceDesc{.clip = MakeSineClip(440.0, 0.5, 48000),
                                     .parameters = {.is_looping = true, .group_id = 1}});
        return RenderFrames(engine, 9600);
    };
    const std::vector<float> dry = render(nullptr);
    EffectParameters loud = With(DEFAULTS, ReverbParameter::Reverb, 2000.0f);
    loud = With(loud, ReverbParameter::Reflections, 1000.0f);
    for (const EffectParameters& parameters : {DEFAULTS, loud})
    {
        const std::vector<float> output = render(&parameters);
        float max_difference = 0.0f;
        for (size_t i = 0; i < dry.size(); ++i)
        {
            max_difference = std::max(max_difference, std::abs(output[i] - dry[i]));
        }
        CHECK(MaxLevel(dry, 0, 9600) > 0.1f);
        CHECK(max_difference <= 0.001f);
        CHECK(output == dry);
    }
}

TEST_CASE("reverb: dry level scales only the dry sound")
{
    const EffectParameters base = With(LateOnly(), ReverbParameter::Reflections, 0.0f);
    const std::vector<float> full = Impulse(With(base, ReverbParameter::DryLevel, 0.0f)).left;
    const std::vector<float> lowered = Impulse(With(base, ReverbParameter::DryLevel, -1000.0f)).left;
    const std::vector<float> none = Impulse(base).left;

    CHECK(full[0] == doctest::Approx(1.0).epsilon(0.001));
    CHECK(lowered[0] == doctest::Approx(0.3162).epsilon(0.001));
    CHECK(std::abs(none[0]) <= 0.001f);
    CHECK(MaxAbs(std::span<const float>(none).subspan(1)) > 0.01f);
    float max_difference = 0.0f;
    for (size_t i = 1; i < none.size(); ++i)
    {
        max_difference = std::max({max_difference, std::abs(full[i] - none[i]), std::abs(lowered[i] - none[i])});
    }
    CHECK(max_difference <= 1.0e-6f);
}

TEST_CASE("reverb: the tail continues and ends in exact zeros")
{
    AudioEngine engine{AudioEngineDesc{}};
    const std::array<MixerGroupDesc, 1> master{{{.id = 1}}};
    const std::array<MixerEffectDesc, 1> effects{{Effect(1, With(DEFAULTS, ReverbParameter::Room, 0.0f))}};
    engine.SetMixerGroups(master, effects);
    const VoiceId voice = Play(
        engine, VoiceDesc{.clip = MakeSineClip(440.0, 0.5, 48000), .parameters = {.is_looping = true, .group_id = 1}});
    (void)RenderFrames(engine, 480);
    engine.DestroyVoice(voice);
    const std::vector<float> tail = RenderFrames(engine, 288000);

    CHECK(MaxLevel(tail, 24000, 24480) > 0.0f);
    CHECK(std::ranges::all_of(tail, [](float value) { return std::isfinite(value); }));
    CHECK(IsAllZero(std::span<const float>(tail).last(48000 * 2)));
}

TEST_CASE("reverb: extreme values stay finite")
{
    std::vector<float> input = MakeStereoNoise(0.25f, 144000);
    std::fill(input.begin() + 96000 * 2, input.end(), 0.0f);
    // must_sound が真の組は、雑音の終わりに響きが出ていること。
    const auto run = [&](const EffectParameters& parameters, bool must_sound) {
        ReverbEffect effect;
        std::vector<float> output = input;
        ProcessFrames(effect, output, parameters, 0, 144000);
        CHECK(std::ranges::all_of(output, [](float value) { return std::isfinite(value); }));
        CHECK(MaxLevel(output, 0, 144000) <= 50.0f);
        const double level = Rms(std::span<const float>(LeftOf(output)).subspan(91200, 4800));
        CAPTURE(level);
        CHECK((!must_sound || level >= 0.01));
        return std::pair{static_cast<double>(MaxLevel(output, 0, 144000)), level};
    };

    EffectParameters negative;
    negative.fill(-1.0e30f);
    EffectParameters positive;
    positive.fill(1.0e30f);
    double max_level = 0.0;
    for (const EffectParameters& parameters : {LOWEST, HIGHEST, negative, positive})
    {
        max_level = std::max(max_level, run(parameters, false).first);
    }

    // 響きが出る値に固定して、響きの形を決める項目だけを端にする。
    constexpr std::array<ReverbParameter, 6> FIXED{
        ReverbParameter::DryLevel,         ReverbParameter::Room,        ReverbParameter::RoomHighFrequency,
        ReverbParameter::RoomLowFrequency, ReverbParameter::Reflections, ReverbParameter::Reverb};
    const auto fix = [&](EffectParameters parameters) {
        for (const ReverbParameter parameter : FIXED)
        {
            parameters[static_cast<size_t>(parameter)] = 0.0f;
        }
        parameters = With(parameters, ReverbParameter::DryLevel, -10000.0f);
        parameters = With(parameters, ReverbParameter::Reflections, -10000.0f);
        return With(parameters, ReverbParameter::Reverb, 2000.0f);
    };
    EffectParameters short_bright = With(fix(DEFAULTS), ReverbParameter::DecayTime, 0.1f);
    short_bright = With(short_bright, ReverbParameter::HighFrequencyReference, 20000.0f);
    EffectParameters long_dark = With(fix(DEFAULTS), ReverbParameter::DecayTime, 20.0f);
    long_dark = With(long_dark, ReverbParameter::HighFrequencyReference, 20.0f);
    double min_level = 1.0e9;
    for (const EffectParameters& parameters :
         {fix(LOWEST), fix(HIGHEST), With(fix(DEFAULTS), ReverbParameter::DecayHighFrequencyRatio, 0.1f), short_bright,
          long_dark})
    {
        const auto [peak, level] = run(parameters, true);
        max_level = std::max(max_level, peak);
        min_level = std::min(min_level, level);
    }
    MESSAGE("extreme values: highest peak " << max_level << ", lowest level while sounding " << min_level);
}

TEST_CASE("reverb: fast damping neither blocks nor sticks")
{
    for (const float decay_time : {0.1f, 0.3f, 0.5f})
    {
        CAPTURE(decay_time);
        const EffectParameters even = With(LateOnly(), ReverbParameter::DecayTime, decay_time);
        const EffectParameters damped = With(even, ReverbParameter::DecayHighFrequencyRatio, 0.1f);
        const double energy = EnergyDb(Impulse(damped).left);
        CHECK(energy >= -30.0);

        ReverbEffect effect;
        std::vector<float> input = MakeConstantInput(0.25f, 48000);
        ProcessFrames(effect, input, even, 0, 48000);
        input = MakeConstantInput(0.25f, 48000);
        ProcessFrames(effect, input, damped, 0, 48000);
        uint32_t silent_after = 0;
        while (!effect.IsSilent() && silent_after < 480000)
        {
            std::vector<float> silence(CHUNK_FRAMES * 2, 0.0f);
            effect.Process(silence, damped);
            silent_after += CHUNK_FRAMES;
        }
        MESSAGE("decay time " << decay_time << ": energy " << energy << " dB, silent after " << silent_after / 48000.0
                              << " s");
        CHECK(silent_after <= 4 * 48000);

        effect.Reset();
        std::vector<float> after_reset(4800 * 2, 0.0f);
        ProcessFrames(effect, after_reset, damped, 0, 4800);
        CHECK(IsAllZero(after_reset));
    }
}

TEST_CASE("reverb: sudden changes stay small")
{
    constexpr size_t CHANGE_FRAME = 48000;
    constexpr size_t FRAME_COUNT = 144000;
    EffectParameters base = With(DEFAULTS, ReverbParameter::Room, 0.0f);
    base = With(base, ReverbParameter::Reflections, 0.0f);
    std::array<double, PARAMETER_COUNT> worst{};
    for (size_t changed = 0; changed < PARAMETER_COUNT; ++changed)
    {
        EffectParameters others = base;
        // 変える項目が効くように、組になる項目を動かしておく。
        switch (static_cast<ReverbParameter>(changed))
        {
        case ReverbParameter::ReverbDelay:
            others = With(others, ReverbParameter::Reverb, 2000.0f);
            break;
        case ReverbParameter::HighFrequencyReference:
            others = With(others, ReverbParameter::RoomHighFrequency, -2000.0f);
            break;
        case ReverbParameter::LowFrequencyReference:
            others = With(others, ReverbParameter::RoomLowFrequency, -4000.0f);
            break;
        default:
            break;
        }
        for (uint32_t turn = 0; turn < 16; ++turn)
        {
            const bool is_rising = turn % 2 == 0;
            EffectParameters before = others;
            EffectParameters after = others;
            before[changed] = is_rising ? LOWEST[changed] : HIGHEST[changed];
            after[changed] = is_rising ? HIGHEST[changed] : LOWEST[changed];
            // 1 周期（48000 ÷ 105 フレーム）の 8 分の 1 ずつ、初めの位相をずらす。
            const double phase_frames = (turn / 2) * (48000.0 / 105.0) / 8.0;
            std::vector<float> output(FRAME_COUNT * 2);
            for (size_t frame = 0; frame < FRAME_COUNT; ++frame)
            {
                output[frame * 2] = SineValue(105.0, 0.1, static_cast<double>(frame) + phase_frames);
                output[frame * 2 + 1] = output[frame * 2];
            }
            ReverbEffect effect;
            ProcessFrames(effect, output, before, 0, CHANGE_FRAME);
            ProcessFrames(effect, output, after, CHANGE_FRAME, FRAME_COUNT);

            const float steady = std::max(MaxFrameStep(output, CHANGE_FRAME - 9600, CHANGE_FRAME),
                                          MaxFrameStep(output, FRAME_COUNT - 9600, FRAME_COUNT));
            const float moving = MaxFrameStep(output, CHANGE_FRAME, CHANGE_FRAME + 24000);
            worst[changed] = std::max(worst[changed], static_cast<double>(moving - steady));
            const float allowed = static_cast<ReverbParameter>(changed) == ReverbParameter::DecayTime ? 0.03f : 0.008f;
            CAPTURE(changed);
            CAPTURE(turn);
            CHECK(moving <= steady + allowed);
        }
    }
    std::string summary;
    for (const double value : worst)
    {
        summary += " " + std::to_string(value);
    }
    MESSAGE("largest step over the steady step, by parameter:" << summary);
}

TEST_CASE("reverb: lowering the room keeps the tail")
{
    ReverbEffect effect;
    std::vector<float> output(14400 * 2, 0.0f);
    output[0] = 1.0f;
    output[1] = 1.0f;
    ProcessFrames(effect, output, LateOnly(), 0, 4800);
    ProcessFrames(effect, output, With(LateOnly(), ReverbParameter::Room, -10000.0f), 4800, 14400);

    CHECK(MaxLevel(output, 9600, 10080) > 0.0f);
}

TEST_CASE("reverb: a segment is timed")
{
    using Clock = std::chrono::steady_clock;
    constexpr uint32_t WARM_UP_COUNT = 100;
    constexpr uint32_t MEASURED_COUNT = 1000;
    constexpr uint32_t LAST_COUNT = 10;
    struct Timing
    {
        double total_ms = 0.0;
        double max_ms = 0.0;

        void Add(uint32_t turn, Clock::time_point start)
        {
            const double elapsed_ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
            if (turn >= WARM_UP_COUNT)
            {
                this->total_ms += elapsed_ms;
                this->max_ms = std::max(this->max_ms, elapsed_ms);
            }
        }

        void Report(const std::string& title) const
        {
            MESSAGE(title << ": average " << this->total_ms / MEASURED_COUNT << " ms, max " << this->max_ms
                          << " ms per 480 frames");
        }
    };

    const std::vector<float> noise = MakeStereoNoise(0.25f, 48000);
    const auto measure_direct = [&](uint32_t effect_count, const std::string& title) {
        std::vector<ReverbEffect> effects(effect_count);
        std::vector<std::vector<float>> buffers(effect_count, std::vector<float>(CHUNK_FRAMES * 2));
        std::vector<double> last_energy(effect_count, 0.0);
        const EffectParameters parameters = SceneParameters(false);
        Timing timing;
        bool is_finite = true;
        for (uint32_t turn = 0; turn < WARM_UP_COUNT + MEASURED_COUNT; ++turn)
        {
            const size_t offset = static_cast<size_t>(turn % 100) * CHUNK_FRAMES * 2;
            for (std::vector<float>& buffer : buffers)
            {
                std::copy_n(noise.begin() + static_cast<std::ptrdiff_t>(offset), buffer.size(), buffer.begin());
            }
            const Clock::time_point start = Clock::now();
            for (uint32_t effect = 0; effect < effect_count; ++effect)
            {
                effects[effect].Process(buffers[effect], parameters);
            }
            timing.Add(turn, start);
            for (uint32_t effect = 0; effect < effect_count; ++effect)
            {
                is_finite = is_finite && std::ranges::all_of(buffers[effect], [](float v) { return std::isfinite(v); });
                if (turn >= WARM_UP_COUNT + MEASURED_COUNT - LAST_COUNT)
                {
                    last_energy[effect] += std::pow(10.0, EnergyDb(LeftOf(buffers[effect])) / 10.0);
                }
            }
        }
        timing.Report(title);
        CHECK(is_finite);
        for (const double energy : last_energy)
        {
            CHECK(std::sqrt(energy / (LAST_COUNT * CHUNK_FRAMES)) >= 0.01);
        }
    };
    measure_direct(1, "1 reverb");
    measure_direct(8, "8 reverbs");

    const auto measure_engine = [](bool has_reverbs, bool swaps, const std::string& title) {
        AudioEngine engine{AudioEngineDesc{}};
        EngineScene scene = MakeScene(engine, 8, has_reverbs);
        std::vector<float> output(CHUNK_FRAMES * 2);
        Timing timing;
        bool is_finite = true;
        for (uint32_t turn = 0; turn < WARM_UP_COUNT + MEASURED_COUNT; ++turn)
        {
            if (swaps)
            {
                SwapParameters(engine, scene, turn);
            }
            engine.Update(0.0);
            if (turn == WARM_UP_COUNT + MEASURED_COUNT - LAST_COUNT)
            {
                (void)LowestChildPeak(engine, scene);
            }
            const Clock::time_point start = Clock::now();
            engine.Render(output);
            timing.Add(turn, start);
            is_finite = is_finite && std::ranges::all_of(output, [](float value) { return std::isfinite(value); });
        }
        timing.Report(title);
        CHECK(is_finite);
        CHECK(LowestChildPeak(engine, scene) >= 0.01f);
    };
    measure_engine(false, false, "32 voices and no effects");
    measure_engine(true, false, "32 voices and 8 reverbs");
    measure_engine(true, true, "32 voices and 8 reverbs, values change every segment");
}

TEST_CASE("reverb: no allocation while mixing")
{
    AudioEngine engine{AudioEngineDesc{}};
    EngineScene scene = MakeScene(engine, 2, true);
    std::vector<float> output(CHUNK_FRAMES * 2);
    const auto run = [&](uint32_t count) {
        for (uint32_t turn = 0; turn < count; ++turn)
        {
            SwapParameters(engine, scene, turn);
            engine.Update(0.0);
            engine.Render(output);
        }
    };
    run(10);
    (void)LowestChildPeak(engine, scene);
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    run(200);
    const uint64_t allocations = SDEngine::Tests::GetThreadAllocationCount() - before;

    // Debug では、標準ライブラリの検査が確保することがある。
#ifdef NDEBUG
    CHECK(allocations == 0);
#else
    MESSAGE("allocations while mixing: " << allocations);
#endif
    CHECK(LowestChildPeak(engine, scene) >= 0.01f);
}
