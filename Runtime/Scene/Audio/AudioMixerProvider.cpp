#include "pch.h"
#include "Scene/Audio/AudioMixerProvider.h"

namespace SDEngine::Scene
{
    namespace
    {
        IAudioMixerProvider* audio_mixer_provider = nullptr;
    }

    void SetAudioMixerProvider(IAudioMixerProvider* provider) noexcept
    {
        audio_mixer_provider = provider;
    }

    IAudioMixerProvider* GetAudioMixerProvider() noexcept
    {
        return audio_mixer_provider;
    }
}
