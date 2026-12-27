#include "pch.h"
#include "Audio/AudioClipData.h"

#include "Core/Assert.h"

namespace SDEngine::Audio
{
    std::shared_ptr<const AudioClipData> AudioClipData::CreateFromSamples(std::vector<float> samples,
                                                                          uint32_t channel_count, uint32_t sample_rate)
    {
        Check(channel_count == 1 || channel_count == 2, "An audio clip must have one or two channels");
        Check(sample_rate != 0, "An audio clip must have a sample rate");
        Check(!samples.empty(), "An audio clip must have samples");
        Check(samples.size() % channel_count == 0, "An audio clip must have the same frame count in every channel");
        // コンストラクタを外に出さないので、std::make_shared は使えない。
        return std::shared_ptr<const AudioClipData>(new AudioClipData(std::move(samples), channel_count, sample_rate));
    }

    AudioClipData::AudioClipData(std::vector<float> clip_samples, uint32_t clip_channel_count,
                                 uint32_t clip_sample_rate) noexcept
        : samples(std::move(clip_samples)), channel_count(clip_channel_count), sample_rate(clip_sample_rate)
    {
    }

    std::span<const float> AudioClipData::GetSamples() const noexcept
    {
        return this->samples;
    }

    uint32_t AudioClipData::GetChannelCount() const noexcept
    {
        return this->channel_count;
    }

    uint32_t AudioClipData::GetSampleRate() const noexcept
    {
        return this->sample_rate;
    }

    uint64_t AudioClipData::GetFrameCount() const noexcept
    {
        return static_cast<uint64_t>(this->samples.size()) / this->channel_count;
    }

    double AudioClipData::GetLengthSeconds() const noexcept
    {
        return static_cast<double>(this->GetFrameCount()) / this->sample_rate;
    }
}
