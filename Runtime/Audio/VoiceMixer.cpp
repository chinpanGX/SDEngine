#include "pch.h"
#include "Audio/VoiceMixer.h"

namespace SDEngine::Audio
{
    namespace
    {
        // 位置を波形の中に戻す。戻り値は、くり返さない声が端を越えて終わったか。
        [[nodiscard]] bool WrapPosition(double& position, const VoiceSlotState& state) noexcept
        {
            const double length = static_cast<double>(state.frame_count);
            if (position >= 0.0 && position < length)
            {
                return false;
            }
            if (!state.is_looping)
            {
                return true;
            }
            position = std::fmod(position, length);
            if (position < 0.0)
            {
                position += length;
            }
            // 負のごく小さい値に長さを足すと、丸めで長さと同じになる。
            if (position >= length)
            {
                position = 0.0;
            }
            return false;
        }
    }

    void VoiceMixer::Mix(const VoiceSlotStates& states, std::span<float> interleaved) noexcept
    {
        std::ranges::fill(interleaved, 0.0f);
        const uint64_t frame_count = static_cast<uint64_t>(interleaved.size()) / OUTPUT_CHANNEL_COUNT;
        for (uint32_t slot = 0; slot < MAX_VOICE_SLOTS; ++slot)
        {
            this->ProcessSlot(slot, states[slot], interleaved.data(), frame_count);
        }
        for (float& value : interleaved)
        {
            value = std::clamp(value, -1.0f, 1.0f);
        }
    }

    void VoiceMixer::Advance(const VoiceSlotStates& states, uint64_t frame_count) noexcept
    {
        for (uint32_t slot = 0; slot < MAX_VOICE_SLOTS; ++slot)
        {
            this->ProcessSlot(slot, states[slot], nullptr, frame_count);
        }
    }

    double VoiceMixer::GetPosition(uint32_t slot) const noexcept
    {
        return this->shared[slot].position.load(std::memory_order_acquire);
    }

    void VoiceMixer::SetStartPosition(uint32_t slot, double position) noexcept
    {
        this->shared[slot].position.store(position, std::memory_order_release);
    }

    uint32_t VoiceMixer::GetFinishedGeneration(uint32_t slot) const noexcept
    {
        return this->shared[slot].finished_generation.load(std::memory_order_acquire);
    }

    void VoiceMixer::ProcessSlot(uint32_t slot, const VoiceSlotState& state, float* output,
                                 uint64_t frame_count) noexcept
    {
        SlotRuntime& voice = this->runtime[slot];
        // 使い終えた世代の波形は、メインスレッドが捨てているかもしれないので読まない。
        if (state.generation == 0 || state.generation == voice.finished_generation)
        {
            return;
        }

        if (state.generation != voice.generation)
        {
            voice = SlotRuntime{.generation = state.generation,
                                .finished_generation = voice.finished_generation,
                                .position = state.start_position};
            if (voice.position >= static_cast<double>(state.frame_count))
            {
                if (state.step < 0.0)
                {
                    voice.position = static_cast<double>(state.frame_count - 1);
                }
                else if (state.is_looping)
                {
                    voice.position = 0.0;
                }
            }
        }

        if (state.left_target != voice.left_target || state.right_target != voice.right_target)
        {
            voice.left_target = state.left_target;
            voice.right_target = state.right_target;
            voice.left_gain_step = (voice.left_target - voice.left_gain) / static_cast<float>(GAIN_RAMP_FRAMES);
            voice.right_gain_step = (voice.right_target - voice.right_gain) / static_cast<float>(GAIN_RAMP_FRAMES);
            voice.ramp_frames_left = GAIN_RAMP_FRAMES;
        }
        if (output == nullptr)
        {
            voice.left_gain = voice.left_target;
            voice.right_gain = voice.right_target;
            voice.ramp_frames_left = 0;
        }

        bool is_finished = WrapPosition(voice.position, state);
        const float* const samples = state.samples;
        const uint64_t last_frame = state.frame_count - 1;
        uint64_t frame = 0;
        while (!is_finished && frame < frame_count)
        {
            const bool is_silent = voice.ramp_frames_left == 0 && voice.left_gain == 0.0f && voice.right_gain == 0.0f;
            if (output == nullptr || is_silent)
            {
                if (is_silent && state.is_releasing)
                {
                    is_finished = true;
                }
                else if (!(is_silent && state.is_paused))
                {
                    // 聞こえないあいだは、波形を読まずに、残りをまとめて進める。
                    voice.position += state.step * static_cast<double>(frame_count - frame);
                    is_finished = WrapPosition(voice.position, state);
                }
                break;
            }

            const uint64_t index = static_cast<uint64_t>(voice.position);
            const float fraction = static_cast<float>(voice.position - static_cast<double>(index));
            // くり返すときは反対の端の値とつなぐ。くり返さないときは、端の値を使う。
            const uint64_t next = index < last_frame ? index + 1 : (state.is_looping ? 0 : index);
            float left = 0.0f;
            float right = 0.0f;
            if (state.channel_count == 1)
            {
                left = samples[index] + (samples[next] - samples[index]) * fraction;
                right = left;
            }
            else
            {
                left = samples[index * 2] + (samples[next * 2] - samples[index * 2]) * fraction;
                right = samples[index * 2 + 1] + (samples[next * 2 + 1] - samples[index * 2 + 1]) * fraction;
            }
            output[frame * 2] += left * voice.left_gain;
            output[frame * 2 + 1] += right * voice.right_gain;

            if (voice.ramp_frames_left != 0)
            {
                --voice.ramp_frames_left;
                // 足し算の誤差を残さないよう、最後は目標の値そのものにする。
                voice.left_gain =
                    voice.ramp_frames_left == 0 ? voice.left_target : voice.left_gain + voice.left_gain_step;
                voice.right_gain =
                    voice.ramp_frames_left == 0 ? voice.right_target : voice.right_gain + voice.right_gain_step;
            }

            voice.position += state.step;
            is_finished = WrapPosition(voice.position, state);
            ++frame;
        }

        // 先に位置、あとで終わった世代を書く。メインスレッドは、終わった世代を見たら、この枠を次の声に使い回す。
        // そのあとで位置を書くと、次の声の位置を壊す。
        SlotShared& published = this->shared[slot];
        // 終わった声の位置は、端を越えたまま残る。メインスレッドは、次の更新までこの値を読む。
        // 読んだ値をそのまま位置の指定に戻せるように、波形の中に収める。
        published.position.store(std::clamp(voice.position, 0.0, static_cast<double>(state.frame_count)),
                                 std::memory_order_release);
        if (is_finished)
        {
            voice.finished_generation = state.generation;
            published.finished_generation.store(state.generation, std::memory_order_release);
        }
    }
}
