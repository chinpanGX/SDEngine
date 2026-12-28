#include "pch.h"
#include "Audio/AudioClipData.h"

#include "Audio/AudioDecoder.h"
#include "Core/Assert.h"

namespace SDEngine::Audio
{
    namespace
    {
        // 1 度に波形へ直す量。
        constexpr uint64_t DECODE_CHUNK_FRAMES = 4096;
        constexpr size_t RIFF_HEADER_SIZE = 8;
        constexpr size_t OGG_PAGE_HEADER_SIZE = 27;
        constexpr size_t OGG_CRC_OFFSET = 22;
        constexpr std::byte OGG_END_OF_STREAM{0x04};
        constexpr std::byte OGG_CONTINUED_PACKET{0x01};
        constexpr size_t OGG_FULL_SEGMENT_SIZE = 255;
        // 識別のヘッダだけを持つ、初めのページの大きさ。ページの頭 27、区切りの表 1、中身 30。
        constexpr size_t OGG_FIRST_PAGE_SIZE = 58;
        // コメントのパケットの頭。種類の 1 バイトと "vorbis"。
        constexpr uint64_t VORBIS_COMMENT_PREFIX_SIZE = 7;
        // 外部のライブラリは、確保する大きさを int で持ち、8 の倍数に切り上げる。
        constexpr uint64_t VORBIS_ALLOCATION_LIMIT = static_cast<uint64_t>(INT32_MAX) - 8;

        [[nodiscard]] bool StartsWith(std::span<const std::byte> bytes, std::string_view tag) noexcept
        {
            return bytes.size() >= tag.size() && std::memcmp(bytes.data(), tag.data(), tag.size()) == 0;
        }

        [[nodiscard]] uint32_t ReadUint32LittleEndian(std::span<const std::byte> bytes, size_t offset) noexcept
        {
            return static_cast<uint32_t>(bytes[offset]) | static_cast<uint32_t>(bytes[offset + 1]) << 8 |
                   static_cast<uint32_t>(bytes[offset + 2]) << 16 | static_cast<uint32_t>(bytes[offset + 3]) << 24;
        }

        // Ogg の CRC。多項式 0x04C11DB7、ビットを逆順にしない、初めの値 0。
        [[nodiscard]] constexpr std::array<uint32_t, 256> MakeOggCrcTable() noexcept
        {
            std::array<uint32_t, 256> table{};
            for (uint32_t index = 0; index < 256; ++index)
            {
                uint32_t value = index << 24;
                for (uint32_t bit = 0; bit < 8; ++bit)
                {
                    value = (value & 0x80000000u) != 0 ? (value << 1) ^ 0x04C11DB7u : value << 1;
                }
                table[index] = value;
            }
            return table;
        }

        constexpr std::array<uint32_t, 256> OGG_CRC_TABLE = MakeOggCrcTable();

        [[nodiscard]] bool IsWavTruncated(std::span<const std::byte> bytes) noexcept
        {
            if (!StartsWith(bytes, "RIFF") || bytes.size() < RIFF_HEADER_SIZE)
            {
                return false;
            }
            const uint32_t riff_size = ReadUint32LittleEndian(bytes, 4);
            // 長さを後から書く道具は、0 か 0xFFFFFFFF を残す。この 2 つは、切れた印にしない。
            if (riff_size == 0 || riff_size == 0xFFFFFFFFu)
            {
                return false;
            }
            // 奇数の長さの最後に、詰め物の 1 バイトを書かない道具がある。
            return static_cast<uint64_t>(riff_size) + RIFF_HEADER_SIZE > static_cast<uint64_t>(bytes.size()) + 1;
        }

        // 全部のページの印、長さ、CRC を確かめる。
        // 先に確かめないと、壊れたファイルを読んだ外部のライブラリが、プロセスごと落ちる。例外では捕まえられない。
        [[nodiscard]] std::optional<AudioClipError> CheckOggPages(std::span<const std::byte> bytes) noexcept
        {
            if (!StartsWith(bytes, "OggS"))
            {
                return AudioClipError::InvalidFormat;
            }
            size_t offset = 0;
            bool has_end_of_stream = false;
            while (offset < bytes.size())
            {
                const std::span<const std::byte> rest = bytes.subspan(offset);
                if (rest.size() < OGG_PAGE_HEADER_SIZE || !StartsWith(rest, "OggS"))
                {
                    return AudioClipError::Truncated;
                }
                const size_t segment_count = static_cast<size_t>(rest[OGG_PAGE_HEADER_SIZE - 1]);
                size_t page_size = OGG_PAGE_HEADER_SIZE + segment_count;
                if (rest.size() < page_size)
                {
                    return AudioClipError::Truncated;
                }
                for (size_t segment = 0; segment < segment_count; ++segment)
                {
                    page_size += static_cast<size_t>(rest[OGG_PAGE_HEADER_SIZE + segment]);
                }
                if (rest.size() < page_size)
                {
                    return AudioClipError::Truncated;
                }

                uint32_t crc = 0;
                for (size_t index = 0; index < page_size; ++index)
                {
                    // CRC は、CRC の欄を 0 として計算してある。
                    const bool is_crc_field = index >= OGG_CRC_OFFSET && index < OGG_CRC_OFFSET + 4;
                    const uint32_t value = is_crc_field ? 0u : static_cast<uint32_t>(rest[index]);
                    crc = (crc << 8) ^ OGG_CRC_TABLE[((crc >> 24) ^ value) & 0xFFu];
                }
                if (crc != ReadUint32LittleEndian(rest, OGG_CRC_OFFSET))
                {
                    return AudioClipError::Truncated;
                }
                has_end_of_stream = (rest[5] & OGG_END_OF_STREAM) != std::byte{0};
                offset += page_size;
            }
            // ページの境目でちょうど切れたファイルは、終わりの印が無い。
            return has_end_of_stream ? std::nullopt : std::optional(AudioClipError::Truncated);
        }

        // コメントのパケット（2 つ目のパケット）の、数と長さを確かめる。
        // 外部のライブラリは、この数と長さを確かめずにメモリを確保して書く。パケットより大きい値は、
        // 確保した範囲の外への書き込みになる。CRC は、細工したファイルでも正しく作れるので、守りにならない。
        // CheckOggPages を通ったバイト列だけを渡すこと。ページの長さは、ここでは確かめ直さない。
        [[nodiscard]] std::optional<AudioClipError> CheckVorbisCommentHeader(std::span<const std::byte> bytes) noexcept
        {
            // 外部のライブラリは、初めのページをこの形と決めて読み、その次からコメントのパケットを読む。
            if (bytes.size() <= OGG_FIRST_PAGE_SIZE || bytes[OGG_PAGE_HEADER_SIZE - 1] != std::byte{1} ||
                bytes[OGG_PAGE_HEADER_SIZE] != std::byte{30})
            {
                return AudioClipError::InvalidFormat;
            }

            uint64_t packet_size = 0;
            std::span<const std::byte> first_part;
            size_t offset = OGG_FIRST_PAGE_SIZE;
            bool is_first_page = true;
            bool has_packet_end = false;
            while (!has_packet_end)
            {
                if (offset >= bytes.size())
                {
                    return AudioClipError::Truncated;
                }
                const std::span<const std::byte> page = bytes.subspan(offset);
                const size_t segment_count = static_cast<size_t>(page[OGG_PAGE_HEADER_SIZE - 1]);
                const bool is_continued = (page[5] & OGG_CONTINUED_PACKET) != std::byte{0};
                // 版が 0 でないページ、区切りの無いページ、続きの印の無いページでは、外部のライブラリが
                // パケットをここより短く読む。同じ長さに読めるファイルだけを通す。
                if (page[4] != std::byte{0} || segment_count == 0 || (!is_first_page && !is_continued))
                {
                    return AudioClipError::InvalidFormat;
                }
                size_t page_packet_size = 0;
                for (size_t segment = 0; segment < segment_count && !has_packet_end; ++segment)
                {
                    const size_t segment_size = static_cast<size_t>(page[OGG_PAGE_HEADER_SIZE + segment]);
                    page_packet_size += segment_size;
                    has_packet_end = segment_size < OGG_FULL_SEGMENT_SIZE;
                }
                if (is_first_page)
                {
                    first_part = page.subspan(OGG_PAGE_HEADER_SIZE + segment_count, page_packet_size);
                }
                packet_size += page_packet_size;
                offset += OGG_PAGE_HEADER_SIZE + segment_count + page_packet_size;
                is_first_page = false;
            }

            uint64_t position = VORBIS_COMMENT_PREFIX_SIZE;
            // 長さの欄は、パケットの初めのページに全部あるものだけを通す。コメントの中身は、次のページに続いてよい。
            // 外部のライブラリは、ファイルを少しずつ受け取り、そのたびに頭から読み直す。次のページがまだ
            // 届いていないときに欄を読むと、負の長さになって確保に失敗し、値を入れていないポインタを解放する。
            const auto read_length = [&]() noexcept -> std::optional<uint32_t> {
                if (position + 4 > first_part.size())
                {
                    return std::nullopt;
                }
                const uint32_t value = ReadUint32LittleEndian(first_part, static_cast<size_t>(position));
                position += 4;
                return value;
            };
            // 長さは、パケットの残りと、外部のライブラリが確保できる大きさの、小さいほうまで。
            const auto fits = [&](uint64_t size) noexcept {
                return size <= std::min(packet_size - position, VORBIS_ALLOCATION_LIMIT);
            };

            const std::optional<uint32_t> vendor_size = read_length();
            if (!vendor_size || !fits(*vendor_size))
            {
                return AudioClipError::InvalidFormat;
            }
            position += *vendor_size;

            const std::optional<uint32_t> comment_count = read_length();
            // どのコメントにも、長さの欄の 4 バイトが要る。外部のライブラリは、数だけポインタの配列を確保する。
            if (!comment_count || !fits(uint64_t{*comment_count} * 4) ||
                uint64_t{*comment_count} * sizeof(void*) > VORBIS_ALLOCATION_LIMIT)
            {
                return AudioClipError::InvalidFormat;
            }
            for (uint32_t index = 0; index < *comment_count; ++index)
            {
                const std::optional<uint32_t> comment_size = read_length();
                if (!comment_size || !fits(*comment_size))
                {
                    return AudioClipError::InvalidFormat;
                }
                position += *comment_size;
            }
            return std::nullopt;
        }
    }

    namespace
    {
        // 少しずつ読む音の点を作るための、1 つの値にまとめるフレーム数。
        constexpr uint32_t PEAK_BLOCK_FRAMES = 64;

        // 1 フレームの、全チャンネルの絶対値の最大。数でない値は、比べると偽になるので飛ばされる。
        float FramePeak(const float* frame, uint32_t channel_count)
        {
            float peak = 0.0f;
            for (uint32_t channel = 0; channel < channel_count; ++channel)
            {
                const float value = std::abs(frame[channel]);
                if (value > peak)
                {
                    peak = value;
                }
            }
            return peak;
        }

        // count 個の並びを AUDIO_PEAK_COUNT の区間に分け、区間ごとの最大を取る。count が区間の数より
        // 少なくても、どの区間も 1 個は見る。
        template <typename ValueAt> std::array<float, AUDIO_PEAK_COUNT> BuildPeaks(uint64_t count, ValueAt&& value_at)
        {
            std::array<float, AUDIO_PEAK_COUNT> peaks{};
            if (count == 0)
            {
                return peaks;
            }
            for (uint64_t index = 0; index < AUDIO_PEAK_COUNT; ++index)
            {
                const uint64_t begin = index * count / AUDIO_PEAK_COUNT;
                const uint64_t end = std::max(begin + 1, (index + 1) * count / AUDIO_PEAK_COUNT);
                float peak = 0.0f;
                for (uint64_t position = begin; position < end; ++position)
                {
                    const float value = value_at(position);
                    if (value > peak)
                    {
                        peak = value;
                    }
                }
                peaks[index] = std::min(peak, 1.0f);
            }
            return peaks;
        }

        std::array<float, AUDIO_PEAK_COUNT> BuildSamplePeaks(std::span<const float> samples, uint32_t channel_count)
        {
            return BuildPeaks(samples.size() / channel_count, [&](uint64_t frame) {
                return FramePeak(samples.data() + frame * channel_count, channel_count);
            });
        }
    }

    std::string_view DescribeAudioClipError(AudioClipError error)
    {
        switch (error)
        {
        case AudioClipError::Empty:
            return "ファイルが空";
        case AudioClipError::InvalidFormat:
            return "中身が拡張子の形式でない";
        case AudioClipError::Truncated:
            return "ファイルが途中で切れているか、壊れている";
        case AudioClipError::TooManyChannels:
            return "チャンネルが 3 つ以上ある";
        case AudioClipError::Unreadable:
            return "ファイルを開けない、または読めない";
        }
        return "分からないエラー";
    }

    std::shared_ptr<const AudioClipData> AudioClipData::CreateFromSamples(std::vector<float> samples,
                                                                          uint32_t channel_count, uint32_t sample_rate)
    {
        Check(channel_count == 1 || channel_count == 2, "An audio clip must have one or two channels");
        Check(sample_rate != 0, "An audio clip must have a sample rate");
        Check(!samples.empty(), "An audio clip must have samples");
        Check(samples.size() % channel_count == 0, "An audio clip must have the same frame count in every channel");
        // コンストラクタを外に出さないので、std::make_shared は使えない。
        std::shared_ptr<AudioClipData> clip(new AudioClipData());
        clip->frame_count = static_cast<uint64_t>(samples.size()) / channel_count;
        clip->samples = std::move(samples);
        clip->channel_count = channel_count;
        clip->sample_rate = sample_rate;
        clip->peaks = BuildSamplePeaks(clip->samples, channel_count);
        return clip;
    }

    Result<std::shared_ptr<const AudioClipData>, AudioClipError> AudioClipData::Load(std::vector<std::byte> bytes,
                                                                                     const AudioClipLoadDesc& desc)
    {
        if (bytes.empty())
        {
            return std::unexpected(AudioClipError::Empty);
        }
        // 切れた WAV は、開くと、残った分の長さの音として読めてしまう。
        if (desc.format == AudioFileFormat::Wav && IsWavTruncated(bytes))
        {
            return std::unexpected(AudioClipError::Truncated);
        }
        if (desc.format == AudioFileFormat::Vorbis)
        {
            if (const std::optional<AudioClipError> error = CheckOggPages(bytes))
            {
                return std::unexpected(*error);
            }
            if (const std::optional<AudioClipError> error = CheckVorbisCommentHeader(bytes))
            {
                return std::unexpected(*error);
            }
        }

        std::vector<float> samples;
        uint64_t frame_count = 0;
        uint32_t channel_count = 0;
        uint32_t sample_rate = 0;
        bool is_streaming = false;
        // 長い音かどうかは読み終わるまで分からないので、初めからためる。もう 1 回は読まない。
        std::vector<float> block_peaks;
        float block_peak = 0.0f;
        uint32_t block_fill = 0;
        {
            auto decoder = AudioDecoder::Open(bytes, desc.format);
            if (!decoder)
            {
                return std::unexpected(decoder.error());
            }
            channel_count = (*decoder)->GetChannelCount();
            sample_rate = (*decoder)->GetSampleRate();
            const double threshold_frames = desc.streaming_threshold_seconds * sample_rate;

            std::vector<float> chunk(DECODE_CHUNK_FRAMES * channel_count);
            for (;;)
            {
                const uint64_t frames_read = (*decoder)->Read(chunk);
                frame_count += frames_read;
                for (uint64_t frame = 0; frame < frames_read; ++frame)
                {
                    block_peak = std::max(block_peak, FramePeak(chunk.data() + frame * channel_count, channel_count));
                    if (++block_fill == PEAK_BLOCK_FRAMES)
                    {
                        block_peaks.push_back(block_peak);
                        block_peak = 0.0f;
                        block_fill = 0;
                    }
                }
                // 長い音は、数えるだけにする。波形は、鳴らすときに少しずつ作る。
                if (static_cast<double>(frame_count) >= threshold_frames)
                {
                    is_streaming = true;
                    samples = {};
                }
                else
                {
                    samples.insert(samples.end(), chunk.begin(),
                                   chunk.begin() + static_cast<std::ptrdiff_t>(frames_read * channel_count));
                }
                if (frames_read < DECODE_CHUNK_FRAMES)
                {
                    break;
                }
            }

            const uint64_t written_frame_count = (*decoder)->GetWrittenFrameCount();
            // FLAC の長さ 0 は「不明」を表す正しい値なので、比べない。
            const bool has_unknown_length = desc.format == AudioFileFormat::Flac && written_frame_count == 0;
            if (frame_count == 0 || (!has_unknown_length && frame_count != written_frame_count))
            {
                return std::unexpected(AudioClipError::Truncated);
            }
        }

        std::shared_ptr<AudioClipData> clip(new AudioClipData());
        clip->frame_count = frame_count;
        clip->channel_count = channel_count;
        clip->sample_rate = sample_rate;
        clip->file_format = desc.format;
        if (is_streaming)
        {
            if (block_fill > 0)
            {
                block_peaks.push_back(block_peak);
            }
            clip->encoded_bytes = std::move(bytes);
            clip->peaks = BuildPeaks(block_peaks.size(), [&](uint64_t block) { return block_peaks[block]; });
        }
        else
        {
            samples.shrink_to_fit();
            clip->samples = std::move(samples);
            clip->peaks = BuildSamplePeaks(clip->samples, channel_count);
        }
        return clip;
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
        return this->frame_count;
    }

    double AudioClipData::GetLengthSeconds() const noexcept
    {
        return static_cast<double>(this->frame_count) / this->sample_rate;
    }

    bool AudioClipData::IsStreaming() const noexcept
    {
        return !this->encoded_bytes.empty();
    }

    std::span<const std::byte> AudioClipData::GetEncodedBytes() const noexcept
    {
        return this->encoded_bytes;
    }

    AudioFileFormat AudioClipData::GetFileFormat() const noexcept
    {
        return this->file_format;
    }

    std::span<const float> AudioClipData::GetPeaks() const noexcept
    {
        return this->peaks;
    }
}
