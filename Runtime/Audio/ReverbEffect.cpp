#include "pch.h"
#include "Audio/ReverbEffect.h"

#include <numbers>

namespace SDEngine::Audio
{
    namespace
    {
        // 前置きの入れ物の長さ。Reflect Delay と Reverb Delay の上限の和（0.4 秒）より長い。
        constexpr uint32_t PREDELAY_FRAMES = 32768;
        constexpr uint32_t LINE_FRAMES = 4096;
        // Density が 100 のときの線の長さ。互いに素に近い値にして、響きの山が重ならないようにする。
        constexpr std::array<double, 8> LINE_LENGTHS{1153.0, 1447.0, 1801.0, 2129.0, 2539.0, 2903.0, 3307.0, 3701.0};
        constexpr float EARLY_GAIN = 0.6f;
        constexpr double MAX_DIFFUSION_GAIN = 0.7;
        // 係数を計算し直す間隔。pow と tan の計算を、フレームごとにしないため。
        constexpr uint32_t COEFFICIENT_INTERVAL_FRAMES = 16;
        constexpr uint32_t COEFFICIENT_STEP_COUNT = GAIN_RAMP_FRAMES / COEFFICIENT_INTERVAL_FRAMES;
        // 中の音が消えたとみなすまでの長さ。いちばん長い道（前置きと、線と allpass の合計）より長い。
        constexpr uint32_t SILENT_FRAMES = OUTPUT_SAMPLE_RATE;
        // 棚の倍率の下の限り（-100 dB）。係数の計算で、倍率の平方根で割るため。
        constexpr double MIN_SHELF_GAIN = 1.0e-5;
        constexpr float MIN_MILLIBEL = -10000.0f;

        // ReverbEffect::slow_values の添字。
        constexpr size_t ROOM_HIGH = 0;
        constexpr size_t ROOM_LOW = 1;
        constexpr size_t HIGH_REFERENCE = 2;
        constexpr size_t LOW_REFERENCE = 3;
        constexpr size_t HIGH_RATIO = 4;
        constexpr size_t DIFFUSION = 5;
        constexpr size_t DENSITY = 6;
        // Decay Time の逆数で持つ。Decay Time のまま直線に変えると、短い値から上げる初めに、倍率が大きく飛ぶ。
        constexpr size_t INVERSE_DECAY = 7;

        [[nodiscard]] float GetClamped(std::span<const float> parameters, ReverbParameter parameter, float low,
                                       float high) noexcept
        {
            const size_t index = static_cast<size_t>(parameter);
            return std::clamp(index < parameters.size() ? parameters[index] : 0.0f, low, high);
        }

        // mB（100 分の 1 dB）を倍率にする。下の端は、無音にする。
        [[nodiscard]] double ToGain(double millibels) noexcept
        {
            return millibels <= MIN_MILLIBEL ? 0.0 : std::pow(10.0, millibels / 2000.0);
        }

        [[nodiscard]] double GetDensityScale(double density) noexcept
        {
            return 0.5 + 0.5 * density / 100.0;
        }

        [[nodiscard]] uint32_t ToFrames(double seconds) noexcept
        {
            return static_cast<uint32_t>(std::lround(seconds * OUTPUT_SAMPLE_RATE));
        }
    }

    void ShelfFilter::SetHighShelf(double gain, double frequency) noexcept
    {
        const double s = std::sqrt(gain);
        const double k = std::tan(std::numbers::pi * frequency / OUTPUT_SAMPLE_RATE);
        const double a0 = 1.0 / s + k;
        this->b0 = (s + k) / a0;
        this->b1 = (k - s) / a0;
        this->a1 = (k - 1.0 / s) / a0;
    }

    void ShelfFilter::SetLowShelf(double gain, double frequency) noexcept
    {
        const double s = std::sqrt(gain);
        const double k = std::tan(std::numbers::pi * frequency / OUTPUT_SAMPLE_RATE);
        const double a0 = 1.0 + k / s;
        this->b0 = (1.0 + k * s) / a0;
        this->b1 = (k * s - 1.0) / a0;
        this->a1 = (k / s - 1.0) / a0;
    }

    // allpass の長さは、互いに素にして、左右で変える。左右の反射が同じ時刻に重ならないようにするため。
    ReverbEffect::ReverbEffect()
        : predelay(PREDELAY_FRAMES, 1), early_left{AllpassDelay(331), AllpassDelay(479), AllpassDelay(739)},
          early_right{AllpassDelay(353), AllpassDelay(509), AllpassDelay(701)},
          diffusers{AllpassDelay(149), AllpassDelay(263), AllpassDelay(389), AllpassDelay(557)},
          lines{DelayLine(LINE_FRAMES, 1), DelayLine(LINE_FRAMES, 1), DelayLine(LINE_FRAMES, 1),
                DelayLine(LINE_FRAMES, 1), DelayLine(LINE_FRAMES, 1), DelayLine(LINE_FRAMES, 1),
                DelayLine(LINE_FRAMES, 1), DelayLine(LINE_FRAMES, 1)}
    {
    }

    void ReverbEffect::Process(std::span<float> interleaved, std::span<const float> parameters) noexcept
    {
        const float new_dry =
            static_cast<float>(ToGain(GetClamped(parameters, ReverbParameter::DryLevel, MIN_MILLIBEL, 0.0f)));
        const float new_room =
            static_cast<float>(ToGain(GetClamped(parameters, ReverbParameter::Room, MIN_MILLIBEL, 0.0f)));
        const float new_reflections =
            static_cast<float>(ToGain(GetClamped(parameters, ReverbParameter::Reflections, MIN_MILLIBEL, 1000.0f)));
        const float new_reverb =
            static_cast<float>(ToGain(GetClamped(parameters, ReverbParameter::Reverb, MIN_MILLIBEL, 2000.0f)));
        std::array<double, SLOW_VALUE_COUNT> targets{};
        targets[ROOM_HIGH] = GetClamped(parameters, ReverbParameter::RoomHighFrequency, MIN_MILLIBEL, 0.0f);
        targets[ROOM_LOW] = GetClamped(parameters, ReverbParameter::RoomLowFrequency, MIN_MILLIBEL, 0.0f);
        targets[HIGH_REFERENCE] = GetClamped(parameters, ReverbParameter::HighFrequencyReference, 20.0f, 20000.0f);
        targets[LOW_REFERENCE] = GetClamped(parameters, ReverbParameter::LowFrequencyReference, 20.0f, 1000.0f);
        targets[HIGH_RATIO] = GetClamped(parameters, ReverbParameter::DecayHighFrequencyRatio, 0.1f, 2.0f);
        targets[DIFFUSION] = GetClamped(parameters, ReverbParameter::Diffusion, 0.0f, 100.0f);
        targets[DENSITY] = GetClamped(parameters, ReverbParameter::Density, 0.0f, 100.0f);
        targets[INVERSE_DECAY] = 1.0 / GetClamped(parameters, ReverbParameter::DecayTime, 0.1f, 20.0f);

        std::array<uint32_t, LINE_COUNT> line_lengths{};
        for (uint32_t line = 0; line < LINE_COUNT; ++line)
        {
            line_lengths[line] =
                static_cast<uint32_t>(std::lround(LINE_LENGTHS[line] * GetDensityScale(targets[DENSITY])));
        }
        const uint32_t reflect_frames = ToFrames(GetClamped(parameters, ReverbParameter::ReflectDelay, 0.0f, 0.3f));
        const uint32_t reverb_frames = ToFrames(GetClamped(parameters, ReverbParameter::ReverbDelay, 0.0f, 0.1f));
        // 後の響きは、いちばん短い線を 1 回通ってから出る。その分を引いて、初めの時刻を合わせる。
        const uint32_t late_frames =
            reflect_frames + reverb_frames - std::min(reflect_frames + reverb_frames, line_lengths[0]);

        if (this->is_fresh)
        {
            this->dry.Snap(new_dry);
            this->room.Snap(new_room);
        }
        else
        {
            this->dry.SetTarget(new_dry);
            this->room.SetTarget(new_room);
        }
        // 入る音が無く、中にも残っていなければ、元の音だけを出す。このあいだは、値をすぐに変えてよい。
        const bool is_idle =
            this->room.frames_left == 0 && this->room.value == 0.0f && this->quiet_frames >= SILENT_FRAMES;
        if (this->is_fresh || is_idle)
        {
            bool is_changed = this->is_fresh;
            for (size_t value = 0; value < SLOW_VALUE_COUNT; ++value)
            {
                is_changed = is_changed || this->slow_values[value].target != targets[value];
                this->slow_values[value] = {.value = targets[value], .target = targets[value]};
            }
            this->is_slow_moving = false;
            this->coefficient_countdown = 0;
            this->reflections.Snap(new_reflections);
            this->reverb.Snap(new_reverb);
            // 読む位置は、書いた直後の値が 1。
            this->early_tap.Snap(reflect_frames + 1);
            this->late_tap.Snap(late_frames + 1);
            for (uint32_t line = 0; line < LINE_COUNT; ++line)
            {
                this->line_taps[line].Snap(line_lengths[line]);
            }
            if (is_changed)
            {
                this->UpdateCoefficients();
            }
            this->is_fresh = false;
        }
        else
        {
            for (size_t value = 0; value < SLOW_VALUE_COUNT; ++value)
            {
                SteppedRamp& ramp = this->slow_values[value];
                if (ramp.target != targets[value])
                {
                    ramp.target = targets[value];
                    ramp.step = (ramp.target - ramp.value) / COEFFICIENT_STEP_COUNT;
                    ramp.steps_left = COEFFICIENT_STEP_COUNT;
                    this->is_slow_moving = true;
                }
            }
            this->reflections.SetTarget(new_reflections);
            this->reverb.SetTarget(new_reverb);
            this->early_tap.SetTarget(reflect_frames + 1);
            this->late_tap.SetTarget(late_frames + 1);
            for (uint32_t line = 0; line < LINE_COUNT; ++line)
            {
                this->line_taps[line].SetTarget(line_lengths[line]);
            }
        }

        const size_t frame_count = interleaved.size() / OUTPUT_CHANNEL_COUNT;
        if (is_idle)
        {
            if (!this->is_cleared)
            {
                this->ClearState();
            }
            for (size_t frame = 0; frame < frame_count; ++frame)
            {
                const float dry_gain = this->dry.Next();
                interleaved[frame * 2] *= dry_gain;
                interleaved[frame * 2 + 1] *= dry_gain;
            }
            return;
        }
        this->is_cleared = false;

        for (size_t frame = 0; frame < frame_count; ++frame)
        {
            if (this->is_slow_moving && this->coefficient_countdown == 0)
            {
                this->is_slow_moving = false;
                for (SteppedRamp& ramp : this->slow_values)
                {
                    if (ramp.steps_left != 0)
                    {
                        --ramp.steps_left;
                        // 足し算の誤差を残さないよう、最後は目標の値そのものにする。
                        ramp.value = ramp.steps_left == 0 ? ramp.target : ramp.value + ramp.step;
                        this->is_slow_moving = this->is_slow_moving || ramp.steps_left != 0;
                    }
                }
                this->UpdateCoefficients();
                this->coefficient_countdown = COEFFICIENT_INTERVAL_FRAMES;
            }
            if (this->coefficient_countdown != 0)
            {
                --this->coefficient_countdown;
            }

            float& left = interleaved[frame * 2];
            float& right = interleaved[frame * 2 + 1];
            // 左右を足しても大きさが変わらないよう、√2 で割る。Room は、響きに入る音に掛ける。
            // 出る側に掛けると、Room を下げたときに、残った響きまで消えるため。
            double input = (static_cast<double>(left) + right) * (std::numbers::sqrt2 / 2.0) * this->room.Next();
            input = this->low_shelf.Tick(this->high_shelf.Tick(input));
            const float fed = static_cast<float>(input);
            float peak = std::abs(fed);
            this->predelay.Write(fed);

            float early_left_value = this->early_tap.Read(this->predelay);
            float early_right_value = early_left_value;
            for (uint32_t stage = 0; stage < EARLY_STAGE_COUNT; ++stage)
            {
                early_left_value = this->early_left[stage].Tick(early_left_value, EARLY_GAIN, peak);
                early_right_value = this->early_right[stage].Tick(early_right_value, EARLY_GAIN, peak);
            }

            float diffused = this->late_tap.Read(this->predelay);
            for (AllpassDelay& diffuser : this->diffusers)
            {
                diffused = diffuser.Tick(diffused, this->diffusion_gain, peak);
            }

            std::array<double, LINE_COUNT> fed_back{};
            double sum = 0.0;
            double late_left = 0.0;
            double late_right = 0.0;
            for (uint32_t line = 0; line < LINE_COUNT; ++line)
            {
                const double read = this->line_taps[line].Read(this->lines[line]);
                const double filtered = read + this->damping[line] * (this->line_states[line] - read);
                this->line_states[line] = filtered;
                fed_back[line] = this->line_gains[line] * filtered;
                sum += fed_back[line];
                // 左右で、互いに直交する符号の並びを掛ける。左右の響きを、別の波形にするため。
                late_left += (line & 1) != 0 ? -filtered : filtered;
                late_right += (line & 2) != 0 ? -filtered : filtered;
            }
            // 線の出力を混ぜて戻す行列は、単位行列から、全部の平均の 2 倍を引いたもの。エネルギーを変えない。
            const double mixed = 0.25 * sum - diffused * this->input_gain;
            for (uint32_t line = 0; line < LINE_COUNT; ++line)
            {
                const float written = static_cast<float>(fed_back[line] - mixed);
                this->lines[line].Write(written);
                peak = std::max(peak, std::abs(written));
            }

            if (peak >= SILENCE_LEVEL)
            {
                this->quiet_frames = 0;
            }
            else if (this->quiet_frames < UINT32_MAX)
            {
                ++this->quiet_frames;
            }

            const float dry_gain = this->dry.Next();
            const float reflections_gain = this->reflections.Next();
            const float reverb_gain = this->reverb.Next();
            left = dry_gain * left + reflections_gain * early_left_value + reverb_gain * static_cast<float>(late_left);
            right =
                dry_gain * right + reflections_gain * early_right_value + reverb_gain * static_cast<float>(late_right);
        }
    }

    bool ReverbEffect::IsSilent() const noexcept
    {
        return this->quiet_frames >= SILENT_FRAMES;
    }

    void ReverbEffect::Reset() noexcept
    {
        this->ClearState();
        this->quiet_frames = UINT32_MAX;
        this->is_fresh = true;
    }

    void ReverbEffect::UpdateCoefficients() noexcept
    {
        this->high_shelf.SetHighShelf(std::max(ToGain(this->slow_values[ROOM_HIGH].value), MIN_SHELF_GAIN),
                                      this->slow_values[HIGH_REFERENCE].value);
        this->low_shelf.SetLowShelf(std::max(ToGain(this->slow_values[ROOM_LOW].value), MIN_SHELF_GAIN),
                                    this->slow_values[LOW_REFERENCE].value);
        this->diffusion_gain = static_cast<float>(MAX_DIFFUSION_GAIN * this->slow_values[DIFFUSION].value / 100.0);

        const double decay_time = 1.0 / this->slow_values[INVERSE_DECAY].value;
        // 比が 1 より大きくても、高い音を長くはしない。1 極のフィルタでは、高い音だけを増やせないため。
        const double high_decay_time = decay_time * std::min(this->slow_values[HIGH_RATIO].value, 1.0);
        const double cosine =
            std::cos(2.0 * std::numbers::pi * this->slow_values[HIGH_REFERENCE].value / OUTPUT_SAMPLE_RATE);
        const double density_scale = GetDensityScale(this->slow_values[DENSITY].value);
        double gain_sum = 0.0;
        for (uint32_t line = 0; line < LINE_COUNT; ++line)
        {
            // 1 周で減る量を線の長さに比例させると、どの線も、同じ時間で 60 dB 減る。
            const double length = LINE_LENGTHS[line] * density_scale;
            const double gain = std::pow(10.0, -3.0 * length / (OUTPUT_SAMPLE_RATE * decay_time));
            const double high_gain = std::pow(10.0, -3.0 * length / (OUTPUT_SAMPLE_RATE * high_decay_time));
            // 基準の周波数で、大きさが ratio 倍になる 1 極のフィルタの係数。
            const double ratio = high_gain / gain;
            const double a = 1.0 - ratio * ratio;
            const double b = 1.0 - ratio * ratio * cosine;
            const double pole = a < 1.0e-6 ? 0.0 : (b - std::sqrt(std::max(b * b - a * a, 0.0))) / a;
            // 係数が 1 に近いと、入った音が通らず、残った音も減らない。フィルタの遅れを、線の長さの 10 分の 1
            // までにする。
            this->damping[line] = std::min(pole, length / (length + 10.0));
            this->line_gains[line] = gain;
            gain_sum += gain;
        }
        // Decay Time が長いほど響きが積み上がるので、入れる音を小さくして、響きの大きさをそろえる。
        // 出る側でそろえると、響きの途中で Decay Time を短くしたときに、残った音が大きくなる。
        const double mean_gain = gain_sum / LINE_COUNT;
        this->input_gain = std::sqrt((1.0 - mean_gain * mean_gain) / LINE_COUNT);
    }

    void ReverbEffect::ClearState() noexcept
    {
        this->high_shelf.Reset();
        this->low_shelf.Reset();
        this->predelay.Reset();
        for (uint32_t stage = 0; stage < EARLY_STAGE_COUNT; ++stage)
        {
            this->early_left[stage].Reset();
            this->early_right[stage].Reset();
        }
        for (AllpassDelay& diffuser : this->diffusers)
        {
            diffuser.Reset();
        }
        for (DelayLine& line : this->lines)
        {
            line.Reset();
        }
        this->line_states.fill(0.0);
        this->is_cleared = true;
    }
}
