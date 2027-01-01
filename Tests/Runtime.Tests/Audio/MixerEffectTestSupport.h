#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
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
}
