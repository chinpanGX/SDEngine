#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

#include "Audio/AudioFileFormat.h"
#include "Core/Result.h"

namespace SDEngine::Audio
{
    // Unreadable は、ファイルを開けない、または読めないとき。ファイルを読む側が使う。Load は返さない。
    enum class AudioClipError : uint8_t
    {
        Empty,
        InvalidFormat,
        Truncated,
        TooManyChannels,
        Unreadable,
    };

    [[nodiscard]] std::string_view DescribeAudioClipError(AudioClipError error);

    struct AudioClipLoadDesc
    {
        AudioFileFormat format = AudioFileFormat::Wav;
        // この長さ以上の音は、波形に直さずに持ち、鳴らすときに少しずつ読む。
        double streaming_threshold_seconds = 10.0;
    };

    // 波形の点の数。音の長さに関わらない。
    inline constexpr size_t AUDIO_PEAK_COUNT = 256;

    // 波形。作ったあとは変わらないので、どのスレッドからも読める。
    class AudioClipData
    {
      public:
        // samples は、チャンネルを交互に並べた -1〜1 の値。channel_count は 1 か 2。
        [[nodiscard]] static std::shared_ptr<const AudioClipData> CreateFromSamples(std::vector<float> samples,
                                                                                    uint32_t channel_count,
                                                                                    uint32_t sample_rate);

        // ファイルのバイト列から作る。全部を 1 回読んで確かめるので、長い音では時間がかかる。
        // メインスレッドを止めないよう、ワーカーで呼ぶ。モノラルとステレオだけを読む。
        [[nodiscard]] static Result<std::shared_ptr<const AudioClipData>, AudioClipError> Load(
            std::vector<std::byte> bytes, const AudioClipLoadDesc& desc);

        // 少しずつ読む音では空。
        [[nodiscard]] std::span<const float> GetSamples() const noexcept;
        [[nodiscard]] uint32_t GetChannelCount() const noexcept;
        [[nodiscard]] uint32_t GetSampleRate() const noexcept;
        [[nodiscard]] uint64_t GetFrameCount() const noexcept;
        [[nodiscard]] double GetLengthSeconds() const noexcept;

        // 真なら、波形を持たない。鳴らす声ごとに、ファイルのバイト列から少しずつ読む。
        [[nodiscard]] bool IsStreaming() const noexcept;
        // 少しずつ読む音の、ファイルのバイト列と形式。波形で持つ音では、バイト列は空。
        [[nodiscard]] std::span<const std::byte> GetEncodedBytes() const noexcept;
        [[nodiscard]] AudioFileFormat GetFileFormat() const noexcept;
        // 波形を描くための点。いつも AUDIO_PEAK_COUNT 個。音を同じ長さの区間に分けた、区間ごとの、
        // 全チャンネルの絶対値の最大（0〜1）。少しずつ読む音では、区間の境が 64 フレームまでずれる。
        [[nodiscard]] std::span<const float> GetPeaks() const noexcept;

      private:
        AudioClipData() noexcept = default;

        std::vector<float> samples;
        std::vector<std::byte> encoded_bytes;
        std::array<float, AUDIO_PEAK_COUNT> peaks{};
        uint64_t frame_count = 0;
        uint32_t channel_count = 0;
        uint32_t sample_rate = 0;
        AudioFileFormat file_format = AudioFileFormat::Wav;
    };
}
