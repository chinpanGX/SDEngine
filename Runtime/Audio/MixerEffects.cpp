#include "pch.h"
#include "Audio/MixerEffects.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

#include "Audio/DelayLine.h"
#include "Audio/LinearRamp.h"
#include "Audio/ReverbEffect.h"

namespace SDEngine::Audio
{
    namespace
    {
        constexpr float MIN_CUTOFF = 10.0f;
        constexpr float MAX_CUTOFF = 22000.0f;
        constexpr float MIN_RESONANCE = 1.0f;
        constexpr float MAX_RESONANCE = 10.0f;
        constexpr float MIN_DELAY_MS = 1.0f;
        constexpr float MAX_DELAY_MS = 5000.0f;
        constexpr uint32_t MAX_DELAY_FRAMES = OUTPUT_SAMPLE_RATE * 5;
        // 係数を計算し直す間隔。tan の計算を、フレームごとにしないため。
        constexpr uint32_t COEFFICIENT_INTERVAL_FRAMES = 16;
        constexpr uint32_t MAX_FILTER_STAGES = 2;
        // 平らな応答（Butterworth）になる Q。4 次は 1 ÷ (2 cos(π ÷ 8)) と 1 ÷ (2 cos(3π ÷ 8))、2 次は 1 ÷ √2。
        constexpr std::array<double, MAX_FILTER_STAGES> LOW_PASS_Q{0.5411961001461970, 1.3065629648763766};
        constexpr std::array<double, MAX_FILTER_STAGES> HIGH_PASS_Q{std::numbers::sqrt2 / 2.0, 0.0};

        [[nodiscard]] float GetParameter(std::span<const float> parameters, size_t index) noexcept
        {
            return index < parameters.size() ? parameters[index] : 0.0f;
        }

        // 台形積分の状態変数フィルタ 1 段。状態は電圧に当たる値なので、係数が急に変わっても波形が飛びにくい。
        // 直接形の 2 次のフィルタは、状態の意味が係数で変わって飛ぶので、使わない。
        struct FilterStage
        {
            std::array<double, OUTPUT_CHANNEL_COUNT> ic1{};
            std::array<double, OUTPUT_CHANNEL_COUNT> ic2{};
            double k = 0.0;
            double a1 = 0.0;
            double a2 = 0.0;
            double a3 = 0.0;

            void SetCoefficients(double cutoff, double q) noexcept
            {
                const double g = std::tan(std::numbers::pi * cutoff / OUTPUT_SAMPLE_RATE);
                this->k = 1.0 / q;
                this->a1 = 1.0 / (1.0 + g * (g + this->k));
                this->a2 = g * this->a1;
                this->a3 = g * this->a2;
            }

            [[nodiscard]] double Tick(double input, uint32_t channel, bool is_high_pass) noexcept
            {
                const double v3 = input - this->ic2[channel];
                const double v1 = this->a1 * this->ic1[channel] + this->a2 * v3;
                const double v2 = this->ic2[channel] + this->a2 * this->ic1[channel] + this->a3 * v3;
                this->ic1[channel] = 2.0 * v1 - this->ic1[channel];
                this->ic2[channel] = 2.0 * v2 - this->ic2[channel];
                return is_high_pass ? input - this->k * v1 - v2 : v2;
            }
        };

        // Low Pass は 2 段（4 次）、High Pass は 1 段（2 次）。
        class FilterEffect final : public IMixerEffect
        {
          public:
            explicit FilterEffect(bool is_high_pass) noexcept
                : is_high_pass(is_high_pass), stage_count(is_high_pass ? 1 : 2)
            {
            }

            void Process(std::span<float> interleaved, std::span<const float> parameters) noexcept override
            {
                const float new_cutoff = std::clamp(
                    GetParameter(parameters, static_cast<size_t>(FilterParameter::Cutoff)), MIN_CUTOFF, MAX_CUTOFF);
                const float new_resonance =
                    std::clamp(GetParameter(parameters, static_cast<size_t>(FilterParameter::Resonance)), MIN_RESONANCE,
                               MAX_RESONANCE);
                if (this->is_fresh)
                {
                    this->cutoff.Snap(new_cutoff);
                    this->resonance.Snap(new_resonance);
                    this->needs_coefficients = true;
                    this->is_fresh = false;
                }
                else
                {
                    this->cutoff.SetTarget(new_cutoff);
                    this->resonance.SetTarget(new_resonance);
                }

                const size_t frame_count = interleaved.size() / OUTPUT_CHANNEL_COUNT;
                for (size_t frame = 0; frame < frame_count; ++frame)
                {
                    if (frame % COEFFICIENT_INTERVAL_FRAMES == 0)
                    {
                        const bool is_moving = this->cutoff.frames_left != 0 || this->resonance.frames_left != 0;
                        if (is_moving || this->needs_coefficients)
                        {
                            this->UpdateCoefficients();
                            // 動き終えた次の回に、目標の値でもう 1 回計算する。
                            this->needs_coefficients = is_moving;
                        }
                    }
                    (void)this->cutoff.Next();
                    (void)this->resonance.Next();
                    for (uint32_t channel = 0; channel < OUTPUT_CHANNEL_COUNT; ++channel)
                    {
                        double value = interleaved[frame * OUTPUT_CHANNEL_COUNT + channel];
                        for (uint32_t stage = 0; stage < this->stage_count; ++stage)
                        {
                            value = this->stages[stage].Tick(value, channel, this->is_high_pass);
                        }
                        interleaved[frame * OUTPUT_CHANNEL_COUNT + channel] = static_cast<float>(value);
                    }
                }
            }

            [[nodiscard]] bool IsSilent() const noexcept override
            {
                for (uint32_t stage = 0; stage < this->stage_count; ++stage)
                {
                    for (uint32_t channel = 0; channel < OUTPUT_CHANNEL_COUNT; ++channel)
                    {
                        if (std::abs(this->stages[stage].ic1[channel]) >= SILENCE_LEVEL ||
                            std::abs(this->stages[stage].ic2[channel]) >= SILENCE_LEVEL)
                        {
                            return false;
                        }
                    }
                }
                return true;
            }

            void Reset() noexcept override
            {
                for (FilterStage& stage : this->stages)
                {
                    stage.ic1 = {};
                    stage.ic2 = {};
                }
                this->is_fresh = true;
            }

          private:
            void UpdateCoefficients() noexcept
            {
                const std::array<double, MAX_FILTER_STAGES>& q = this->is_high_pass ? HIGH_PASS_Q : LOW_PASS_Q;
                for (uint32_t stage = 0; stage < this->stage_count; ++stage)
                {
                    this->stages[stage].SetCoefficients(this->cutoff.value, q[stage] * this->resonance.value);
                }
            }

            bool is_high_pass;
            uint32_t stage_count;
            std::array<FilterStage, MAX_FILTER_STAGES> stages{};
            LinearRamp cutoff;
            LinearRamp resonance;
            // 次の Process で、すぐに渡された値にする。
            bool is_fresh = true;
            bool needs_coefficients = true;
        };

        class EchoEffect final : public IMixerEffect
        {
          public:
            EchoEffect() : line(MAX_DELAY_FRAMES + 1, OUTPUT_CHANNEL_COUNT)
            {
            }

            void Process(std::span<float> interleaved, std::span<const float> parameters) noexcept override
            {
                const float delay_ms = std::clamp(GetParameter(parameters, static_cast<size_t>(EchoParameter::Delay)),
                                                  MIN_DELAY_MS, MAX_DELAY_MS);
                const uint32_t delay_frames =
                    static_cast<uint32_t>(std::lround(static_cast<double>(delay_ms) * OUTPUT_SAMPLE_RATE / 1000.0));
                const float new_decay =
                    std::clamp(GetParameter(parameters, static_cast<size_t>(EchoParameter::Decay)), 0.0f, 1.0f);
                const float new_dry =
                    std::clamp(GetParameter(parameters, static_cast<size_t>(EchoParameter::DryMix)), 0.0f, 1.0f);
                const float new_wet =
                    std::clamp(GetParameter(parameters, static_cast<size_t>(EchoParameter::WetMix)), 0.0f, 1.0f);
                if (this->is_fresh)
                {
                    this->delay.Snap(delay_frames);
                    this->decay.Snap(new_decay);
                    this->dry.Snap(new_dry);
                    this->wet.Snap(new_wet);
                    this->is_fresh = false;
                }
                else
                {
                    this->delay.SetTarget(delay_frames);
                    this->decay.SetTarget(new_decay);
                    this->dry.SetTarget(new_dry);
                    this->wet.SetTarget(new_wet);
                }

                const size_t frame_count = interleaved.size() / OUTPUT_CHANNEL_COUNT;
                for (size_t frame = 0; frame < frame_count; ++frame)
                {
                    float delayed_left = 0.0f;
                    float delayed_right = 0.0f;
                    this->delay.Read(this->line, delayed_left, delayed_right);
                    const float decay_gain = this->decay.Next();
                    const float dry_gain = this->dry.Next();
                    const float wet_gain = this->wet.Next();
                    float& left = interleaved[frame * 2];
                    float& right = interleaved[frame * 2 + 1];
                    const float written_left = left + decay_gain * delayed_left;
                    const float written_right = right + decay_gain * delayed_right;
                    this->line.Write(written_left, written_right);
                    if (std::abs(written_left) >= SILENCE_LEVEL || std::abs(written_right) >= SILENCE_LEVEL)
                    {
                        this->quiet_frames = 0;
                    }
                    else if (this->quiet_frames < UINT32_MAX)
                    {
                        ++this->quiet_frames;
                    }
                    left = dry_gain * left + wet_gain * delayed_left;
                    right = dry_gain * right + wet_gain * delayed_right;
                }
            }

            [[nodiscard]] bool IsSilent() const noexcept override
            {
                // 読む位置より新しい所に音が無ければ、この先は何も出ない。
                return !this->delay.IsMoving() && this->quiet_frames >= this->delay.GetLongestDelay();
            }

            void Reset() noexcept override
            {
                this->line.Reset();
                this->quiet_frames = UINT32_MAX;
                this->is_fresh = true;
            }

          private:
            DelayLine line;
            SmoothDelay delay;
            LinearRamp decay;
            LinearRamp dry;
            LinearRamp wet;
            // 聞こえない値だけを、続けて書いたフレームの数。
            uint32_t quiet_frames = UINT32_MAX;
            // 次の Process で、すぐに渡された値にする。
            bool is_fresh = true;
        };
    }

    std::unique_ptr<IMixerEffect> CreateMixerEffect(MixerEffectType type)
    {
        switch (type)
        {
        case MixerEffectType::LowPass:
            return std::make_unique<FilterEffect>(false);
        case MixerEffectType::HighPass:
            return std::make_unique<FilterEffect>(true);
        case MixerEffectType::Echo:
            return std::make_unique<EchoEffect>();
        case MixerEffectType::Reverb:
            return std::make_unique<ReverbEffect>();
        }
        return nullptr;
    }
}
