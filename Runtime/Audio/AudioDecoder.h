#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

#include "Audio/AudioClipData.h"
#include "Audio/AudioFileFormat.h"
#include "Core/Result.h"

namespace SDEngine::Audio
{
    // ファイルのバイト列を、-1〜1 の波形に直す。Runtime/Audio の外からは使わない。
    // 同時に 1 つのスレッドだけで使う。bytes は、このオブジェクトより長く生きる。
    class AudioDecoder
    {
      public:
        // 失敗は InvalidFormat か TooManyChannels。
        [[nodiscard]] static Result<std::unique_ptr<AudioDecoder>, AudioClipError> Open(
            std::span<const std::byte> bytes, AudioFileFormat format);
        ~AudioDecoder();

        AudioDecoder(const AudioDecoder&) = delete;
        AudioDecoder& operator=(const AudioDecoder&) = delete;

        [[nodiscard]] uint32_t GetChannelCount() const noexcept;
        [[nodiscard]] uint32_t GetSampleRate() const noexcept;
        // ファイルに書いてある長さ。分からなければ 0。
        [[nodiscard]] uint64_t GetWrittenFrameCount() const noexcept;
        // 読めたフレーム数を返す。頼んだ数より少なければ、終わりか、読めなかった。
        [[nodiscard]] uint64_t Read(std::span<float> interleaved) noexcept;
        [[nodiscard]] bool Seek(uint64_t frame) noexcept;

      private:
        struct Implementation;

        AudioDecoder() noexcept;

        // 外部の音のライブラリの型を、ヘッダに出さない。
        std::unique_ptr<Implementation> implementation;
        AudioFileFormat format = AudioFileFormat::Wav;
        uint32_t channel_count = 0;
        uint32_t sample_rate = 0;
        uint64_t written_frame_count = 0;
    };
}
