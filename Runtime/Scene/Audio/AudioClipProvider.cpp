#include "pch.h"
#include "Scene/Audio/AudioClipProvider.h"

namespace SDEngine::Scene
{
    namespace
    {
        IAudioClipProvider* audio_clip_provider = nullptr;
    }

    void SetAudioClipProvider(IAudioClipProvider* provider) noexcept
    {
        audio_clip_provider = provider;
    }

    IAudioClipProvider* GetAudioClipProvider() noexcept
    {
        return audio_clip_provider;
    }
}
