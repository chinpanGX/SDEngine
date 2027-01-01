#include "pch.h"
#include "Asset/AudioMixerEffectTypes.h"

#include <algorithm>
#include <array>

namespace SDEngine::Asset
{
    namespace
    {
        constexpr std::array<AudioMixerParameterInfo, 2> FILTER_PARAMETERS{{
            {.name = "Cutoff freq", .default_value = 5000.0f},
            {.name = "Resonance", .default_value = 1.0f},
        }};
        // ファイルには Max channels もあるが、出力はいつもステレオなので読まない。
        constexpr std::array<AudioMixerParameterInfo, 4> ECHO_PARAMETERS{{
            {.name = "Delay", .default_value = 500.0f},
            {.name = "Decay", .default_value = 0.0f},
            {.name = "Drymix", .default_value = 1.0f},
            {.name = "Wetmix", .default_value = 1.0f},
        }};
        constexpr std::array<AudioMixerEffectTypeInfo, 3> EFFECT_TYPES{{
            {.type = AudioMixerEffectType::LowPass, .name = "Lowpass", .parameters = FILTER_PARAMETERS},
            {.type = AudioMixerEffectType::HighPass, .name = "Highpass", .parameters = FILTER_PARAMETERS},
            {.type = AudioMixerEffectType::Echo, .name = "Echo", .parameters = ECHO_PARAMETERS},
        }};
    }

    std::span<const AudioMixerEffectTypeInfo> GetAudioMixerEffectTypes() noexcept
    {
        return EFFECT_TYPES;
    }

    const AudioMixerEffectTypeInfo* FindAudioMixerEffectType(std::string_view name) noexcept
    {
        const auto found = std::ranges::find(EFFECT_TYPES, name, &AudioMixerEffectTypeInfo::name);
        return found == EFFECT_TYPES.end() ? nullptr : &*found;
    }

    const AudioMixerEffectTypeInfo& GetAudioMixerEffectTypeInfo(AudioMixerEffectType type) noexcept
    {
        return EFFECT_TYPES[static_cast<size_t>(type)];
    }
}
