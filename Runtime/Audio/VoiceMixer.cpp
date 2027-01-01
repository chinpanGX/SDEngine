#include "pch.h"
#include "Audio/VoiceMixer.h"

#include "Audio/AudioStream.h"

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

    void VoiceMixer::Mix(const MixState& state, std::span<float> interleaved) noexcept
    {
        const std::span<const MixerGroupDesc> groups(state.groups.data(), state.group_count);
        const std::span<const MixerEffectDesc> effects(state.effects.data(), state.effect_count);
        const std::span<MixerEffectRunner* const> runners(state.effect_runners.data(), state.effect_count);
        std::ranges::fill(interleaved, 0.0f);
        const uint64_t frame_count = static_cast<uint64_t>(interleaved.size()) / OUTPUT_CHANNEL_COUNT;
        // 長く頼まれても、区切りに分ける。少しずつ読む声が、区切りごとに残りを調べられるようにする。
        for (uint64_t offset = 0; offset < frame_count; offset += MIX_SEGMENT_FRAMES)
        {
            const uint64_t segment_frames = std::min<uint64_t>(MIX_SEGMENT_FRAMES, frame_count - offset);
            float* const output = interleaved.data() + offset * OUTPUT_CHANNEL_COUNT;
            this->graph.BeginSegment(groups, static_cast<uint32_t>(segment_frames), effects, runners,
                                     state.is_effects_paused);
            for (uint32_t slot = 0; slot < MAX_VOICE_SLOTS; ++slot)
            {
                this->ProcessSlot(slot, state.slots[slot], output, segment_frames);
            }
            this->graph.MixInto(std::span<float>(output, segment_frames * OUTPUT_CHANNEL_COUNT));
        }
        for (float& value : interleaved)
        {
            value = std::clamp(value, -1.0f, 1.0f);
        }
    }

    void VoiceMixer::Advance(const MixState& state, uint64_t frame_count) noexcept
    {
        this->graph.SnapGains(std::span<const MixerGroupDesc>(state.groups.data(), state.group_count),
                              std::span<const MixerEffectDesc>(state.effects.data(), state.effect_count),
                              std::span<MixerEffectRunner* const>(state.effect_runners.data(), state.effect_count),
                              state.is_effects_paused);
        for (uint32_t slot = 0; slot < MAX_VOICE_SLOTS; ++slot)
        {
            this->ProcessSlot(slot, state.slots[slot], nullptr, frame_count);
        }
    }

    void VoiceMixer::SilenceSlot(SlotRuntime& voice) noexcept
    {
        voice.left_gain = 0.0f;
        voice.right_gain = 0.0f;
        voice.left_to_right_gain = 0.0f;
        voice.right_to_left_gain = 0.0f;
        voice.left_target = 0.0f;
        voice.right_target = 0.0f;
        voice.left_to_right_target = 0.0f;
        voice.right_to_left_target = 0.0f;
        voice.ramp_frames_left = 0;
    }

    double VoiceMixer::GetPosition(uint32_t slot) const noexcept
    {
        return this->shared[slot].position.load(std::memory_order_acquire);
    }

    void VoiceMixer::SetStartPosition(uint32_t slot, double position) noexcept
    {
        this->shared[slot].position.store(position, std::memory_order_release);
    }

    float VoiceMixer::TakePeak(uint32_t group_id) noexcept
    {
        return this->graph.TakePeak(group_id);
    }

    uint32_t VoiceMixer::GetFinishedGeneration(uint32_t slot) const noexcept
    {
        return this->shared[slot].finished_generation.load(std::memory_order_acquire);
    }

    bool VoiceMixer::WrapSlotPosition(SlotRuntime& voice, const VoiceSlotState& state) noexcept
    {
        const double before = voice.position;
        const bool is_finished = WrapPosition(voice.position, state);
        if (state.stream != nullptr && voice.position < before)
        {
            const double laps = std::round((before - voice.position) / static_cast<double>(state.frame_count));
            voice.lap_start += static_cast<uint64_t>(laps) * state.frame_count;
        }
        return is_finished;
    }

    bool VoiceMixer::HasBufferedFrames(const SlotRuntime& voice, const VoiceSlotState& state,
                                       uint64_t frame_count) noexcept
    {
        const double current = static_cast<double>(voice.lap_start) + voice.position;
        const double last = std::floor(current + state.step * static_cast<double>(frame_count + GAIN_RAMP_FRAMES));
        // + 1 は、補間の隣の値の分。
        return last + 1.0 < static_cast<double>(state.stream->GetWrittenFrame());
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
                                .position = state.start_position,
                                .group_id = state.group_id};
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

        // グループの付け替えは、区切りの初めにだけ見る。鳴っている声は、前のグループのまま消してから替える。
        bool is_leaving_group = false;
        if (state.group_id != voice.group_id)
        {
            const bool is_previous_missing = voice.group_id != 0 && this->graph.FindInput(voice.group_id) == nullptr;
            const bool is_silent = voice.ramp_frames_left == 0 && voice.left_gain == 0.0f && voice.right_gain == 0.0f &&
                                   voice.left_to_right_gain == 0.0f && voice.right_to_left_gain == 0.0f;
            if (output == nullptr || is_previous_missing || is_silent)
            {
                // 前のグループが無ければ、前の音は出せない。0 から上げ直す。
                if (output != nullptr && is_previous_missing)
                {
                    SilenceSlot(voice);
                }
                voice.group_id = state.group_id;
            }
            else
            {
                is_leaving_group = true;
            }
        }
        float* const destination = voice.group_id == 0 ? output : this->graph.FindInput(voice.group_id);
        // 並びに無いグループの声（消えかけの声）は、出力へ直に出さない。グループを通さない大きい音になるため。
        const bool is_orphaned = voice.group_id != 0 && destination == nullptr;
        if (is_orphaned)
        {
            SilenceSlot(voice);
        }

        AudioStream* const stream = state.stream;
        // 波形も入れ物も無い枠は、鳴らすものが無い。終わりの位置から始めた、くり返さない声がこうなる。
        bool is_finished = (state.samples == nullptr && stream == nullptr) || WrapSlotPosition(voice, state);

        // 読み終えた波形が足りない声は、一時停止と同じ形で、滑らかに消して待つ。ここでは読まない。
        const bool is_starved =
            stream != nullptr && output != nullptr && !is_finished && !HasBufferedFrames(voice, state, frame_count);
        const bool is_faded = is_starved || is_leaving_group || is_orphaned;
        const float left_target = is_faded ? 0.0f : state.left_target;
        const float right_target = is_faded ? 0.0f : state.right_target;
        const float left_to_right_target = is_faded ? 0.0f : state.left_to_right_target;
        const float right_to_left_target = is_faded ? 0.0f : state.right_to_left_target;
        const bool is_audible = state.left_target != 0.0f || state.right_target != 0.0f ||
                                state.left_to_right_target != 0.0f || state.right_to_left_target != 0.0f;
        // 聞こえない声（選ばれなかった声）は、足りなくても位置を進める。
        const bool is_waiting = state.is_paused || (is_starved && is_audible);
        const uint64_t written_frame = stream != nullptr ? stream->GetWrittenFrame() : 0;

        if (left_target != voice.left_target || right_target != voice.right_target ||
            left_to_right_target != voice.left_to_right_target || right_to_left_target != voice.right_to_left_target)
        {
            const float ramp_frames = static_cast<float>(GAIN_RAMP_FRAMES);
            voice.left_target = left_target;
            voice.right_target = right_target;
            voice.left_to_right_target = left_to_right_target;
            voice.right_to_left_target = right_to_left_target;
            voice.left_gain_step = (voice.left_target - voice.left_gain) / ramp_frames;
            voice.right_gain_step = (voice.right_target - voice.right_gain) / ramp_frames;
            voice.left_to_right_gain_step = (voice.left_to_right_target - voice.left_to_right_gain) / ramp_frames;
            voice.right_to_left_gain_step = (voice.right_to_left_target - voice.right_to_left_gain) / ramp_frames;
            voice.ramp_frames_left = GAIN_RAMP_FRAMES;
        }
        if (output == nullptr)
        {
            voice.left_gain = voice.left_target;
            voice.right_gain = voice.right_target;
            voice.left_to_right_gain = voice.left_to_right_target;
            voice.right_to_left_gain = voice.right_to_left_target;
            voice.ramp_frames_left = 0;
        }

        const float* const samples = state.samples;
        const uint64_t last_frame = state.frame_count - 1;
        uint64_t frame = 0;
        while (!is_finished && frame < frame_count)
        {
            const bool is_silent = voice.ramp_frames_left == 0 && voice.left_gain == 0.0f && voice.right_gain == 0.0f &&
                                   voice.left_to_right_gain == 0.0f && voice.right_to_left_gain == 0.0f;
            if (output == nullptr || is_silent)
            {
                if (is_silent && state.is_releasing)
                {
                    is_finished = true;
                }
                else if (!(is_silent && is_waiting))
                {
                    // 聞こえないあいだは、波形を読まずに、残りをまとめて進める。
                    voice.position += state.step * static_cast<double>(frame_count - frame);
                    is_finished = WrapSlotPosition(voice, state);
                }
                break;
            }

            const uint64_t index = static_cast<uint64_t>(voice.position);
            const float fraction = static_cast<float>(voice.position - static_cast<double>(index));
            // くり返すときは反対の端の値とつなぐ。くり返さないときは、端の値を使う。
            const uint64_t next = index < last_frame ? index + 1 : (state.is_looping ? 0 : index);
            float left = 0.0f;
            float right = 0.0f;
            bool can_advance = true;
            if (stream != nullptr)
            {
                const uint64_t current_frame = voice.lap_start + index;
                // ワーカーは、終わりのあとも初めへ続けて読む。くり返しの隣の値は、次の番号にある。
                const uint64_t next_frame = next == index ? current_frame : current_frame + 1;
                if (next_frame < written_frame)
                {
                    const float* const current_values = stream->GetFrame(current_frame);
                    const float* const next_values = stream->GetFrame(next_frame);
                    const uint32_t right_channel = state.channel_count - 1;
                    voice.held_left = current_values[0] + (next_values[0] - current_values[0]) * fraction;
                    voice.held_right = current_values[right_channel] +
                                       (next_values[right_channel] - current_values[right_channel]) * fraction;
                }
                else
                {
                    // 書いた位置より先は、輪の古い値。読まずに、最後の値のまま消す。
                    can_advance = false;
                }
                left = voice.held_left;
                right = voice.held_right;
            }
            else if (state.channel_count == 1)
            {
                left = samples[index] + (samples[next] - samples[index]) * fraction;
                right = left;
            }
            else
            {
                left = samples[index * 2] + (samples[next * 2] - samples[index * 2]) * fraction;
                right = samples[index * 2 + 1] + (samples[next * 2 + 1] - samples[index * 2 + 1]) * fraction;
            }
            destination[frame * 2] += left * voice.left_gain + right * voice.right_to_left_gain;
            destination[frame * 2 + 1] += right * voice.right_gain + left * voice.left_to_right_gain;

            if (voice.ramp_frames_left != 0)
            {
                --voice.ramp_frames_left;
                // 足し算の誤差を残さないよう、最後は目標の値そのものにする。
                voice.left_gain =
                    voice.ramp_frames_left == 0 ? voice.left_target : voice.left_gain + voice.left_gain_step;
                voice.right_gain =
                    voice.ramp_frames_left == 0 ? voice.right_target : voice.right_gain + voice.right_gain_step;
                voice.left_to_right_gain = voice.ramp_frames_left == 0
                                               ? voice.left_to_right_target
                                               : voice.left_to_right_gain + voice.left_to_right_gain_step;
                voice.right_to_left_gain = voice.ramp_frames_left == 0
                                               ? voice.right_to_left_target
                                               : voice.right_to_left_gain + voice.right_to_left_gain_step;
            }

            if (stream != nullptr && can_advance)
            {
                // 進めた先が読めないなら、進めない。メインスレッドに見せる位置が、読み終えた波形を越えないようにする。
                const double advanced = voice.position + state.step;
                const bool is_ending = !state.is_looping && advanced >= static_cast<double>(state.frame_count);
                can_advance = is_ending || static_cast<double>(voice.lap_start) + std::floor(advanced) + 1.0 <
                                               static_cast<double>(written_frame);
            }
            if (can_advance)
            {
                voice.position += state.step;
                is_finished = WrapSlotPosition(voice, state);
            }
            ++frame;
        }

        if (stream != nullptr && !is_finished)
        {
            // 自分で進めた位置は、読み終えた波形を追い越していることがある。
            // 読み足しが済むまで 0 を出し、そのあと滑らかに上げる。
            if (output == nullptr && !HasBufferedFrames(voice, state, MIX_SEGMENT_FRAMES))
            {
                SilenceSlot(voice);
            }
            stream->SetReadFrame(voice.lap_start + static_cast<uint64_t>(voice.position));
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
