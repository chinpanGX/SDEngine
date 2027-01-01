#include "pch.h"
#include "Scene/Audio/AudioMixerState.h"

#include <algorithm>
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

        [[nodiscard]] float VolumeOf(const Asset::AudioMixerDesc& desc, size_t snapshot, size_t group) noexcept
        {
            if (snapshot >= desc.snapshots.size() || group >= desc.snapshots[snapshot].volumes.size())
            {
                return 0.0f;
            }
            return desc.snapshots[snapshot].volumes[group];
        }

        // 読み直した中身での、移った先の添字。消えていたら、初めの Snapshot。
        [[nodiscard]] size_t FindTarget(const Asset::AudioMixerDesc* old_desc, size_t old_target,
                                        const Asset::AudioMixerDesc& new_desc) noexcept
        {
            if (old_desc != nullptr && old_target < old_desc->snapshots.size())
            {
                const auto found = std::ranges::find(new_desc.snapshots, old_desc->snapshots[old_target].file_id,
                                                     &Asset::AudioMixerSnapshotDesc::file_id);
                if (found != new_desc.snapshots.end())
                {
                    return static_cast<size_t>(found - new_desc.snapshots.begin());
                }
            }
            return static_cast<size_t>(new_desc.start_snapshot);
        }
    }

    void AudioMixerState::SetDesc(std::shared_ptr<const Asset::AudioMixerDesc> new_desc, uint32_t& next_group_id)
    {
        Check(new_desc != nullptr, "Audio Mixer の中身が無い");
        const size_t group_count = new_desc->groups.size();
        const size_t new_target = FindTarget(this->desc.get(), this->target_snapshot, *new_desc);
        std::vector<float> new_from(group_count);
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

            const auto old = std::ranges::find(this->groups, group.id, &Audio::MixerGroupDesc::id);
            new_from[index] = old != this->groups.end() ? this->from[static_cast<size_t>(old - this->groups.begin())]
                                                        : VolumeOf(*new_desc, new_target, index);
        }
        std::vector<std::optional<float>> new_values;
        new_values.reserve(new_desc->exposed_parameters.size());
        for (const Asset::AudioMixerExposedParameterDesc& parameter : new_desc->exposed_parameters)
        {
            const std::optional<size_t> old = this->FindParameter(parameter.name);
            new_values.push_back(old.has_value() ? this->parameter_values[*old] : std::nullopt);
        }
        this->desc = std::move(new_desc);
        this->groups = std::move(new_groups);
        this->volumes.resize(group_count);
        this->from = std::move(new_from);
        this->parameter_values = std::move(new_values);
        this->target_snapshot = new_target;
        this->ApplyMuteAndSolo();
        this->UpdateVolumes();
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

    std::optional<size_t> AudioMixerState::FindParameter(std::string_view name) const noexcept
    {
        for (size_t index = 0; index < this->parameter_values.size(); ++index)
        {
            if (this->desc->exposed_parameters[index].name == name)
            {
                return index;
            }
        }
        return std::nullopt;
    }

    bool AudioMixerState::SetFloat(std::string_view name, float value) noexcept
    {
        const std::optional<size_t> parameter = this->FindParameter(name);
        if (parameter.has_value())
        {
            this->parameter_values[*parameter] = value;
        }
        return parameter.has_value();
    }

    std::optional<float> AudioMixerState::GetFloat(std::string_view name) const noexcept
    {
        const std::optional<size_t> parameter = this->FindParameter(name);
        if (!parameter.has_value())
        {
            return std::nullopt;
        }
        const int32_t group = this->desc->exposed_parameters[*parameter].group;
        return this->parameter_values[*parameter].value_or(this->volumes[static_cast<size_t>(group)]);
    }

    bool AudioMixerState::ClearFloat(std::string_view name) noexcept
    {
        const std::optional<size_t> parameter = this->FindParameter(name);
        if (parameter.has_value())
        {
            this->parameter_values[*parameter].reset();
        }
        return parameter.has_value();
    }

    bool AudioMixerState::TransitionTo(std::string_view snapshot, float seconds) noexcept
    {
        const auto found = std::ranges::find(this->desc->snapshots, snapshot, &Asset::AudioMixerSnapshotDesc::name);
        if (found == this->desc->snapshots.end())
        {
            return false;
        }
        const size_t new_target = static_cast<size_t>(found - this->desc->snapshots.begin());
        // 同じ Snapshot へは、進んだ割合を保って、残りの速さだけを変える。
        if (new_target != this->target_snapshot)
        {
            for (size_t group = 0; group < this->from.size(); ++group)
            {
                this->from[group] = this->SnapshotVolume(group);
            }
            this->target_snapshot = new_target;
            this->fraction = 0.0f;
        }
        this->duration = seconds;
        return true;
    }

    void AudioMixerState::Advance(float delta_seconds) noexcept
    {
        if (this->fraction < 1.0f)
        {
            this->fraction =
                this->duration <= 0.0f ? 1.0f : std::min(this->fraction + delta_seconds / this->duration, 1.0f);
        }
        this->UpdateVolumes();
    }

    float AudioMixerState::SnapshotVolume(size_t group) const noexcept
    {
        const float volume = VolumeOf(*this->desc, this->target_snapshot, group);
        // 着いたあとは、計算の誤差を残さずに、Snapshot の値そのものにする。
        return this->fraction >= 1.0f ? volume : std::lerp(this->from[group], volume, this->fraction);
    }

    void AudioMixerState::UpdateVolumes() noexcept
    {
        for (size_t group = 0; group < this->groups.size(); ++group)
        {
            this->volumes[group] = this->SnapshotVolume(group);
        }
        // 1 つの音量に名前が 2 つ以上あるときは、書いた順ではなく、並びのいちばん後ろの値で鳴らす。
        for (size_t index = 0; index < this->parameter_values.size(); ++index)
        {
            if (this->parameter_values[index].has_value())
            {
                this->volumes[static_cast<size_t>(this->desc->exposed_parameters[index].group)] =
                    *this->parameter_values[index];
            }
        }
        for (size_t group = 0; group < this->groups.size(); ++group)
        {
            this->groups[group].gain = ToGain(this->volumes[group]);
        }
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
