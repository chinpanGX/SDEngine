#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <numbers>
#include <source_location>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "Audio/AudioClipData.h"
#include "Audio/AudioDevice.h"
#include "Audio/AudioEngine.h"
#include "Audio/AudioVoice.h"
#include "Core/Assert.h"
#include "Core/Log.h"

namespace SDEngine::Tests::Audio
{
    using SDEngine::Audio::AudioClipData;
    using SDEngine::Audio::AudioEngine;
    using SDEngine::Audio::AudioEngineDesc;
    using SDEngine::Audio::AudioError;
    using SDEngine::Audio::IAudioDevice;
    using SDEngine::Audio::VoiceDesc;
    using SDEngine::Audio::VoiceId;
    using SDEngine::Audio::VoiceParameters;
    using SDEngine::Audio::VoiceStatus;

    inline constexpr uint32_t SAMPLE_RATE = 48000;
    // テストが 1 回に混ぜる長さ（10 ms）。
    inline constexpr uint32_t CHUNK_FRAMES = 480;
    // 大きさの変化が終わるまでの長さ。これより後ろを「落ち着いたあと」として見る。
    inline constexpr uint32_t SETTLE_FRAMES = 240;

    [[nodiscard]] inline std::shared_ptr<const AudioClipData> MakeConstantClip(float value, uint32_t frame_count)
    {
        return AudioClipData::CreateFromSamples(std::vector<float>(frame_count, value), 1, SAMPLE_RATE);
    }

    // i 番目の値が i ÷ 48000 の波形。出力の値から、読んだ位置が分かる。
    [[nodiscard]] inline std::shared_ptr<const AudioClipData> MakeRampClip(uint32_t frame_count)
    {
        std::vector<float> samples(frame_count);
        for (uint32_t i = 0; i < frame_count; ++i)
        {
            samples[i] = static_cast<float>(i) / static_cast<float>(SAMPLE_RATE);
        }
        return AudioClipData::CreateFromSamples(std::move(samples), 1, SAMPLE_RATE);
    }

    [[nodiscard]] inline float SineValue(double frequency, double amplitude, double frame)
    {
        return static_cast<float>(amplitude * std::sin(2.0 * std::numbers::pi * frequency * frame / SAMPLE_RATE));
    }

    [[nodiscard]] inline std::shared_ptr<const AudioClipData> MakeSineClip(double frequency, double amplitude,
                                                                           uint32_t frame_count)
    {
        std::vector<float> samples(frame_count);
        for (uint32_t i = 0; i < frame_count; ++i)
        {
            samples[i] = SineValue(frequency, amplitude, i);
        }
        return AudioClipData::CreateFromSamples(std::move(samples), 1, SAMPLE_RATE);
    }

    [[nodiscard]] inline VoiceId Play(AudioEngine& engine, const VoiceDesc& desc)
    {
        const auto voice = engine.CreateVoice(desc);
        REQUIRE(voice.has_value());
        return *voice;
    }

    [[nodiscard]] inline VoiceId Play(AudioEngine& engine, std::shared_ptr<const AudioClipData> clip)
    {
        return Play(engine, VoiceDesc{.clip = std::move(clip)});
    }

    // Update を挟まずに混ぜる。戻り値は、左右を交互に並べた値。
    [[nodiscard]] inline std::vector<float> RenderOnly(AudioEngine& engine, uint32_t frame_count)
    {
        std::vector<float> output(static_cast<size_t>(frame_count) * 2, -2.0f);
        engine.Render(output);
        return output;
    }

    // 480 フレームごとに Update(0) と Render を呼ぶ。frame_count は 480 の倍数。
    [[nodiscard]] inline std::vector<float> RenderFrames(AudioEngine& engine, uint32_t frame_count)
    {
        REQUIRE(frame_count % CHUNK_FRAMES == 0);
        std::vector<float> output(static_cast<size_t>(frame_count) * 2, -2.0f);
        for (uint32_t frame = 0; frame < frame_count; frame += CHUNK_FRAMES)
        {
            engine.Update(0.0);
            engine.Render(std::span<float>(output).subspan(static_cast<size_t>(frame) * 2, CHUNK_FRAMES * 2));
        }
        return output;
    }

    // 声が終わるまで混ぜる。終わったことは、次の Update で分かる。
    [[nodiscard]] inline std::vector<float> RenderUntilFinished(AudioEngine& engine, VoiceId voice,
                                                                uint32_t max_frame_count)
    {
        std::vector<float> output;
        for (uint32_t frame = 0; frame < max_frame_count; frame += CHUNK_FRAMES)
        {
            engine.Update(0.0);
            if (engine.GetVoiceStatus(voice).is_finished)
            {
                break;
            }
            const std::vector<float> chunk = RenderOnly(engine, CHUNK_FRAMES);
            output.insert(output.end(), chunk.begin(), chunk.end());
        }
        return output;
    }

    [[nodiscard]] inline bool IsAllZero(std::span<const float> values)
    {
        return std::ranges::all_of(values, [](float value) { return value == 0.0f; });
    }

    // 前の出力の最後の値から続けて、左右それぞれの隣り合う値の差の最大を返す。
    [[nodiscard]] inline float MaxStep(float previous_left, float previous_right, std::span<const float> interleaved)
    {
        float max_step = 0.0f;
        const uint32_t frame_count = static_cast<uint32_t>(interleaved.size() / 2);
        for (uint32_t frame = 0; frame < frame_count; ++frame)
        {
            max_step = std::max(max_step, std::abs(interleaved[frame * 2] - previous_left));
            max_step = std::max(max_step, std::abs(interleaved[frame * 2 + 1] - previous_right));
            previous_left = interleaved[frame * 2];
            previous_right = interleaved[frame * 2 + 1];
        }
        return max_step;
    }

    // Audio の警告を数える。
    class AudioWarningCapture
    {
      public:
        AudioWarningCapture()
            : handle(SDEngine::AddLogSink([this](const SDEngine::LogEntry& entry) {
                  if (entry.level == SDEngine::LogLevel::Warning && entry.category == "Audio")
                  {
                      ++this->count;
                  }
              }))
        {
        }

        ~AudioWarningCapture()
        {
            SDEngine::RemoveLogSink(this->handle);
        }

        AudioWarningCapture(const AudioWarningCapture&) = delete;
        AudioWarningCapture& operator=(const AudioWarningCapture&) = delete;

        uint32_t count = 0;

      private:
        SDEngine::LogSinkHandle handle;
    };

    struct AssertionFailure
    {
    };

    inline uint32_t assertion_failure_count = 0;

    // Check の失敗を、プロセスを終える代わりに例外にする。呼んだ関数が、誤った値を使う前に抜けることを確かめるため。
    class ThrowingAssertionHandler
    {
      public:
        ThrowingAssertionHandler()
            : previous(SDEngine::SetAssertionHandler([](std::string_view, const std::source_location&) {
                  ++assertion_failure_count;
                  throw AssertionFailure{};
              }))
        {
            assertion_failure_count = 0;
        }

        ~ThrowingAssertionHandler()
        {
            SDEngine::SetAssertionHandler(this->previous);
        }

        ThrowingAssertionHandler(const ThrowingAssertionHandler&) = delete;
        ThrowingAssertionHandler& operator=(const ThrowingAssertionHandler&) = delete;

      private:
        SDEngine::AssertionHandler previous;
    };

    // 開く処理は別のスレッドで進む。結果と偽物の装置の記録を読む前に、終わりを待つ。
    inline void WaitForDeviceOpen(const AudioEngine& engine)
    {
        while (engine.IsOpeningDevice())
        {
            std::this_thread::yield();
        }
    }

    // フレームを 1 つ進める。開き直しが始まったら、終わりを待つ。
    inline void UpdateAndWait(AudioEngine& engine, double elapsed_seconds)
    {
        engine.Update(elapsed_seconds);
        WaitForDeviceOpen(engine);
    }

    // 偽物の装置の記録。装置はエンジンが持つので、エンジンを壊したあとも読めるように分ける。
    struct FakeAudioDeviceLog
    {
        uint32_t open_count = 0;
        uint32_t open_while_open_count = 0;
        uint32_t close_count = 0;
    };

    // Open の結果を決められる装置。音のスレッドを作らず、テストが Pull で callback を呼ぶ。
    class FakeAudioDevice final : public IAudioDevice
    {
      public:
        // open_results は、Open の結果を呼ばれた順に並べたもの。使い切ったあとは成功する。
        explicit FakeAudioDevice(std::vector<bool> results)
            : open_results(std::move(results)), log(std::make_shared<FakeAudioDeviceLog>())
        {
        }

        [[nodiscard]] SDEngine::Result<void, std::string> Open(RenderCallback new_callback) override
        {
            if (this->is_open)
            {
                ++this->log->open_while_open_count;
            }
            const uint32_t index = this->log->open_count++;
            if (index < this->open_results.size() && !this->open_results[index])
            {
                this->is_open = false;
                this->callback = nullptr;
                return std::unexpected(std::string("no device"));
            }
            this->is_open = true;
            this->callback = std::move(new_callback);
            return {};
        }

        void Close() noexcept override
        {
            ++this->log->close_count;
            this->is_open = false;
            this->callback = nullptr;
        }

        // 開いているときだけ callback を呼ぶ。開いていなければ、0 のまま返す。
        [[nodiscard]] std::vector<float> Pull(uint32_t frame_count)
        {
            std::vector<float> output(static_cast<size_t>(frame_count) * 2, 0.0f);
            if (this->is_open)
            {
                this->callback(output);
            }
            return output;
        }

        [[nodiscard]] std::shared_ptr<const FakeAudioDeviceLog> GetLog() const
        {
            return this->log;
        }

      private:
        std::vector<bool> open_results;
        std::shared_ptr<FakeAudioDeviceLog> log;
        bool is_open = false;
        RenderCallback callback;
    };
}
