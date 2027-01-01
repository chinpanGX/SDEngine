#pragma once

#include <cstdint>
#include <span>
#include <string_view>

namespace SDEngine::Asset
{
    // Audio Mixer のグループに足せる加工の種類。
    enum class AudioMixerEffectType : uint8_t
    {
        LowPass,
        HighPass,
        Echo,
        Reverb,
    };

    struct AudioMixerParameterInfo
    {
        // ファイルの中の m_ParameterName。
        std::string_view name;
        float default_value = 0.0f;
    };

    struct AudioMixerEffectTypeInfo
    {
        AudioMixerEffectType type = AudioMixerEffectType::LowPass;
        // ファイルの中の m_EffectName。
        std::string_view name;
        // 値を並べる順。エディタの表（AudioMixerEffectTypes.cs）の、画面に出す項目と同じにする。
        std::span<const AudioMixerParameterInfo> parameters;
    };

    // 全部の種類。AudioMixerEffectType の値の順。
    [[nodiscard]] std::span<const AudioMixerEffectTypeInfo> GetAudioMixerEffectTypes() noexcept;

    // 知らない名前では nullptr。
    [[nodiscard]] const AudioMixerEffectTypeInfo* FindAudioMixerEffectType(std::string_view name) noexcept;

    [[nodiscard]] const AudioMixerEffectTypeInfo& GetAudioMixerEffectTypeInfo(AudioMixerEffectType type) noexcept;
}
