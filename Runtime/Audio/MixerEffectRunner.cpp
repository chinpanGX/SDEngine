#include "pch.h"
#include "Audio/MixerEffectRunner.h"

#include <algorithm>
#include <array>

namespace SDEngine::Audio
{
    MixerEffectRunner::MixerEffectRunner(MixerEffectType type) : effect(CreateMixerEffect(type))
    {
    }

    void MixerEffectRunner::Process(std::span<float> interleaved, const MixerEffectDesc& desc,
                                    bool is_new_group) noexcept
    {
        const float target = desc.is_bypassed ? 0.0f : 1.0f;
        if (this->starts_at_target || (!this->has_processed && is_new_group))
        {
            this->mix.Snap(target);
        }
        else if (!this->has_processed)
        {
            this->mix.Snap(0.0f);
            this->mix.SetTarget(target);
        }
        else
        {
            this->mix.SetTarget(target);
        }
        this->has_processed = true;
        this->starts_at_target = false;

        // 無音のあいだは計算しない。残りの音を最後は 0 にし、とても小さい数の遅い計算を避ける。
        const bool is_input_silent = std::ranges::all_of(interleaved, [](float value) { return value == 0.0f; });
        if (is_input_silent && this->effect->IsSilent())
        {
            this->effect->Reset();
            this->mix.Snap(target);
            return;
        }

        const std::span<const float> parameters(desc.parameters);
        if (this->mix.frames_left == 0)
        {
            // 0 のときは、波形に触らない。掛けない波形と、完全に同じにするため。
            if (this->mix.value != 0.0f)
            {
                this->effect->Process(interleaved, parameters);
            }
            return;
        }

        const size_t frame_count = interleaved.size() / OUTPUT_CHANNEL_COUNT;
        const size_t moving_frames = std::min<size_t>(frame_count, this->mix.frames_left);
        std::array<float, static_cast<size_t>(MIX_SEGMENT_FRAMES) * OUTPUT_CHANNEL_COUNT> dry;
        std::array<float, MIX_SEGMENT_FRAMES> weights;
        for (size_t frame = 0; frame < moving_frames; ++frame)
        {
            const float weight = this->mix.Next();
            weights[frame] = weight;
            dry[frame * 2] = interleaved[frame * 2];
            dry[frame * 2 + 1] = interleaved[frame * 2 + 1];
            // 加工への入力にも掛ける。掛けないと、Echo の入れ物に段差が入り、遅れて聞こえる。
            interleaved[frame * 2] *= weight;
            interleaved[frame * 2 + 1] *= weight;
        }
        this->effect->Process(interleaved.first(moving_frames * OUTPUT_CHANNEL_COUNT), parameters);
        for (size_t frame = 0; frame < moving_frames; ++frame)
        {
            const float weight = weights[frame];
            interleaved[frame * 2] = (1.0f - weight) * dry[frame * 2] + weight * interleaved[frame * 2];
            interleaved[frame * 2 + 1] = (1.0f - weight) * dry[frame * 2 + 1] + weight * interleaved[frame * 2 + 1];
        }
        if (this->mix.frames_left != 0)
        {
            return;
        }
        if (this->mix.value == 0.0f)
        {
            // 外れているあいだの古い音を、戻したときに鳴らさない。
            this->effect->Reset();
        }
        else if (moving_frames < frame_count)
        {
            this->effect->Process(interleaved.subspan(moving_frames * OUTPUT_CHANNEL_COUNT), parameters);
        }
    }

    void MixerEffectRunner::Reset() noexcept
    {
        this->effect->Reset();
        this->starts_at_target = true;
    }
}
