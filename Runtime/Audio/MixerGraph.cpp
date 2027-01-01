#include "pch.h"
#include "Audio/MixerGraph.h"

#include <bit>

namespace SDEngine::Audio
{
    namespace
    {
        constexpr size_t INPUT_SAMPLES = static_cast<size_t>(MIX_SEGMENT_FRAMES) * OUTPUT_CHANNEL_COUNT;
        constexpr uint32_t PEAK_ID_SHIFT = 32;

        [[nodiscard]] uint64_t PackPeak(uint32_t group_id, float peak) noexcept
        {
            return (static_cast<uint64_t>(group_id) << PEAK_ID_SHIFT) | std::bit_cast<uint32_t>(peak);
        }

        [[nodiscard]] uint32_t UnpackPeakId(uint64_t packed) noexcept
        {
            return static_cast<uint32_t>(packed >> PEAK_ID_SHIFT);
        }

        [[nodiscard]] float UnpackPeak(uint64_t packed) noexcept
        {
            return std::bit_cast<float>(static_cast<uint32_t>(packed));
        }
    }

    MixerGraph::MixerGraph() : inputs(std::make_unique<float[]>(INPUT_SAMPLES * MAX_MIXER_GROUPS))
    {
    }

    void MixerGraph::BeginSegment(std::span<const MixerGroupDesc> new_groups, uint32_t new_frame_count,
                                  std::span<const MixerEffectDesc> new_effects,
                                  std::span<MixerEffectRunner* const> new_runners, bool is_effects_paused) noexcept
    {
        const uint32_t previous_count = this->group_count;
        std::copy_n(this->groups.begin(), previous_count, this->previous_groups.begin());
        this->group_count = static_cast<uint32_t>(std::min<size_t>(new_groups.size(), MAX_MIXER_GROUPS));
        this->frame_count = std::min(new_frame_count, MIX_SEGMENT_FRAMES);
        for (uint32_t index = 0; index < this->group_count; ++index)
        {
            const MixerGroupDesc& desc = new_groups[index];
            const float voice_gain = desc.passes_voices ? 1.0f : 0.0f;
            GroupRuntime& group = this->groups[index];
            const auto previous =
                std::find_if(this->previous_groups.begin(), this->previous_groups.begin() + previous_count,
                             [&desc](const GroupRuntime& other) { return other.id == desc.id; });
            if (previous != this->previous_groups.begin() + previous_count)
            {
                group = *previous;
                group.is_new = false;
                group.gain.SetTarget(desc.gain);
                group.voice_gain.SetTarget(voice_gain);
            }
            else
            {
                // 初めて見たグループは、前の値が無い。0 から上げると、鳴っている音が途切れる。
                group = GroupRuntime{.id = desc.id, .is_new = true};
                group.gain.Snap(desc.gain);
                group.voice_gain.Snap(voice_gain);
            }
            // 子より後ろの親は、呼ぶ側が断っている。ここでは、配列の外と輪を読まないことだけを守る。
            group.parent = desc.parent >= 0 && desc.parent < static_cast<int32_t>(index) ? desc.parent : -1;
            group.first_effect = 0;
            group.effect_count = 0;
            std::fill_n(this->GetInput(index), static_cast<size_t>(this->frame_count) * OUTPUT_CHANNEL_COUNT, 0.0f);
        }

        const size_t effect_count = std::min({new_effects.size(), new_runners.size(), size_t{MAX_MIXER_EFFECTS}});
        this->effects = new_effects.first(effect_count);
        this->runners = new_runners.first(effect_count);
        for (uint32_t index = 0; index < effect_count; ++index)
        {
            // 並びの乱れは、呼ぶ側が断っている。ここでは、配列の外を読まないことだけを守る。
            const uint32_t group_index = this->effects[index].group;
            if (group_index >= this->group_count || this->runners[index] == nullptr)
            {
                continue;
            }
            GroupRuntime& group = this->groups[group_index];
            if (group.effect_count == 0)
            {
                group.first_effect = index;
            }
            group.effect_count = index - group.first_effect + 1;
        }
        const float effect_gain = is_effects_paused ? 0.0f : 1.0f;
        for (uint32_t index = 0; index < this->group_count; ++index)
        {
            GroupRuntime& group = this->groups[index];
            if (group.effect_count == 0)
            {
                group.has_effect_gain = false;
            }
            else if (group.has_effect_gain)
            {
                group.effect_gain.SetTarget(effect_gain);
            }
            else
            {
                group.effect_gain.Snap(effect_gain);
                group.has_effect_gain = true;
            }
        }
    }

    void MixerGraph::RunEffects(const GroupRuntime& group, std::span<float> samples, bool applies_after_gain) noexcept
    {
        for (uint32_t index = group.first_effect; index < group.first_effect + group.effect_count; ++index)
        {
            const MixerEffectDesc& effect = this->effects[index];
            if (effect.applies_after_gain == applies_after_gain && this->runners[index] != nullptr)
            {
                this->runners[index]->Process(samples, effect, group.is_new);
            }
        }
    }

    void MixerGraph::ProcessEffects(GroupRuntime& group, float* input, uint32_t frames) noexcept
    {
        // 止めるときは、倍率が 0 に着いたフレームで加工を切る。残りの音を、止めているあいだ進めないため。
        const uint32_t active_frames =
            group.effect_gain.target == 0.0f ? std::min(frames, group.effect_gain.frames_left) : frames;
        const std::span<float> samples(input, static_cast<size_t>(active_frames) * OUTPUT_CHANNEL_COUNT);
        if (active_frames != 0)
        {
            this->RunEffects(group, samples, false);
            // 倍率が 0 でも、あとの加工は動かす。残りの時間を進めるため。
            if (group.gain.frames_left == 0)
            {
                const float gain = group.gain.value;
                for (float& value : samples)
                {
                    value *= gain;
                }
            }
            else
            {
                for (uint32_t frame = 0; frame < active_frames; ++frame)
                {
                    const float gain = group.gain.Next();
                    input[frame * 2] *= gain;
                    input[frame * 2 + 1] *= gain;
                }
            }
            this->RunEffects(group, samples, true);
            if (group.effect_gain.frames_left != 0)
            {
                for (uint32_t frame = 0; frame < active_frames; ++frame)
                {
                    const float gain = group.effect_gain.Next();
                    input[frame * 2] *= gain;
                    input[frame * 2 + 1] *= gain;
                }
            }
        }
        std::fill(input + samples.size(), input + static_cast<size_t>(frames) * OUTPUT_CHANNEL_COUNT, 0.0f);
    }

    float* MixerGraph::FindInput(uint32_t group_id) noexcept
    {
        if (group_id == 0)
        {
            return nullptr;
        }
        for (uint32_t index = 0; index < this->group_count; ++index)
        {
            if (this->groups[index].id == group_id)
            {
                return this->GetInput(index);
            }
        }
        return nullptr;
    }

    void MixerGraph::MixInto(std::span<float> output) noexcept
    {
        const uint32_t frames =
            static_cast<uint32_t>(std::min<size_t>(this->frame_count, output.size() / OUTPUT_CHANNEL_COUNT));
        const size_t sample_count = static_cast<size_t>(frames) * OUTPUT_CHANNEL_COUNT;

        // 声を通すかは、子の音が入る前に掛ける。子の音には効かせないため。
        for (uint32_t index = 0; index < this->group_count; ++index)
        {
            LinearRamp& voice_gain = this->groups[index].voice_gain;
            float* const input = this->GetInput(index);
            if (voice_gain.frames_left == 0)
            {
                if (voice_gain.value == 0.0f)
                {
                    std::fill_n(input, sample_count, 0.0f);
                }
                continue;
            }
            for (uint32_t frame = 0; frame < frames; ++frame)
            {
                const float gain = voice_gain.Next();
                input[frame * 2] *= gain;
                input[frame * 2 + 1] *= gain;
            }
        }

        // 親は、いつも子より前にある。後ろから回せば、親を出す前に、子の音が全部入っている。
        for (uint32_t index = this->group_count; index-- > 0;)
        {
            GroupRuntime& group = this->groups[index];
            float* const input = this->GetInput(index);
            float* const destination =
                group.parent >= 0 ? this->GetInput(static_cast<uint32_t>(group.parent)) : output.data();
            float peak = 0.0f;
            if (group.effect_count != 0)
            {
                this->ProcessEffects(group, input, frames);
                for (size_t sample = 0; sample < sample_count; ++sample)
                {
                    destination[sample] += input[sample];
                    peak = std::max(peak, std::abs(input[sample]));
                }
                this->RaisePeak(index, group.id, peak);
                continue;
            }
            if (group.gain.frames_left == 0)
            {
                const float gain = group.gain.value;
                if (gain != 0.0f)
                {
                    for (size_t sample = 0; sample < sample_count; ++sample)
                    {
                        const float value = input[sample] * gain;
                        destination[sample] += value;
                        peak = std::max(peak, std::abs(value));
                    }
                }
            }
            else
            {
                for (uint32_t frame = 0; frame < frames; ++frame)
                {
                    const float gain = group.gain.Next();
                    const float left = input[frame * 2] * gain;
                    const float right = input[frame * 2 + 1] * gain;
                    destination[frame * 2] += left;
                    destination[frame * 2 + 1] += right;
                    peak = std::max({peak, std::abs(left), std::abs(right)});
                }
            }
            // 無音でも呼ぶ。添字に別の番号が残っていると、消えたグループの値が読まれるため。
            this->RaisePeak(index, group.id, peak);
        }
        // 並びが短くなったら、使わなくなった添字の値を捨てる。
        for (uint32_t index = this->group_count; index < this->peak_count; ++index)
        {
            this->peaks[index].store(0, std::memory_order_relaxed);
        }
        this->peak_count = this->group_count;
    }

    float MixerGraph::TakePeak(uint32_t group_id) noexcept
    {
        if (group_id == 0)
        {
            return 0.0f;
        }
        float peak = 0.0f;
        for (std::atomic<uint64_t>& slot : this->peaks)
        {
            uint64_t packed = slot.load(std::memory_order_relaxed);
            // 音のスレッドが先に書き換えたら、読み直す。番号が替わっていれば、この添字は見ない。
            while (UnpackPeakId(packed) == group_id)
            {
                if (slot.compare_exchange_weak(packed, PackPeak(group_id, 0.0f), std::memory_order_relaxed))
                {
                    peak = std::max(peak, UnpackPeak(packed));
                    break;
                }
            }
        }
        return peak;
    }

    void MixerGraph::RaisePeak(uint32_t index, uint32_t group_id, float peak) noexcept
    {
        std::atomic<uint64_t>& slot = this->peaks[index];
        uint64_t packed = slot.load(std::memory_order_relaxed);
        for (;;)
        {
            const bool is_same_group = UnpackPeakId(packed) == group_id;
            const float old_peak = is_same_group ? UnpackPeak(packed) : 0.0f;
            if (is_same_group && peak <= old_peak)
            {
                return;
            }
            // 読む側が 0 に戻した直後なら外れる。読む側は 0.1 秒に 1 回なので、続けては外れない。
            if (slot.compare_exchange_weak(packed, PackPeak(group_id, std::max(peak, old_peak)),
                                           std::memory_order_relaxed))
            {
                return;
            }
        }
    }

    void MixerGraph::SnapGains(std::span<const MixerGroupDesc> new_groups, std::span<const MixerEffectDesc> new_effects,
                               std::span<MixerEffectRunner* const> new_runners, bool is_effects_paused) noexcept
    {
        this->BeginSegment(new_groups, 0, new_effects, new_runners, is_effects_paused);
        for (uint32_t index = 0; index < this->group_count; ++index)
        {
            this->groups[index].gain.Snap(new_groups[index].gain);
            this->groups[index].voice_gain.Snap(new_groups[index].passes_voices ? 1.0f : 0.0f);
            this->groups[index].effect_gain.Snap(is_effects_paused ? 0.0f : 1.0f);
        }
        for (MixerEffectRunner* const runner : this->runners)
        {
            if (runner != nullptr)
            {
                runner->Reset();
            }
        }
    }

    float* MixerGraph::GetInput(uint32_t index) noexcept
    {
        return this->inputs.get() + static_cast<size_t>(index) * INPUT_SAMPLES;
    }
}
