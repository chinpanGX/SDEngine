#include "pch.h"
#include "Scene/Audio/AudioMixerState.h"

#include <cmath>

#include "Core/Assert.h"

namespace SDEngine::Scene
{
    namespace
    {
        [[nodiscard]] float ToGain(float decibels) noexcept
        {
            // 下の端は、小さな音を残さずに、完全に黙らせる。
            return decibels <= Asset::MIN_MIXER_VOLUME ? 0.0f : std::pow(10.0f, decibels / 20.0f);
        }
    }

    void AudioMixerState::SetDesc(std::shared_ptr<const Asset::AudioMixerDesc> new_desc, uint32_t& next_group_id)
    {
        Check(new_desc != nullptr, "Audio Mixer の中身が無い");
        const size_t group_count = new_desc->groups.size();
        const std::vector<float>* volumes = nullptr;
        if (const size_t snapshot = static_cast<size_t>(new_desc->start_snapshot);
            snapshot < new_desc->snapshots.size())
        {
            volumes = &new_desc->snapshots[snapshot].volumes;
        }
        std::vector<Audio::MixerGroupDesc> new_groups(group_count);
        for (size_t index = 0; index < group_count; ++index)
        {
            const Asset::AudioMixerGroupDesc& source = new_desc->groups[index];
            Audio::MixerGroupDesc& group = new_groups[index];
            // 鳴っている声が持つ番号を、読み直しのあとも使えるようにする。
            group.id = this->FindGroupId(source.file_id);
            if (group.id == 0)
            {
                group.id = next_group_id++;
            }
            group.parent = source.parent;
            group.gain = volumes != nullptr && index < volumes->size() ? ToGain((*volumes)[index]) : 1.0f;
        }
        this->desc = std::move(new_desc);
        this->groups = std::move(new_groups);
        this->ApplyMuteAndSolo();
    }

    // 声を黙らせる決まりは、ここだけに書く。音量は、黙っているグループでも変えない（子の音に掛かるため）。
    void AudioMixerState::ApplyMuteAndSolo()
    {
        const std::vector<Asset::AudioMixerGroupDesc>& sources = this->desc->groups;
        bool has_solo = false;
        for (const Asset::AudioMixerGroupDesc& source : sources)
        {
            has_solo = has_solo || source.is_solo;
        }
        for (size_t index = 0; index < sources.size(); ++index)
        {
            // Solo があるあいだ、Mute は見ない。
            bool is_marked = false;
            for (int32_t current = static_cast<int32_t>(index); current >= 0; current = sources[current].parent)
            {
                is_marked = is_marked || (has_solo ? sources[current].is_solo : sources[current].is_muted);
            }
            this->groups[index].passes_voices = has_solo ? is_marked : !is_marked;
        }
    }

    const std::shared_ptr<const Asset::AudioMixerDesc>& AudioMixerState::GetDesc() const noexcept
    {
        return this->desc;
    }

    uint32_t AudioMixerState::FindGroupId(int64_t file_id) const noexcept
    {
        for (size_t index = 0; index < this->groups.size(); ++index)
        {
            if (this->desc->groups[index].file_id == file_id)
            {
                return this->groups[index].id;
            }
        }
        return 0;
    }

    void AudioMixerState::AppendGroups(std::vector<Audio::MixerGroupDesc>& target) const
    {
        const int32_t offset = static_cast<int32_t>(target.size());
        for (const Audio::MixerGroupDesc& group : this->groups)
        {
            Audio::MixerGroupDesc& added = target.emplace_back(group);
            if (added.parent >= 0)
            {
                added.parent += offset;
            }
        }
    }
}
