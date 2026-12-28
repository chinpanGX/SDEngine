#pragma once

#include <chrono>
#include <cstddef>
#include <fstream>
#include <iterator>
#include <thread>

#include "Audio/AudioFileFormat.h"
#include "Audio/AudioTestSupport.h"
#include "Common/TestData.h"
#include "Core/FrameTiming.h"
#include "Core/TaskScheduler.h"

namespace SDEngine::Tests::Audio
{
    using SDEngine::Audio::AudioClipError;
    using SDEngine::Audio::AudioClipLoadDesc;
    using SDEngine::Audio::AudioFileFormat;

    // 入れ物の全部（4 秒）。
    inline constexpr uint32_t STREAM_BUFFER_FRAMES = SAMPLE_RATE * 4;
    // 待ちの上限。超えたら、テストを失敗にする。
    inline constexpr std::chrono::seconds WAIT_LIMIT{5};

    struct SampleFile
    {
        const char* name;
        AudioFileFormat format;
    };

    inline constexpr SampleFile MONO_SAMPLES[] = {{"sine440_mono.wav", AudioFileFormat::Wav},
                                                  {"sine440_mono.ogg", AudioFileFormat::Vorbis},
                                                  {"sine440_mono.mp3", AudioFileFormat::Mp3},
                                                  {"sine440_mono.flac", AudioFileFormat::Flac}};
    inline constexpr SampleFile STEREO_SAMPLES[] = {{"sine440_stereo.wav", AudioFileFormat::Wav},
                                                    {"sine440_stereo.ogg", AudioFileFormat::Vorbis},
                                                    {"sine440_stereo.mp3", AudioFileFormat::Mp3},
                                                    {"sine440_stereo.flac", AudioFileFormat::Flac}};

    // Tests/Data/Audio/ の見本。make_audio_samples.py で作った、1 秒、48000 Hz、440 Hz の正弦波。
    [[nodiscard]] inline std::vector<std::byte> ReadAudioSample(std::string_view name)
    {
        std::ifstream file(SDEngine::Tests::TestDataPath(std::string("Audio/") + std::string(name)), std::ios::binary);
        REQUIRE(file.is_open());
        const std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
        std::vector<std::byte> bytes(text.size());
        std::ranges::transform(text, bytes.begin(), [](char value) { return static_cast<std::byte>(value); });
        return bytes;
    }

    // WAV が 16 ビットで持つ値に丸める。読んだ波形と比べる元の波形を、同じ値にするため。
    [[nodiscard]] inline int16_t ToPcm16(float value)
    {
        return static_cast<int16_t>(std::lround(std::clamp(value, -1.0f, 1.0f) * 32767.0f));
    }

    [[nodiscard]] inline float FromPcm16(int16_t value)
    {
        return static_cast<float>(value) / 32768.0f;
    }

    // 16 ビットの WAV のバイト列を作る。samples は、チャンネルを交互に並べた値。
    [[nodiscard]] inline std::vector<std::byte> MakeWavBytes(std::span<const float> samples, uint32_t channel_count,
                                                             uint32_t sample_rate)
    {
        std::vector<std::byte> bytes;
        const auto append = [&bytes](uint32_t value, uint32_t size) {
            for (uint32_t index = 0; index < size; ++index)
            {
                bytes.push_back(static_cast<std::byte>((value >> (index * 8)) & 0xFFu));
            }
        };
        const auto append_tag = [&bytes](std::string_view tag) {
            for (const char value : tag)
            {
                bytes.push_back(static_cast<std::byte>(value));
            }
        };
        const uint32_t data_size = static_cast<uint32_t>(samples.size()) * 2;
        bytes.reserve(44 + data_size);
        append_tag("RIFF");
        append(36 + data_size, 4);
        append_tag("WAVE");
        append_tag("fmt ");
        append(16, 4);
        append(1, 2);
        append(channel_count, 2);
        append(sample_rate, 4);
        append(sample_rate * channel_count * 2, 4);
        append(channel_count * 2, 2);
        append(16, 2);
        append_tag("data");
        append(data_size, 4);
        for (const float value : samples)
        {
            append(static_cast<uint16_t>(ToPcm16(value)), 2);
        }
        return bytes;
    }

    // RIFF の大きさの欄と、data の長さの欄の位置（MakeWavBytes と見本の WAV で同じ）。
    inline constexpr size_t WAV_RIFF_SIZE_OFFSET = 4;
    inline constexpr size_t WAV_DATA_SIZE_OFFSET = 40;

    inline void WriteUint32(std::vector<std::byte>& bytes, size_t offset, uint32_t value)
    {
        for (uint32_t index = 0; index < 4; ++index)
        {
            bytes[offset + index] = static_cast<std::byte>((value >> (index * 8)) & 0xFFu);
        }
    }

    [[nodiscard]] inline std::shared_ptr<const AudioClipData> LoadClip(std::vector<std::byte> bytes,
                                                                       AudioFileFormat format,
                                                                       double threshold_seconds = 10.0)
    {
        auto clip = AudioClipData::Load(
            std::move(bytes), AudioClipLoadDesc{.format = format, .streaming_threshold_seconds = threshold_seconds});
        REQUIRE(clip.has_value());
        return *clip;
    }

    [[nodiscard]] inline uint32_t ReadUint32(std::span<const std::byte> bytes, size_t offset)
    {
        uint32_t value = 0;
        for (uint32_t index = 0; index < 4; ++index)
        {
            value |= static_cast<uint32_t>(bytes[offset + index]) << (index * 8);
        }
        return value;
    }

    // Ogg のページの CRC。多項式 0x04C11DB7、ビットを逆順にしない、初めの値 0。
    [[nodiscard]] inline uint32_t OggCrc(std::span<const std::byte> bytes)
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

    inline constexpr size_t OGG_HEADER_SIZE = 27;
    inline constexpr size_t OGG_FLAGS_OFFSET = 5;
    inline constexpr size_t OGG_SERIAL_OFFSET = 14;
    inline constexpr size_t OGG_SEQUENCE_OFFSET = 18;
    inline constexpr size_t OGG_CRC_OFFSET = 22;
    inline constexpr size_t OGG_SEGMENT_COUNT_OFFSET = 26;
    inline constexpr size_t OGG_MAX_SEGMENTS = 255;
    inline constexpr size_t OGG_FULL_SEGMENT = 255;
    // 見本の初めのページ（識別のヘッダ）の大きさ。
    inline constexpr size_t OGG_FIRST_PAGE_SIZE = 58;
    inline constexpr std::byte OGG_CONTINUED{0x01};
    inline constexpr std::byte VORBIS_FRAMING{0x01};

    // offset から始まるページの、中身（ヘッダと区切りの表を除く）の大きさ。
    [[nodiscard]] inline size_t OggPageBodySize(std::span<const std::byte> file, size_t offset)
    {
        const size_t segment_count = static_cast<size_t>(file[offset + OGG_SEGMENT_COUNT_OFFSET]);
        size_t size = 0;
        for (const std::byte segment : file.subspan(offset + OGG_HEADER_SIZE, segment_count))
        {
            size += static_cast<size_t>(segment);
        }
        return size;
    }

    // offset から始まるページの、中身の始まる位置。
    [[nodiscard]] inline size_t OggPageBodyOffset(std::span<const std::byte> file, size_t offset)
    {
        return offset + OGG_HEADER_SIZE + static_cast<size_t>(file[offset + OGG_SEGMENT_COUNT_OFFSET]);
    }

    // offset から始まるページの、CRC を計算し直す。ページの大きさを返す。
    inline size_t RewriteOggPageCrc(std::vector<std::byte>& file, size_t offset)
    {
        const size_t size = OggPageBodyOffset(file, offset) + OggPageBodySize(file, offset) - offset;
        WriteUint32(file, offset + OGG_CRC_OFFSET, 0);
        WriteUint32(file, offset + OGG_CRC_OFFSET, OggCrc(std::span(file).subspan(offset, size)));
        return size;
    }

    // 全部のページの連番を、初めから 0、1、2… に振り直す。CRC も計算し直す。
    // 連番が続かないと、読む側は「途中のページが欠けた」とみなして、ヘッダを断る。
    inline void RenumberOggPages(std::vector<std::byte>& file)
    {
        uint32_t sequence = 0;
        for (size_t offset = 0; offset < file.size(); ++sequence)
        {
            WriteUint32(file, offset + OGG_SEQUENCE_OFFSET, sequence);
            offset += RewriteOggPageCrc(file, offset);
        }
    }

    // first の後ろに second をつなぐ。second の全ページのシリアル番号は、first の番号に 1 を足した値にし、
    // CRC を計算し直す。連番は、second の元の値のまま。
    [[nodiscard]] inline std::vector<std::byte> MakeChainedOgg(std::span<const std::byte> first,
                                                               std::span<const std::byte> second)
    {
        std::vector<std::byte> file(first.begin(), first.end());
        file.insert(file.end(), second.begin(), second.end());
        const uint32_t serial = ReadUint32(first, OGG_SERIAL_OFFSET) + 1;
        for (size_t offset = first.size(); offset < file.size();)
        {
            WriteUint32(file, offset + OGG_SERIAL_OFFSET, serial);
            offset += RewriteOggPageCrc(file, offset);
        }
        return file;
    }

    // header の 27 バイトを写して、1 ページを足す。CRC は、足したページに合わせて計算する。
    inline void AppendOggPage(std::vector<std::byte>& file, std::span<const std::byte> header, std::byte flags,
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

    // 見本の OGG の、コメントのパケットだけを入れ替える。どのページの CRC も正しく、連番も続いている。
    // 見本は、2 つ目のページに、コメントのパケットと設定のパケットが並ぶ。設定のパケットは、新しいページに分ける。
    [[nodiscard]] inline std::vector<std::byte> ReplaceCommentPacket(std::span<const std::byte> sample,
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
        RenumberOggPages(file);
        return file;
    }

    inline void AppendUint32(std::vector<std::byte>& bytes, uint32_t value)
    {
        bytes.resize(bytes.size() + 4);
        WriteUint32(bytes, bytes.size() - 4, value);
    }

    inline void AppendFill(std::vector<std::byte>& bytes, size_t count)
    {
        bytes.insert(bytes.end(), count, std::byte{'a'});
    }

    // コメントのパケットの頭。種類の 1 バイトと "vorbis"。
    [[nodiscard]] inline std::vector<std::byte> MakeCommentPacketHead()
    {
        std::vector<std::byte> packet{std::byte{0x03}};
        for (const char value : std::string_view("vorbis"))
        {
            packet.push_back(static_cast<std::byte>(value));
        }
        return packet;
    }

    // 負から正に変わる回数。step は、チャンネルの数。
    [[nodiscard]] inline uint32_t CountRisingCrossings(std::span<const float> values, size_t step, size_t offset = 0)
    {
        uint32_t count = 0;
        for (size_t index = offset + step; index < values.size(); index += step)
        {
            if (values[index - step] < 0.0f && values[index] >= 0.0f)
            {
                ++count;
            }
        }
        return count;
    }

    [[nodiscard]] inline float MaxDifference(std::span<const float> left, std::span<const float> right)
    {
        REQUIRE(left.size() == right.size());
        float max_difference = 0.0f;
        for (size_t index = 0; index < left.size(); ++index)
        {
            max_difference = std::max(max_difference, std::abs(left[index] - right[index]));
        }
        return max_difference;
    }

    // Audio のログを、レベルごとに覚える。
    class AudioLogCapture
    {
      public:
        AudioLogCapture()
            : handle(SDEngine::AddLogSink([this](const SDEngine::LogEntry& entry) {
                  if (entry.category != "Audio")
                  {
                      return;
                  }
                  if (entry.level == SDEngine::LogLevel::Warning)
                  {
                      this->warnings.push_back(entry.message);
                  }
                  else if (entry.level == SDEngine::LogLevel::Error)
                  {
                      this->errors.push_back(entry.message);
                  }
              }))
        {
        }

        ~AudioLogCapture()
        {
            SDEngine::RemoveLogSink(this->handle);
        }

        AudioLogCapture(const AudioLogCapture&) = delete;
        AudioLogCapture& operator=(const AudioLogCapture&) = delete;

        std::vector<std::string> warnings;
        std::vector<std::string> errors;

      private:
        SDEngine::LogSinkHandle handle;
    };

    // ワーカーで読む声のテストが使う、スケジューラと待ち。
    // Render は実時間より速く回るので、そのままでは、ワーカーの読み足しを追い越す。
    struct StreamRig
    {
        SDEngine::TaskScheduler scheduler;

        // 続きを再開する。待っているコルーチンは、ここで動く。
        void RunFrame()
        {
            this->scheduler.BeginFrame();
            this->scheduler.RunTiming(SDEngine::FrameTiming::Initialization);
            this->scheduler.RunTiming(SDEngine::FrameTiming::Simulation);
            this->scheduler.RunTiming(SDEngine::FrameTiming::Presentation);
        }

        void Step(AudioEngine& engine)
        {
            this->RunFrame();
            engine.Update(0.0);
        }

        // 読み終えた波形が frame_count 以上になるまで進める。終わった声では待たない。
        [[nodiscard]] bool WaitForBuffered(AudioEngine& engine, VoiceId voice, uint32_t frame_count)
        {
            const auto limit = std::chrono::steady_clock::now() + WAIT_LIMIT;
            for (;;)
            {
                const VoiceStatus status = engine.GetVoiceStatus(voice);
                if (status.is_finished || status.buffered_frames >= frame_count)
                {
                    return true;
                }
                if (std::chrono::steady_clock::now() > limit)
                {
                    return false;
                }
                this->Step(engine);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        }

        [[nodiscard]] bool WaitForRefill(AudioEngine& engine, VoiceId voice)
        {
            return this->WaitForBuffered(engine, voice, SAMPLE_RATE * 2);
        }

        [[nodiscard]] bool WaitUntilFull(AudioEngine& engine, VoiceId voice)
        {
            this->Step(engine);
            return this->WaitForBuffered(engine, voice, STREAM_BUFFER_FRAMES);
        }

        // 480 フレームごとに、進めて、読み足しを待ってから混ぜる。
        [[nodiscard]] std::vector<float> Render(AudioEngine& engine, VoiceId voice, uint32_t frame_count)
        {
            REQUIRE(frame_count % CHUNK_FRAMES == 0);
            std::vector<float> output(static_cast<size_t>(frame_count) * 2, -2.0f);
            for (uint32_t frame = 0; frame < frame_count; frame += CHUNK_FRAMES)
            {
                this->Step(engine);
                REQUIRE(this->WaitForRefill(engine, voice));
                engine.Render(std::span<float>(output).subspan(static_cast<size_t>(frame) * 2, CHUNK_FRAMES * 2));
            }
            return output;
        }
    };
}
