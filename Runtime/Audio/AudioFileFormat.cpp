#include "pch.h"
#include "Audio/AudioFileFormat.h"

namespace SDEngine::Audio
{
    namespace
    {
        struct ExtensionEntry
        {
            std::string_view extension;
            AudioFileFormat format;
        };

        constexpr std::array<ExtensionEntry, 4> EXTENSIONS = {{
            {".wav", AudioFileFormat::Wav},
            {".ogg", AudioFileFormat::Vorbis},
            {".mp3", AudioFileFormat::Mp3},
            {".flac", AudioFileFormat::Flac},
        }};

        [[nodiscard]] constexpr char ToLowerAscii(char value) noexcept
        {
            return value >= 'A' && value <= 'Z' ? static_cast<char>(value - 'A' + 'a') : value;
        }
    }

    std::optional<AudioFileFormat> FindAudioFileFormat(std::string_view path)
    {
        for (const ExtensionEntry& entry : EXTENSIONS)
        {
            if (path.size() < entry.extension.size())
            {
                continue;
            }
            const std::string_view tail = path.substr(path.size() - entry.extension.size());
            if (std::ranges::equal(tail, entry.extension,
                                   [](char left, char right) { return ToLowerAscii(left) == right; }))
            {
                return entry.format;
            }
        }
        return std::nullopt;
    }
}
