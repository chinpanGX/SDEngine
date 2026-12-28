#include "Audio/AudioFileTestSupport.h"

namespace
{
    using namespace SDEngine::Tests::Audio;

    [[nodiscard]] std::vector<float> MakeSineSamples(uint32_t sample_rate, uint32_t frame_count)
    {
        std::vector<float> samples(frame_count);
        for (uint32_t i = 0; i < frame_count; ++i)
        {
            samples[i] = static_cast<float>(0.5 * std::sin(2.0 * std::numbers::pi * 440.0 * i / sample_rate));
        }
        return samples;
    }

    [[nodiscard]] AudioClipError LoadError(std::vector<std::byte> bytes, AudioFileFormat format)
    {
        const auto clip = AudioClipData::Load(std::move(bytes), AudioClipLoadDesc{.format = format});
        REQUIRE_FALSE(clip.has_value());
        return clip.error();
    }

    [[nodiscard]] std::vector<std::byte> TakeHead(const std::vector<std::byte>& bytes, size_t percent)
    {
        return std::vector<std::byte>(bytes.begin(),
                                      bytes.begin() + static_cast<std::ptrdiff_t>(bytes.size() * percent / 100));
    }

    // Ogg のページの CRC。多項式 0x04C11DB7、ビットを逆順にしない、初めの値 0。
    [[nodiscard]] uint32_t OggCrc(std::span<const std::byte> bytes)
    {
        uint32_t crc = 0;
        for (const std::byte value : bytes)
        {
            crc ^= static_cast<uint32_t>(value) << 24;
            for (uint32_t bit = 0; bit < 8; ++bit)
            {
                crc = (crc & 0x80000000u) != 0 ? (crc << 1) ^ 0x04C11DB7u : crc << 1;
            }
        }
        return crc;
    }

    constexpr size_t OGG_HEADER_SIZE = 27;
    constexpr size_t OGG_FLAGS_OFFSET = 5;
    constexpr size_t OGG_CRC_OFFSET = 22;
    constexpr size_t OGG_SEGMENT_COUNT_OFFSET = 26;
    constexpr size_t OGG_MAX_SEGMENTS = 255;
    constexpr size_t OGG_FULL_SEGMENT = 255;
    // 見本の初めのページ（識別のヘッダ）の大きさ。
    constexpr size_t OGG_FIRST_PAGE_SIZE = 58;
    constexpr std::byte OGG_CONTINUED{0x01};

    // header の 27 バイトを写して、1 ページを足す。CRC は、足したページに合わせて計算する。
    void AppendOggPage(std::vector<std::byte>& file, std::span<const std::byte> header, std::byte flags,
                       std::span<const std::byte> segments, std::span<const std::byte> body)
    {
        const size_t start = file.size();
        file.insert(file.end(), header.begin(), header.begin() + OGG_HEADER_SIZE);
        file[start + OGG_FLAGS_OFFSET] = flags;
        file[start + OGG_SEGMENT_COUNT_OFFSET] = static_cast<std::byte>(segments.size());
        WriteUint32(file, start + OGG_CRC_OFFSET, 0);
        file.insert(file.end(), segments.begin(), segments.end());
        file.insert(file.end(), body.begin(), body.end());
        WriteUint32(file, start + OGG_CRC_OFFSET, OggCrc(std::span(file).subspan(start)));
    }

    // 見本の OGG の、コメントのパケットだけを入れ替える。どのページの CRC も正しい。
    // 見本は、2 つ目のページに、コメントのパケットと設定のパケットが並ぶ。設定のパケットは、新しいページに分ける。
    [[nodiscard]] std::vector<std::byte> ReplaceCommentPacket(std::span<const std::byte> sample,
                                                              std::span<const std::byte> packet)
    {
        const std::span<const std::byte> page = sample.subspan(OGG_FIRST_PAGE_SIZE);
        const size_t segment_count = static_cast<size_t>(page[OGG_SEGMENT_COUNT_OFFSET]);
        const std::span<const std::byte> segments = page.subspan(OGG_HEADER_SIZE, segment_count);
        size_t body_size = 0;
        for (const std::byte segment : segments)
        {
            body_size += static_cast<size_t>(segment);
        }
        size_t old_segment_count = 0;
        size_t old_packet_size = 0;
        for (bool ended = false; !ended; ++old_segment_count)
        {
            const size_t segment_size = static_cast<size_t>(segments[old_segment_count]);
            old_packet_size += segment_size;
            ended = segment_size < OGG_FULL_SEGMENT;
        }
        const std::span<const std::byte> body = page.subspan(OGG_HEADER_SIZE + segment_count, body_size);

        std::vector<std::byte> lacing(packet.size() / OGG_FULL_SEGMENT, std::byte{0xFF});
        lacing.push_back(static_cast<std::byte>(packet.size() % OGG_FULL_SEGMENT));

        std::vector<std::byte> file(sample.begin(), sample.begin() + OGG_FIRST_PAGE_SIZE);
        size_t packet_offset = 0;
        for (size_t first = 0; first < lacing.size(); first += OGG_MAX_SEGMENTS)
        {
            const std::span<const std::byte> page_segments =
                std::span(lacing).subspan(first, std::min(OGG_MAX_SEGMENTS, lacing.size() - first));
            size_t page_size = 0;
            for (const std::byte segment : page_segments)
            {
                page_size += static_cast<size_t>(segment);
            }
            AppendOggPage(file, page, first == 0 ? std::byte{0} : OGG_CONTINUED, page_segments,
                          packet.subspan(packet_offset, page_size));
            packet_offset += page_size;
        }
        AppendOggPage(file, page, std::byte{0}, segments.subspan(old_segment_count), body.subspan(old_packet_size));
        const std::span<const std::byte> rest = page.subspan(OGG_HEADER_SIZE + segment_count + body_size);
        file.insert(file.end(), rest.begin(), rest.end());
        return file;
    }

    void AppendUint32(std::vector<std::byte>& bytes, uint32_t value)
    {
        bytes.resize(bytes.size() + 4);
        WriteUint32(bytes, bytes.size() - 4, value);
    }

    void AppendFill(std::vector<std::byte>& bytes, size_t count)
    {
        bytes.insert(bytes.end(), count, std::byte{'a'});
    }

    // コメントのパケットの頭。種類の 1 バイトと "vorbis"。
    [[nodiscard]] std::vector<std::byte> MakeCommentPacketHead()
    {
        std::vector<std::byte> packet{std::byte{0x03}};
        for (const char value : std::string_view("vorbis"))
        {
            packet.push_back(static_cast<std::byte>(value));
        }
        return packet;
    }

    // 1 ページに入らない長さ。
    constexpr uint32_t LONG_COMMENT_SIZE = 70000;
    constexpr std::byte VORBIS_FRAMING{0x01};

    // 0.2〜0.8 秒の、1 つのチャンネルの最大値。
    [[nodiscard]] float PeakInMiddle(const AudioClipData& clip, uint32_t channel)
    {
        const std::span<const float> samples = clip.GetSamples();
        const uint32_t channel_count = clip.GetChannelCount();
        float peak = 0.0f;
        for (uint64_t frame = clip.GetSampleRate() / 5; frame < clip.GetSampleRate() * 4ull / 5; ++frame)
        {
            peak = std::max(peak, std::abs(samples[frame * channel_count + channel]));
        }
        return peak;
    }

    TEST_CASE("audio clip: the four formats are decoded")
    {
        for (const SampleFile& sample : MONO_SAMPLES)
        {
            CAPTURE(sample.name);
            const auto clip = LoadClip(ReadAudioSample(sample.name), sample.format);
            CHECK(clip->GetChannelCount() == 1);
            CHECK(clip->GetSampleRate() == SAMPLE_RATE);
            CHECK(std::abs(clip->GetLengthSeconds() - 1.0) <= 0.05);
            CHECK_FALSE(clip->IsStreaming());
            CHECK(CountRisingCrossings(clip->GetSamples(), 1) / clip->GetLengthSeconds() ==
                  doctest::Approx(440.0).epsilon(0.01));
            CHECK(std::abs(PeakInMiddle(*clip, 0) - 0.5f) <= 0.03f);
        }
        for (const SampleFile& sample : STEREO_SAMPLES)
        {
            CAPTURE(sample.name);
            const auto clip = LoadClip(ReadAudioSample(sample.name), sample.format);
            CHECK(clip->GetChannelCount() == 2);
            CHECK(clip->GetSampleRate() == SAMPLE_RATE);
            CHECK(std::abs(clip->GetLengthSeconds() - 1.0) <= 0.05);
            CHECK_FALSE(clip->IsStreaming());
            CHECK(CountRisingCrossings(clip->GetSamples(), 2) / clip->GetLengthSeconds() ==
                  doctest::Approx(440.0).epsilon(0.01));
            CHECK(std::abs(PeakInMiddle(*clip, 0) - 0.5f) <= 0.03f);
            CHECK(std::abs(PeakInMiddle(*clip, 1) - 0.25f) <= 0.03f);
        }
    }

    TEST_CASE("audio clip: 44100 Hz plays for one second")
    {
        const auto clip = LoadClip(MakeWavBytes(MakeSineSamples(44100, 44100), 1, 44100), AudioFileFormat::Wav);
        REQUIRE(clip->GetSampleRate() == 44100);

        AudioEngine engine{AudioEngineDesc{}};
        const VoiceId voice = Play(engine, clip);
        const std::vector<float> output = RenderUntilFinished(engine, voice, SAMPLE_RATE * 2);

        const int64_t frame_count = static_cast<int64_t>(output.size() / 2);
        CHECK(std::abs(frame_count - static_cast<int64_t>(SAMPLE_RATE)) <= 480);
        REQUIRE(frame_count >= 24000);
        const int64_t crossings = CountRisingCrossings(std::span<const float>(output).first(24000 * 2), 2);
        CHECK(std::abs(crossings - 220) <= 3);
    }

    TEST_CASE("audio clip: the length chooses streaming")
    {
        const auto shorter =
            LoadClip(MakeWavBytes(std::vector<float>(479520, 0.5f), 1, SAMPLE_RATE), AudioFileFormat::Wav);
        const auto longer =
            LoadClip(MakeWavBytes(std::vector<float>(480000, 0.5f), 1, SAMPLE_RATE), AudioFileFormat::Wav);

        CHECK_FALSE(shorter->IsStreaming());
        CHECK(shorter->GetLengthSeconds() == doctest::Approx(9.99).epsilon(0.0001));
        CHECK(shorter->GetSamples().size() == 479520);
        CHECK(shorter->GetEncodedBytes().empty());

        CHECK(longer->IsStreaming());
        CHECK(longer->GetLengthSeconds() == doctest::Approx(10.0).epsilon(0.0001));
        CHECK(longer->GetSamples().empty());
        CHECK_FALSE(longer->GetEncodedBytes().empty());
        CHECK(longer->GetFileFormat() == AudioFileFormat::Wav);
    }

    TEST_CASE("audio clip: broken bytes report their reason")
    {
        SUBCASE("an empty file")
        {
            for (const SampleFile& sample : MONO_SAMPLES)
            {
                CHECK(LoadError({}, sample.format) == AudioClipError::Empty);
            }
        }

        SUBCASE("a truncated file")
        {
            for (const SampleFile& sample : MONO_SAMPLES)
            {
                CAPTURE(sample.name);
                const std::vector<std::byte> bytes = ReadAudioSample(sample.name);
                CHECK(LoadError(TakeHead(bytes, 50), sample.format) == AudioClipError::Truncated);
                CHECK(LoadError(TakeHead(bytes, 90), sample.format) == AudioClipError::Truncated);
            }
        }

        SUBCASE("an OGG file with one changed byte")
        {
            std::vector<std::byte> bytes = ReadAudioSample("sine440_mono.ogg");
            bytes[bytes.size() / 2] ^= std::byte{0xFF};
            CHECK(LoadError(std::move(bytes), AudioFileFormat::Vorbis) == AudioClipError::Truncated);
        }

        SUBCASE("content that differs from the extension")
        {
            CHECK(LoadError(ReadAudioSample("sine440_mono.mp3"), AudioFileFormat::Vorbis) ==
                  AudioClipError::InvalidFormat);
            CHECK(LoadError(ReadAudioSample("sine440_mono.wav"), AudioFileFormat::Mp3) ==
                  AudioClipError::InvalidFormat);
            const std::string_view text = "This is a text file, not an audio file.\n";
            std::vector<std::byte> text_bytes(text.size());
            std::ranges::transform(text, text_bytes.begin(), [](char value) { return static_cast<std::byte>(value); });
            CHECK(LoadError(std::move(text_bytes), AudioFileFormat::Flac) == AudioClipError::InvalidFormat);
        }

        SUBCASE("three channels")
        {
            CHECK(LoadError(MakeWavBytes(std::vector<float>(SAMPLE_RATE * 3, 0.25f), 3, SAMPLE_RATE),
                            AudioFileFormat::Wav) == AudioClipError::TooManyChannels);
        }
    }

    TEST_CASE("audio clip: an OGG comment header is checked before decoding")
    {
        const std::vector<std::byte> sample = ReadAudioSample("sine440_mono.ogg");
        const auto expected = LoadClip(sample, AudioFileFormat::Vorbis);
        std::vector<std::byte> packet = MakeCommentPacketHead();

        SUBCASE("a well-formed header in one page is read")
        {
            AppendUint32(packet, 4);
            AppendFill(packet, 4);
            AppendUint32(packet, 2);
            AppendUint32(packet, 5);
            AppendFill(packet, 5);
            AppendUint32(packet, 0);
            packet.push_back(VORBIS_FRAMING);
            const auto clip = LoadClip(ReplaceCommentPacket(sample, packet), AudioFileFormat::Vorbis);
            REQUIRE(clip->GetFrameCount() == expected->GetFrameCount());
            CHECK(MaxDifference(clip->GetSamples(), expected->GetSamples()) == 0.0f);
        }

        SUBCASE("a well-formed header over several pages is read")
        {
            AppendUint32(packet, 4);
            AppendFill(packet, 4);
            AppendUint32(packet, 1);
            AppendUint32(packet, LONG_COMMENT_SIZE);
            AppendFill(packet, LONG_COMMENT_SIZE);
            packet.push_back(VORBIS_FRAMING);
            const auto clip = LoadClip(ReplaceCommentPacket(sample, packet), AudioFileFormat::Vorbis);
            REQUIRE(clip->GetFrameCount() == expected->GetFrameCount());
            CHECK(MaxDifference(clip->GetSamples(), expected->GetSamples()) == 0.0f);
        }

        SUBCASE("a comment count of 0x20000001")
        {
            AppendUint32(packet, 4);
            AppendFill(packet, 4);
            AppendUint32(packet, 0x20000001u);
            AppendUint32(packet, 0xFFFFFFFFu);
            packet.push_back(VORBIS_FRAMING);
            CHECK(LoadError(ReplaceCommentPacket(sample, packet), AudioFileFormat::Vorbis) ==
                  AudioClipError::InvalidFormat);
        }

        SUBCASE("a comment length of -1")
        {
            AppendUint32(packet, 4);
            AppendFill(packet, 4);
            AppendUint32(packet, 2);
            AppendUint32(packet, 5);
            AppendFill(packet, 5);
            AppendUint32(packet, 0xFFFFFFFFu);
            packet.push_back(VORBIS_FRAMING);
            CHECK(LoadError(ReplaceCommentPacket(sample, packet), AudioFileFormat::Vorbis) ==
                  AudioClipError::InvalidFormat);
        }

        // 正の長さで、パケットの残りを少しだけ超える。確保に失敗しないので、外部のライブラリだけでは読み込みが通る。
        SUBCASE("a comment length a little longer than the rest of the packet")
        {
            AppendUint32(packet, 4);
            AppendFill(packet, 4);
            AppendUint32(packet, 2);
            AppendUint32(packet, 5);
            AppendFill(packet, 5);
            AppendUint32(packet, 64);
            AppendFill(packet, 4);
            packet.push_back(VORBIS_FRAMING);
            CHECK(LoadError(ReplaceCommentPacket(sample, packet), AudioFileFormat::Vorbis) ==
                  AudioClipError::InvalidFormat);
        }

        SUBCASE("a vendor length longer than the packet")
        {
            AppendUint32(packet, 64);
            AppendFill(packet, 4);
            AppendUint32(packet, 0);
            packet.push_back(VORBIS_FRAMING);
            CHECK(LoadError(ReplaceCommentPacket(sample, packet), AudioFileFormat::Vorbis) ==
                  AudioClipError::InvalidFormat);
        }

        SUBCASE("a comment length written after the first page of the packet")
        {
            AppendUint32(packet, 4);
            AppendFill(packet, 4);
            AppendUint32(packet, 2);
            AppendUint32(packet, LONG_COMMENT_SIZE);
            AppendFill(packet, LONG_COMMENT_SIZE);
            AppendUint32(packet, 5);
            AppendFill(packet, 5);
            packet.push_back(VORBIS_FRAMING);
            CHECK(LoadError(ReplaceCommentPacket(sample, packet), AudioFileFormat::Vorbis) ==
                  AudioClipError::InvalidFormat);
        }
    }

    TEST_CASE("audio clip: files without a written length are read")
    {
        SUBCASE("a FLAC file with a total sample count of 0")
        {
            const std::vector<std::byte> original = ReadAudioSample("sine440_mono.flac");
            std::vector<std::byte> bytes = original;
            // STREAMINFO の総サンプル数（36 ビット）。"fLaC"、ブロックの頭 4 バイト、中身の 13 バイト目の下位 4
            // ビットから。
            bytes[21] &= std::byte{0xF0};
            for (size_t index = 22; index < 26; ++index)
            {
                bytes[index] = std::byte{0};
            }

            const auto decoded = LoadClip(bytes, AudioFileFormat::Flac, 10.0);
            const auto streamed = LoadClip(bytes, AudioFileFormat::Flac, 0.0);
            const auto expected = LoadClip(original, AudioFileFormat::Flac, 10.0);
            CHECK_FALSE(decoded->IsStreaming());
            CHECK(streamed->IsStreaming());
            CHECK(std::abs(decoded->GetLengthSeconds() - 1.0) <= 0.05);
            CHECK(std::abs(streamed->GetLengthSeconds() - 1.0) <= 0.05);

            StreamRig rig;
            AudioEngine stream_engine{AudioEngineDesc{}};
            AudioEngine expected_engine{AudioEngineDesc{}};
            const VoiceId stream_voice =
                Play(stream_engine, VoiceDesc{.clip = streamed, .start_position_seconds = 0.5});
            const VoiceId expected_voice =
                Play(expected_engine, VoiceDesc{.clip = expected, .start_position_seconds = 0.5});
            static_cast<void>(expected_voice);
            const std::vector<float> stream_output = rig.Render(stream_engine, stream_voice, 19200);
            const std::vector<float> expected_output = RenderFrames(expected_engine, 19200);
            CHECK(MaxDifference(stream_output, expected_output) <= 0.001f);
            CHECK_FALSE(IsAllZero(stream_output));
        }

        SUBCASE("a WAV file with lengths of 0xFFFFFFFF")
        {
            const std::vector<std::byte> original = ReadAudioSample("sine440_mono.wav");
            std::vector<std::byte> bytes = original;
            WriteUint32(bytes, WAV_RIFF_SIZE_OFFSET, 0xFFFFFFFFu);
            WriteUint32(bytes, WAV_DATA_SIZE_OFFSET, 0xFFFFFFFFu);

            const auto clip = LoadClip(std::move(bytes), AudioFileFormat::Wav);
            const auto expected = LoadClip(original, AudioFileFormat::Wav);
            REQUIRE(clip->GetFrameCount() == expected->GetFrameCount());
            CHECK(MaxDifference(clip->GetSamples(), expected->GetSamples()) == 0.0f);
        }

        SUBCASE("a WAV file with lengths of 0")
        {
            std::vector<std::byte> bytes = ReadAudioSample("sine440_mono.wav");
            WriteUint32(bytes, WAV_RIFF_SIZE_OFFSET, 0);
            WriteUint32(bytes, WAV_DATA_SIZE_OFFSET, 0);
            CHECK(LoadError(std::move(bytes), AudioFileFormat::Wav) == AudioClipError::Truncated);
        }
    }

    TEST_CASE("audio clip: peaks cover every part of the clip")
    {
        SUBCASE("(a) 512 フレームのステレオ")
        {
            std::vector<float> samples(512 * 2, 0.0f);
            samples[6 * 2 + 1] = -0.7f;
            samples[511 * 2] = 0.3f;
            const auto clip = AudioClipData::CreateFromSamples(std::move(samples), 2, SAMPLE_RATE);
            const std::span<const float> peaks = clip->GetPeaks();
            REQUIRE(peaks.size() == 256);
            for (size_t index = 0; index < peaks.size(); ++index)
            {
                CAPTURE(index);
                const float expected = index == 3 ? 0.7f : index == 255 ? 0.3f : 0.0f;
                CHECK(peaks[index] == doctest::Approx(expected));
            }
        }
        SUBCASE("(b) 4 フレームのモノラル")
        {
            const auto clip = AudioClipData::CreateFromSamples({0.1f, -0.2f, 0.3f, 0.4f}, 1, SAMPLE_RATE);
            const std::span<const float> peaks = clip->GetPeaks();
            REQUIRE(peaks.size() == 256);
            const float expected[] = {0.1f, 0.2f, 0.3f, 0.4f};
            for (size_t index = 0; index < peaks.size(); ++index)
            {
                CAPTURE(index);
                CHECK(peaks[index] == doctest::Approx(expected[index / 64]));
            }
        }
        SUBCASE("(c) 1 を超える値")
        {
            const auto clip = AudioClipData::CreateFromSamples(std::vector<float>(256, -1.5f), 1, SAMPLE_RATE);
            const std::span<const float> peaks = clip->GetPeaks();
            REQUIRE(peaks.size() == 256);
            CHECK(std::ranges::all_of(peaks, [](float value) { return value == 1.0f; }));
        }
    }

    TEST_CASE("audio clip: peaks do not need a written length")
    {
        std::vector<std::byte> bytes = ReadAudioSample("sine440_mono.flac");
        // STREAMINFO の総サンプル数を 0（不明）にする。
        bytes[21] &= std::byte{0xF0};
        for (size_t index = 22; index < 26; ++index)
        {
            bytes[index] = std::byte{0};
        }
        for (const double threshold : {10.0, 0.0})
        {
            CAPTURE(threshold);
            const auto clip = LoadClip(bytes, AudioFileFormat::Flac, threshold);
            const std::span<const float> peaks = clip->GetPeaks();
            REQUIRE(peaks.size() == 256);
            CHECK(std::ranges::all_of(peaks, [](float value) { return std::abs(value - 0.5f) <= 0.02f; }));
        }
    }
}
