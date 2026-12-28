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
