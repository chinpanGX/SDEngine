#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace SDEngine::Audio
{
    // 波形。作ったあとは変わらないので、どのスレッドからも読める。
    class AudioClipData
    {
      public:
        // samples は、チャンネルを交互に並べた -1〜1 の値。channel_count は 1 か 2。
        [[nodiscard]] static std::shared_ptr<const AudioClipData> CreateFromSamples(std::vector<float> samples,
                                                                                    uint32_t channel_count,
                                                                                    uint32_t sample_rate);

        [[nodiscard]] std::span<const float> GetSamples() const noexcept;
        [[nodiscard]] uint32_t GetChannelCount() const noexcept;
        [[nodiscard]] uint32_t GetSampleRate() const noexcept;
        [[nodiscard]] uint64_t GetFrameCount() const noexcept;
        [[nodiscard]] double GetLengthSeconds() const noexcept;

      private:
        AudioClipData(std::vector<float> clip_samples, uint32_t clip_channel_count, uint32_t clip_sample_rate) noexcept;

        std::vector<float> samples;
        uint32_t channel_count = 0;
        uint32_t sample_rate = 0;
    };
}
