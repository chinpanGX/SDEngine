#include "pch.h"
#include "Audio/MixerGraph.h"

namespace SDEngine::Audio
{
    namespace
    {
        constexpr size_t INPUT_SAMPLES = static_cast<size_t>(MIX_SEGMENT_FRAMES) * OUTPUT_CHANNEL_COUNT;
    }

    void MixerGraph::Ramp::SetTarget(float new_target) noexcept
    {
        if (new_target == this->target)
        {
            return;
        }
        this->target = new_target;
        this->step = (new_target - this->value) / static_cast<float>(GAIN_RAMP_FRAMES);
        this->frames_left = GAIN_RAMP_FRAMES;
    }

    void MixerGraph::Ramp::Snap(float new_target) noexcept
    {
        this->value = new_target;
        this->target = new_target;
        this->frames_left = 0;
    }

    float MixerGraph::Ramp::Next() noexcept
    {
        const float current = this->value;
        if (this->frames_left != 0)
        {
            --this->frames_left;
            // 足し算の誤差を残さないよう、最後は目標の値そのものにする。
            this->value = this->frames_left == 0 ? this->target : this->value + this->step;
        }
        return current;
    }

    MixerGraph::MixerGraph() : inputs(std::make_unique<float[]>(INPUT_SAMPLES * MAX_MIXER_GROUPS))
    {
    }

    void MixerGraph::BeginSegment(std::span<const MixerGroupDesc> new_groups, uint32_t new_frame_count) noexcept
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
                group.gain.SetTarget(desc.gain);
                group.voice_gain.SetTarget(voice_gain);
            }
            else
            {
                // 初めて見たグループは、前の値が無い。0 から上げると、鳴っている音が途切れる。
                group = GroupRuntime{.id = desc.id};
                group.gain.Snap(desc.gain);
                group.voice_gain.Snap(voice_gain);
            }
            // 子より後ろの親は、呼ぶ側が断っている。ここでは、配列の外と輪を読まないことだけを守る。
            group.parent = desc.parent >= 0 && desc.parent < static_cast<int32_t>(index) ? desc.parent : -1;
            std::fill_n(this->GetInput(index), static_cast<size_t>(this->frame_count) * OUTPUT_CHANNEL_COUNT, 0.0f);
        }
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
            Ramp& voice_gain = this->groups[index].voice_gain;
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
            const float* const input = this->GetInput(index);
            float* const destination =
                group.parent >= 0 ? this->GetInput(static_cast<uint32_t>(group.parent)) : output.data();
            if (group.gain.frames_left == 0)
            {
                const float gain = group.gain.value;
                if (gain != 0.0f)
                {
                    for (size_t sample = 0; sample < sample_count; ++sample)
                    {
                        destination[sample] += input[sample] * gain;
                    }
                }
                continue;
            }
            for (uint32_t frame = 0; frame < frames; ++frame)
            {
                const float gain = group.gain.Next();
                destination[frame * 2] += input[frame * 2] * gain;
                destination[frame * 2 + 1] += input[frame * 2 + 1] * gain;
            }
        }
    }

    void MixerGraph::SnapGains(std::span<const MixerGroupDesc> new_groups) noexcept
    {
        this->BeginSegment(new_groups, 0);
        for (uint32_t index = 0; index < this->group_count; ++index)
        {
            this->groups[index].gain.Snap(new_groups[index].gain);
            this->groups[index].voice_gain.Snap(new_groups[index].passes_voices ? 1.0f : 0.0f);
        }
    }

    float* MixerGraph::GetInput(uint32_t index) noexcept
    {
        return this->inputs.get() + static_cast<size_t>(index) * INPUT_SAMPLES;
    }
}
