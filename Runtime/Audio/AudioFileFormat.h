#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace SDEngine::Audio
{
    enum class AudioFileFormat : uint8_t
    {
        Wav,
        Vorbis,
        Mp3,
        Flac,
    };

    // 拡張子（.wav、.ogg、.mp3、.flac）から形式を決める。大文字と小文字を区別しない。
    // 4 つの拡張子でなければ std::nullopt。
    [[nodiscard]] std::optional<AudioFileFormat> FindAudioFileFormat(std::string_view path);
}
