#include "pch.h"
#include "Scene/Audio/AudioMixerControl.h"

#include <algorithm>
#include <cmath>
#include <format>

#include "Audio/AudioEngine.h"
#include "Core/Log.h"
#include "Scene/Audio/AudioMixerProvider.h"

namespace SDEngine::Scene
{
    namespace
    {
        constexpr std::string_view LOG_CATEGORY = "Audio";

        [[nodiscard]] std::shared_ptr<const Asset::AudioMixerDesc> LookUp(const Guid& guid)
        {
            IAudioMixerProvider* provider = GetAudioMixerProvider();
            return provider != nullptr ? provider->FindAudioMixer(AssetRef{guid, 0}) : nullptr;
        }
    }

    AudioMixerControl::AudioMixerControl()
    {
        this->published.reserve(Audio::MAX_MIXER_GROUPS);
        this->published_effects.reserve(Audio::MAX_MIXER_EFFECTS);
    }

    size_t AudioMixerControl::CountEffects(const Entry* skipped) const noexcept
    {
        size_t count = 0;
        for (const Entry& entry : this->mixers)
        {
            if (&entry != skipped)
            {
                count += entry.state.GetDesc()->effects.size();
            }
        }
        return count;
    }

    bool AudioMixerControl::CanHold(const Guid& guid, const Asset::AudioMixerDesc& desc, const Entry* skipped)
    {
        if (this->CountGroups(skipped) + desc.groups.size() > Audio::MAX_MIXER_GROUPS)
        {
            this->WarnTooManyGroups(guid);
            return false;
        }
        if (this->CountEffects(skipped) + desc.effects.size() > Audio::MAX_MIXER_EFFECTS)
        {
            this->WarnTooManyEffects(guid);
            return false;
        }
        std::erase(this->crowded_mixers, guid);
        return true;
    }

    void AudioMixerControl::WarnTooManyEffects(const Guid& guid)
    {
        if (std::ranges::find(this->crowded_mixers, guid) != this->crowded_mixers.end())
        {
            return;
        }
        this->crowded_mixers.push_back(guid);
        LogWarning(
            LOG_CATEGORY,
            std::format("Audio Mixer の加工の合計が {} を超える。この Audio Mixer の新しい中身は使わない（{}）。",
                        Audio::MAX_MIXER_EFFECTS, guid.ToString()));
    }

    size_t AudioMixerControl::CountGroups(const Entry* skipped) const noexcept
    {
        size_t count = 0;
        for (const Entry& entry : this->mixers)
        {
            if (&entry != skipped)
            {
                count += entry.state.GetDesc()->groups.size();
            }
        }
        return count;
    }

    void AudioMixerControl::WarnTooManyGroups(const Guid& guid)
    {
        if (std::ranges::find(this->crowded_mixers, guid) != this->crowded_mixers.end())
        {
            return;
        }
        this->crowded_mixers.push_back(guid);
        LogWarning(
            LOG_CATEGORY,
            std::format("Audio Mixer のグループの合計が {} を超える。この Audio Mixer の新しい中身は使わない（{}）。",
                        Audio::MAX_MIXER_GROUPS, guid.ToString()));
    }

    void AudioMixerControl::WarnMissing(const AssetRef& output)
    {
        if (std::ranges::find(this->missing_outputs, output) != this->missing_outputs.end())
        {
            return;
        }
        this->missing_outputs.push_back(output);
        LogWarning(LOG_CATEGORY,
                   std::format("Output のグループが見つからない。グループを通さずに鳴らす（guid {}、fileID {}）。",
                               output.guid.ToString(), output.file_id));
    }

    AudioMixerState* AudioMixerControl::FindOrAdd(const Guid& guid)
    {
        if (const auto found = std::ranges::find(this->mixers, guid, &Entry::guid); found != this->mixers.end())
        {
            return &found->state;
        }
        std::shared_ptr<const Asset::AudioMixerDesc> desc = LookUp(guid);
        if (desc == nullptr)
        {
            return nullptr;
        }
        if (!this->CanHold(guid, *desc, nullptr))
        {
            return nullptr;
        }
        AudioMixerState& state = this->mixers.emplace_back(Entry{.guid = guid, .state = {}}).state;
        state.SetDesc(std::move(desc), this->next_group_id, this->next_effect_id);
        return &state;
    }

    uint32_t AudioMixerControl::FindGroupId(const AssetRef& output)
    {
        if (output == AssetRef{})
        {
            return 0;
        }
        const AudioMixerState* state = this->FindOrAdd(output.guid);
        if (state == nullptr && LookUp(output.guid) != nullptr)
        {
            // グループか加工が多すぎる。警告は FindOrAdd が出した。
            return 0;
        }
        const uint32_t group_id = state != nullptr ? state->FindGroupId(output.file_id) : 0;
        if (group_id == 0)
        {
            this->WarnMissing(output);
            return 0;
        }
        if (!this->missing_outputs.empty())
        {
            std::erase(this->missing_outputs, output);
        }
        return group_id;
    }

    bool AudioMixerControl::SetFloat(const AssetRef& mixer, std::string_view name, float value)
    {
        // 有限でない大きさは、AudioEngine が受け付けずに止まる。
        if (!std::isfinite(value))
        {
            LogWarning(LOG_CATEGORY, std::format("SetFloat の値が有限の数でない。使わない（{}、{}）。", name, value));
            return false;
        }
        AudioMixerState* state = this->FindOrAdd(mixer.guid);
        // 範囲に収めるかは、名前が指すものの種類で決まる。種類が分かるのは AudioMixerState。
        return state != nullptr && state->SetFloat(name, value);
    }

    std::optional<float> AudioMixerControl::GetFloat(const AssetRef& mixer, std::string_view name)
    {
        const AudioMixerState* state = this->FindOrAdd(mixer.guid);
        return state != nullptr ? state->GetFloat(name) : std::nullopt;
    }

    bool AudioMixerControl::ClearFloat(const AssetRef& mixer, std::string_view name)
    {
        AudioMixerState* state = this->FindOrAdd(mixer.guid);
        return state != nullptr && state->ClearFloat(name);
    }

    bool AudioMixerControl::TransitionTo(const AssetRef& mixer, std::string_view snapshot, float seconds)
    {
        AudioMixerState* state = this->FindOrAdd(mixer.guid);
        return state != nullptr && state->TransitionTo(snapshot, std::isfinite(seconds) ? seconds : 0.0f);
    }

    bool AudioMixerControl::TakePeaks(const AssetRef& mixer, Audio::AudioEngine& engine, std::vector<int64_t>& file_ids,
                                      std::vector<float>& peaks) const
    {
        file_ids.clear();
        peaks.clear();
        for (const Entry& entry : this->mixers)
        {
            if (entry.guid != mixer.guid)
            {
                continue;
            }
            for (const auto& group : entry.state.GetDesc()->groups)
            {
                file_ids.push_back(group.file_id);
                peaks.push_back(engine.TakeGroupPeak(entry.state.FindGroupId(group.file_id)));
            }
            return true;
        }
        return false;
    }

    void AudioMixerControl::Advance(const FrameTime& time)
    {
        for (size_t index = 0; index < this->mixers.size();)
        {
            Entry& entry = this->mixers[index];
            std::shared_ptr<const Asset::AudioMixerDesc> desc = LookUp(entry.guid);
            if (desc == nullptr)
            {
                // 警告は、この Audio Mixer を指す Output を引いたときに出す（どの参照が引けないかを知らせるため）。
                this->mixers.erase(this->mixers.begin() + static_cast<ptrdiff_t>(index));
                continue;
            }
            if (desc != entry.state.GetDesc())
            {
                // 入らなければ、前の中身で鳴らし続ける。ポインタが違うままなので、次のフレームにも見直す。
                if (this->CanHold(entry.guid, *desc, &entry))
                {
                    entry.state.SetDesc(std::move(desc), this->next_group_id, this->next_effect_id);
                }
            }
            entry.state.Advance(time.delta_seconds);
            ++index;
        }
    }

    void AudioMixerControl::Publish(Audio::AudioEngine& engine)
    {
        this->published.clear();
        this->published_effects.clear();
        for (const Entry& entry : this->mixers)
        {
            entry.state.AppendEffects(this->published_effects, static_cast<uint32_t>(this->published.size()));
            entry.state.AppendGroups(this->published);
        }
        engine.SetMixerGroups(this->published, this->published_effects);
    }

    void AudioMixerControl::Reset()
    {
        this->mixers.clear();
        this->missing_outputs.clear();
        this->crowded_mixers.clear();
    }
}
