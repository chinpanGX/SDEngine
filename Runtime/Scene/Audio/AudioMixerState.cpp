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

        [[nodiscard]] float EffectValueOf(const Asset::AudioMixerDesc& desc, size_t snapshot, size_t effect,
                                          size_t parameter) noexcept
        {
            if (snapshot >= desc.snapshots.size() || effect >= desc.snapshots[snapshot].effect_values.size() ||
                parameter >= desc.snapshots[snapshot].effect_values[effect].size())
            {
                return 0.0f;
            }
            return desc.snapshots[snapshot].effect_values[effect][parameter];
        }

        [[nodiscard]] Audio::MixerEffectType ToAudioType(Asset::AudioMixerEffectType type) noexcept
        {
            switch (type)
            {
            case Asset::AudioMixerEffectType::HighPass:
                return Audio::MixerEffectType::HighPass;
            case Asset::AudioMixerEffectType::Echo:
                return Audio::MixerEffectType::Echo;
            case Asset::AudioMixerEffectType::Reverb:
                return Audio::MixerEffectType::Reverb;
            case Asset::AudioMixerEffectType::LowPass:
                break;
            }
            return Audio::MixerEffectType::LowPass;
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

    void AudioMixerState::SetDesc(std::shared_ptr<const Asset::AudioMixerDesc> new_desc, uint32_t& next_group_id,
                                  uint32_t& next_effect_id)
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
        const size_t effect_count = new_desc->effects.size();
        std::vector<Audio::MixerEffectDesc> new_effects(effect_count);
        std::vector<std::array<float, Audio::MAX_MIXER_EFFECT_PARAMETERS>> new_effect_from(effect_count);
        for (size_t index = 0; index < effect_count; ++index)
        {
            const Asset::AudioMixerEffectDesc& source = new_desc->effects[index];
            Audio::MixerEffectDesc& effect = new_effects[index];
            effect.group = static_cast<uint32_t>(source.group);
            effect.type = ToAudioType(source.type);
            effect.applies_after_gain = source.applies_after_volume;
            size_t old = 0;
            while (old < this->effects.size() &&
                   (this->desc->effects[old].file_id != source.file_id || this->desc->effects[old].type != source.type))
            {
                ++old;
            }
            if (old < this->effects.size())
            {
                // 残りの音と、Snapshot の移りを続ける。
                effect.id = this->effects[old].id;
                new_effect_from[index] = this->effect_from[old];
            }
            else
            {
                effect.id = next_effect_id++;
                for (size_t parameter = 0; parameter < Audio::MAX_MIXER_EFFECT_PARAMETERS; ++parameter)
                {
                    new_effect_from[index][parameter] = EffectValueOf(*new_desc, new_target, index, parameter);
                }
            }
        }
        std::vector<std::optional<float>> new_values;
        new_values.reserve(new_desc->exposed_parameters.size());
        for (const Asset::AudioMixerExposedParameterDesc& parameter : new_desc->exposed_parameters)
        {
            const std::optional<size_t> old = this->FindParameter(parameter.name);
            // 同じ名前でも、指すものの種類が変わったら値を捨てる。
            // 加工の項目の値は収めていないので、音量やほかの項目として使うと、音が壊れる。
            bool is_same_kind = false;
            if (old.has_value())
            {
                const Asset::AudioMixerExposedParameterDesc& before = this->desc->exposed_parameters[*old];
                const bool was_volume = before.effect < 0;
                const bool is_volume = parameter.effect < 0;
                is_same_kind = was_volume && is_volume;
                if (!was_volume && !is_volume)
                {
                    is_same_kind = before.parameter == parameter.parameter &&
                                   this->desc->effects[static_cast<size_t>(before.effect)].type ==
                                       new_desc->effects[static_cast<size_t>(parameter.effect)].type;
                }
            }
            new_values.push_back(is_same_kind ? this->parameter_values[*old] : std::nullopt);
        }
        this->desc = std::move(new_desc);
        this->groups = std::move(new_groups);
        this->volumes.resize(group_count);
        this->from = std::move(new_from);
        this->effects = std::move(new_effects);
        this->effect_from = std::move(new_effect_from);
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
            // 収めるのは音量だけ。加工の項目は、渡された値を GetFloat で返し、鳴らすときに収める。
            const bool is_volume = this->desc->exposed_parameters[*parameter].effect < 0;
            this->parameter_values[*parameter] =
                is_volume ? std::clamp(value, Asset::MIN_MIXER_VOLUME, Asset::MAX_MIXER_VOLUME) : value;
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
        const Asset::AudioMixerExposedParameterDesc& exposed = this->desc->exposed_parameters[*parameter];
        const float current = exposed.effect < 0
                                  ? this->volumes[static_cast<size_t>(exposed.group)]
                                  : this->effects[static_cast<size_t>(exposed.effect)].parameters[exposed.parameter];
        return this->parameter_values[*parameter].value_or(current);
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
            for (size_t effect = 0; effect < this->effect_from.size(); ++effect)
            {
                for (size_t parameter = 0; parameter < Audio::MAX_MIXER_EFFECT_PARAMETERS; ++parameter)
                {
                    this->effect_from[effect][parameter] = this->SnapshotEffectValue(effect, parameter);
                }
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
            if (this->parameter_values[index].has_value() && this->desc->exposed_parameters[index].effect < 0)
            {
                this->volumes[static_cast<size_t>(this->desc->exposed_parameters[index].group)] =
                    *this->parameter_values[index];
            }
        }
        for (size_t group = 0; group < this->groups.size(); ++group)
        {
            this->groups[group].gain = ToGain(this->volumes[group]);
        }
        this->UpdateEffects();
    }

    float AudioMixerState::SnapshotEffectValue(size_t effect, size_t parameter) const noexcept
    {
        // 項目の値そのものを、直線で移す。着いたあとは、Snapshot の値そのものにする。
        const float value = EffectValueOf(*this->desc, this->target_snapshot, effect, parameter);
        return this->fraction >= 1.0f ? value : std::lerp(this->effect_from[effect][parameter], value, this->fraction);
    }

    void AudioMixerState::UpdateEffects() noexcept
    {
        for (size_t index = 0; index < this->effects.size(); ++index)
        {
            const Asset::AudioMixerEffectDesc& source = this->desc->effects[index];
            Audio::MixerEffectDesc& effect = this->effects[index];
            for (size_t parameter = 0; parameter < Audio::MAX_MIXER_EFFECT_PARAMETERS; ++parameter)
            {
                effect.parameters[parameter] = this->SnapshotEffectValue(index, parameter);
            }
            // グループの Bypass は、そのグループの加工を全部外す。
            effect.is_bypassed =
                source.is_bypassed || this->desc->groups[static_cast<size_t>(source.group)].is_bypassed;
        }
        for (size_t index = 0; index < this->parameter_values.size(); ++index)
        {
            const Asset::AudioMixerExposedParameterDesc& exposed = this->desc->exposed_parameters[index];
            if (this->parameter_values[index].has_value() && exposed.effect >= 0 &&
                exposed.parameter < Audio::MAX_MIXER_EFFECT_PARAMETERS)
            {
                this->effects[static_cast<size_t>(exposed.effect)].parameters[exposed.parameter] =
                    *this->parameter_values[index];
            }
        }
    }

    void AudioMixerState::AppendEffects(std::vector<Audio::MixerEffectDesc>& target, uint32_t group_offset) const
    {
        for (const Audio::MixerEffectDesc& effect : this->effects)
        {
            target.emplace_back(effect).group += group_offset;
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
