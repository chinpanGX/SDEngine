#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <span>
#include <vector>

#include "Audio/AudioTestSupport.h"
#include "Audio/MixerEffects.h"

namespace SDEngine::Tests::Audio
{
    using SDEngine::Audio::IMixerEffect;
    using SDEngine::Audio::MixerEffectDesc;
    using SDEngine::Audio::MixerEffectType;
    using EffectParameters = std::array<float, SDEngine::Audio::MAX_MIXER_EFFECT_PARAMETERS>;

    // interleaved の [begin_frame, end_frame) を、480 フレームずつ処理する。
    inline void ProcessFrames(IMixerEffect& effect, std::span<float> interleaved, const EffectParameters& parameters,
                              size_t begin_frame, size_t end_frame)
    {
        for (size_t frame = begin_frame; frame < end_frame; frame += CHUNK_FRAMES)
        {
            const size_t count = std::min<size_t>(CHUNK_FRAMES, end_frame - frame);
            effect.Process(interleaved.subspan(frame * 2, count * 2), parameters);
        }
    }

    // 左の初めの標本だけ 1 の入力を渡す。戻り値は、左右を交互に並べた出力。
    [[nodiscard]] inline std::vector<float> RenderImpulse(IMixerEffect& effect, const EffectParameters& parameters,
                                                          size_t frame_count)
    {
        std::vector<float> output(frame_count * 2, 0.0f);
        output[0] = 1.0f;
        ProcessFrames(effect, output, parameters, 0, frame_count);
        return output;
    }

    // インパルスの応答（左）の、その周波数の大きさ（dB）。
    [[nodiscard]] inline double MagnitudeAt(std::span<const float> interleaved, double frequency)
    {
        const double step = 2.0 * std::numbers::pi * frequency / SAMPLE_RATE;
        double real = 0.0;
        double imaginary = 0.0;
        for (size_t frame = 0; frame < interleaved.size() / 2; ++frame)
        {
            real += interleaved[frame * 2] * std::cos(step * static_cast<double>(frame));
            imaginary -= interleaved[frame * 2] * std::sin(step * static_cast<double>(frame));
        }
        return 20.0 * std::log10(std::sqrt(real * real + imaginary * imaginary));
    }

    // [begin_frame, end_frame) の、1 つ前のフレームとの差の最大。左右の両方を見る。begin_frame は 1 以上。
    [[nodiscard]] inline float MaxFrameStep(std::span<const float> interleaved, size_t begin_frame, size_t end_frame)
    {
        float max_step = 0.0f;
        for (size_t sample = begin_frame * 2; sample < end_frame * 2; ++sample)
        {
            max_step = std::max(max_step, std::abs(interleaved[sample] - interleaved[sample - 2]));
        }
        return max_step;
    }

    // [begin_frame, end_frame) の絶対値の最大。左右の両方を見る。
    [[nodiscard]] inline float MaxLevel(std::span<const float> interleaved, size_t begin_frame, size_t end_frame)
    {
        float level = 0.0f;
        for (size_t sample = begin_frame * 2; sample < end_frame * 2; ++sample)
        {
            level = std::max(level, std::abs(interleaved[sample]));
        }
        return level;
    }

    // 左右に同じ値を入れた波形。
    [[nodiscard]] inline std::vector<float> MakeConstantInput(float value, size_t frame_count)
    {
        return std::vector<float>(frame_count * 2, value);
    }

    [[nodiscard]] inline std::vector<float> MakeSineInput(double frequency, double amplitude, size_t frame_count)
    {
        std::vector<float> samples(frame_count * 2);
        for (size_t frame = 0; frame < frame_count; ++frame)
        {
            samples[frame * 2] = SineValue(frequency, amplitude, static_cast<double>(frame));
            samples[frame * 2 + 1] = samples[frame * 2];
        }
        return samples;
    }

    struct StereoSamples
    {
        std::vector<float> left;
        std::vector<float> right;
    };

    // 0 標本目だけ、左に left、右に right を入れる。480 フレームずつ処理する。
    [[nodiscard]] inline StereoSamples RenderStereoImpulse(IMixerEffect& effect, std::span<const float> parameters,
                                                           float left, float right, size_t frame_count)
    {
        std::vector<float> interleaved(frame_count * 2, 0.0f);
        interleaved[0] = left;
        interleaved[1] = right;
        for (size_t frame = 0; frame < frame_count; frame += CHUNK_FRAMES)
        {
            const size_t count = std::min<size_t>(CHUNK_FRAMES, frame_count - frame);
            effect.Process(std::span<float>(interleaved).subspan(frame * 2, count * 2), parameters);
        }
        StereoSamples samples{std::vector<float>(frame_count), std::vector<float>(frame_count)};
        for (size_t frame = 0; frame < frame_count; ++frame)
        {
            samples.left[frame] = interleaved[frame * 2];
            samples.right[frame] = interleaved[frame * 2 + 1];
        }
        return samples;
    }

    // 60 dB 小さくなるまでの時間（秒）。後ろから足し上げたエネルギーの曲線で、-5 dB から -35 dB までの時間を 2 倍する。
    // 初めの山と、終わりの雑音の床を避けるため。-35 dB まで下がらなければ、無限大。
    [[nodiscard]] inline double MeasureDecayTime(std::span<const float> samples)
    {
        std::vector<double> remaining(samples.size() + 1, 0.0);
        for (size_t i = samples.size(); i > 0; --i)
        {
            remaining[i - 1] = remaining[i] + static_cast<double>(samples[i - 1]) * samples[i - 1];
        }
        const auto find = [&](double decibels) {
            const double level = remaining[0] * std::pow(10.0, decibels / 10.0);
            return static_cast<double>(std::ranges::find_if(remaining, [&](double value) { return value <= level; }) -
                                       remaining.begin());
        };
        if (remaining[0] <= 0.0 || find(-35.0) >= static_cast<double>(samples.size()))
        {
            return std::numeric_limits<double>::infinity();
        }
        return 2.0 * (find(-35.0) - find(-5.0)) / SAMPLE_RATE;
    }

    // frequency を中心にした 1 オクターブの帯域だけを通す。山が 0 dB の 2 次の帯域通過を、2 回掛ける。
    [[nodiscard]] inline std::vector<float> FilterBand(std::span<const float> samples, double frequency)
    {
        const double w = 2.0 * std::numbers::pi * frequency / SAMPLE_RATE;
        const double alpha = std::sin(w) / (2.0 * std::numbers::sqrt2);
        std::vector<double> values(samples.begin(), samples.end());
        for (uint32_t pass = 0; pass < 2; ++pass)
        {
            double x1 = 0.0;
            double x2 = 0.0;
            double y1 = 0.0;
            double y2 = 0.0;
            for (double& value : values)
            {
                const double y = (alpha * (value - x2) + 2.0 * std::cos(w) * y1 - (1.0 - alpha) * y2) / (1.0 + alpha);
                x2 = x1;
                x1 = value;
                y2 = y1;
                y1 = y;
                value = y;
            }
        }
        std::vector<float> filtered(values.size());
        std::ranges::transform(values, filtered.begin(), [](double value) { return static_cast<float>(value); });
        return filtered;
    }
}
