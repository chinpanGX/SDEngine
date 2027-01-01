#include "pch.h"
#include "Scene/Audio/AudioOutput.h"

#include <algorithm>
#include <cmath>

#include "Audio/AudioDevice.h"
#include "Audio/AudioEngine.h"
#include "Core/Assert.h"
#include "Core/Log.h"

namespace SDEngine::Scene
{
    AudioOutput::AudioOutput() = default;
    AudioOutput::~AudioOutput() = default;
    AudioOutput::AudioOutput(AudioOutput&&) noexcept = default;
    AudioOutput& AudioOutput::operator=(AudioOutput&&) noexcept = default;

    void AudioOutput::UseDevice(std::unique_ptr<Audio::IAudioDevice> new_device)
    {
        Check(this->engine == nullptr, "AudioEngine を作ったあとに、音の装置を渡した");
        Check(!this->is_capturing, "波形を残しているときは、音の装置を使えない");
        this->device = std::move(new_device);
        this->has_device = this->device != nullptr;
    }

    AudioMixerControl& AudioOutput::GetMixers() noexcept
    {
        return this->mixers;
    }

    bool AudioOutput::HasEngine() const noexcept
    {
        return this->engine != nullptr;
    }

    std::shared_ptr<Audio::AudioEngine> AudioOutput::GetOrCreateEngine()
    {
        if (this->engine == nullptr)
        {
            this->engine = std::make_shared<Audio::AudioEngine>(Audio::AudioEngineDesc{std::move(this->device)});
            if (this->has_device)
            {
                LogInfo("Audio", "音の装置を開く");
                this->engine->OpenDevice();
            }
        }
        return this->engine;
    }

    void AudioOutput::Advance(float unscaled_delta_seconds)
    {
        if (this->engine == nullptr)
        {
            return;
        }
        const double seconds = static_cast<double>(unscaled_delta_seconds);
        if (this->has_device)
        {
            this->engine->Update(seconds);
            return;
        }
        // 終わりは Update
        // の中だけで見える。位置を進めたあとにもう一度呼び、終わった声をこのフレームで見えるようにする。
        if (!this->is_capturing)
        {
            this->engine->Update(seconds);
            this->engine->Update(0.0);
            return;
        }
        this->engine->Update(0.0);
        const double exact_frames =
            std::max(0.0, this->capture_remainder_frames + seconds * static_cast<double>(Audio::OUTPUT_SAMPLE_RATE));
        const double frames = std::round(exact_frames);
        this->capture_remainder_frames = exact_frames - frames;
        this->last_mix.assign(static_cast<size_t>(frames) * Audio::OUTPUT_CHANNEL_COUNT, 0.0f);
        if (!this->last_mix.empty())
        {
            this->engine->Render(this->last_mix);
        }
        this->engine->Update(0.0);
    }

    void AudioOutput::SetMuted(bool muted) noexcept
    {
        this->is_muted = muted;
    }

    bool AudioOutput::IsMuted() const noexcept
    {
        return this->is_muted;
    }

    void AudioOutput::SetCaptureEnabled(bool enabled)
    {
        Check(!enabled || !this->has_device, "音の装置があるときは、波形を残せない");
        this->is_capturing = enabled;
        if (!enabled)
        {
            this->last_mix.clear();
        }
    }

    std::span<const float> AudioOutput::GetLastMix() const noexcept
    {
        return this->last_mix;
    }
}
