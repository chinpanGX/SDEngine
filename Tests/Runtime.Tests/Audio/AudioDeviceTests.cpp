#include <atomic>
#include <chrono>
#include <cmath>
#include <crtdbg.h>
#include <cstdint>
#include <memory>
#include <mutex>
#include <semaphore>
#include <stop_token>
#include <thread>
#include <vector>

#include <doctest/doctest.h>
#include <objbase.h>

#include "Audio/AudioTestSupport.h"
#include "Common/AllocationCounter.h"
#include "Core/Assert.h"
#include "Core/Thread.h"

namespace SDEngine::Tests::Audio
{
    namespace
    {
        constexpr double FRAME_SECONDS = 1.0 / 60.0;
        // 60 分の 1 秒で、装置が取りにくるフレームの数。
        constexpr uint32_t FRAME_PULL = 800;

        struct EngineWithFakeDevice
        {
            explicit EngineWithFakeDevice(std::vector<bool> open_results)
            {
                auto owned_device = std::make_unique<FakeAudioDevice>(std::move(open_results));
                this->device = owned_device.get();
                this->log = owned_device->GetLog();
                this->engine = std::make_unique<AudioEngine>(AudioEngineDesc{.device = std::move(owned_device)});
            }

            [[nodiscard]] double Position(VoiceId voice) const
            {
                return this->engine->GetVoiceStatus(voice).position_seconds;
            }

            // エンジンが持つ装置。エンジンを壊したあとは使わない。
            FakeAudioDevice* device = nullptr;
            std::shared_ptr<const FakeAudioDeviceLog> log;
            std::unique_ptr<AudioEngine> engine;
        };

        [[nodiscard]] float LastLeft(const std::vector<float>& output)
        {
            return output[output.size() - 2];
        }

        struct RenderThreadResult
        {
            std::atomic<bool> is_done = false;
            std::atomic<bool> is_output_valid = true;
            std::atomic<uint64_t> allocation_count = 0;
            std::atomic<uint32_t> callback_count = 0;
        };

        // 本物の装置と同じように、別のスレッドから callback を呼び続ける装置。
        class ThreadedAudioDevice final : public IAudioDevice
        {
          public:
            explicit ThreadedAudioDevice(std::shared_ptr<RenderThreadResult> shared_result)
                : result(std::move(shared_result))
            {
            }

            [[nodiscard]] SDEngine::Result<void, std::string> Open(RenderCallback callback) override
            {
                this->thread =
                    SDEngine::StartThread("SD test audio", [callback = std::move(callback),
                                                            shared_result = this->result](std::stop_token stop_token) {
                        constexpr uint32_t CALLBACK_COUNT = 5000;
                        std::vector<float> output(64 * 2);
                        for (uint32_t i = 0; i < CALLBACK_COUNT && !stop_token.stop_requested(); ++i)
                        {
                            const uint64_t allocations_before = SDEngine::Tests::GetThreadAllocationCount();
                            callback(output);
                            shared_result->allocation_count +=
                                SDEngine::Tests::GetThreadAllocationCount() - allocations_before;
                            for (const float value : output)
                            {
                                if (!std::isfinite(value) || value < -1.0f || value > 1.0f)
                                {
                                    shared_result->is_output_valid = false;
                                }
                            }
                            ++shared_result->callback_count;
                        }
                        shared_result->is_done = true;
                    });
                return {};
            }

            void Close() noexcept override
            {
                // 止めるように伝えて、終わるのを待つ。
                this->thread = std::jthread();
            }

          private:
            std::shared_ptr<RenderThreadResult> result;
            std::jthread thread;
        };
    }

    namespace
    {
        // Open の中の待ちの上限。開く処理がメインスレッドで動いていたら、テストを止めたままにせず、失敗にする。
        constexpr std::chrono::seconds BLOCKED_OPEN_LIMIT{10};

        struct BlockingDeviceState
        {
            // Open を 1 回戻すごとに、1 つ渡す。
            std::counting_semaphore<8> release{0};
            std::atomic<bool> fails = false;
            std::atomic<uint32_t> entered_open_count = 0;
            std::atomic<uint32_t> returned_open_count = 0;
            std::atomic<uint32_t> close_count = 0;
            std::atomic<uint32_t> close_inside_open_count = 0;
            std::atomic<bool> is_inside_open = false;
            std::atomic<bool> is_destroyed = false;
            std::mutex mutex;
            IAudioDevice::RenderCallback callback;
        };

        // Open が、テストが許すまで戻らない装置。本物と同じように、Open の途中から callback を呼べる。
        class BlockingAudioDevice final : public IAudioDevice
        {
          public:
            explicit BlockingAudioDevice(std::shared_ptr<BlockingDeviceState> shared_state)
                : state(std::move(shared_state))
            {
            }

            ~BlockingAudioDevice() override
            {
                this->state->is_destroyed = true;
            }

            [[nodiscard]] SDEngine::Result<void, std::string> Open(RenderCallback new_callback) override
            {
                this->state->is_inside_open = true;
                {
                    const std::scoped_lock lock(this->state->mutex);
                    this->state->callback = std::move(new_callback);
                }
                ++this->state->entered_open_count;
                (void)this->state->release.try_acquire_for(BLOCKED_OPEN_LIMIT);
                const bool fails = this->state->fails;
                if (fails)
                {
                    const std::scoped_lock lock(this->state->mutex);
                    this->state->callback = nullptr;
                }
                this->state->is_inside_open = false;
                ++this->state->returned_open_count;
                if (fails)
                {
                    return std::unexpected(std::string("no device"));
                }
                return {};
            }

            void Close() noexcept override
            {
                if (this->state->is_inside_open)
                {
                    ++this->state->close_inside_open_count;
                }
                ++this->state->close_count;
                const std::scoped_lock lock(this->state->mutex);
                this->state->callback = nullptr;
            }

          private:
            std::shared_ptr<BlockingDeviceState> state;
        };

        [[nodiscard]] std::vector<float> Pull(BlockingDeviceState& state, uint32_t frame_count)
        {
            std::vector<float> output(static_cast<size_t>(frame_count) * 2, 0.0f);
            const std::scoped_lock lock(state.mutex);
            if (state.callback != nullptr)
            {
                state.callback(output);
            }
            return output;
        }

        void WaitForEnteredOpen(const BlockingDeviceState& state, uint32_t count)
        {
            while (state.entered_open_count < count)
            {
                std::this_thread::yield();
            }
        }

        struct EngineWithBlockingDevice
        {
            EngineWithBlockingDevice()
                : state(std::make_shared<BlockingDeviceState>()),
                  engine(std::make_unique<AudioEngine>(
                      AudioEngineDesc{.device = std::make_unique<BlockingAudioDevice>(this->state)}))
            {
            }

            [[nodiscard]] double Position(VoiceId voice) const
            {
                return this->engine->GetVoiceStatus(voice).position_seconds;
            }

            std::shared_ptr<BlockingDeviceState> state;
            std::unique_ptr<AudioEngine> engine;
        };
    }

    TEST_CASE("audio device: opening does not block and time advances until it ends")
    {
        const AudioWarningCapture warnings;
        EngineWithBlockingDevice fixture;
        AudioEngine& engine = *fixture.engine;
        const VoiceId voice = Play(engine, MakeConstantClip(0.5f, SAMPLE_RATE * 10));

        engine.OpenDevice();
        CHECK(engine.IsOpeningDevice());
        for (uint32_t i = 0; i < 30; ++i)
        {
            engine.Update(FRAME_SECONDS);
        }
        CHECK(engine.IsOpeningDevice());
        CHECK(fixture.state->returned_open_count == 0);
        CHECK(std::abs(fixture.Position(voice) - 0.5) <= 0.001);

        fixture.state->release.release();
        WaitForDeviceOpen(engine);
        // 開き終わったあとは、装置の側だけが位置を進める。
        for (uint32_t i = 0; i < 10; ++i)
        {
            engine.Update(FRAME_SECONDS);
        }
        CHECK(std::abs(fixture.Position(voice) - 0.5) <= 0.001);
        const std::vector<float> output = Pull(*fixture.state, CHUNK_FRAMES);
        CHECK(LastLeft(output) == doctest::Approx(0.5f).epsilon(0.001));
        CHECK(std::abs(fixture.Position(voice) - 0.51) <= 0.001);
        CHECK(fixture.state->entered_open_count == 1);
        CHECK(warnings.count == 0);
    }

    TEST_CASE("audio device: a device that mixes while it opens is not advanced twice")
    {
        EngineWithBlockingDevice fixture;
        AudioEngine& engine = *fixture.engine;
        const VoiceId voice = Play(engine, MakeConstantClip(0.5f, SAMPLE_RATE * 10));

        engine.OpenDevice();
        WaitForEnteredOpen(*fixture.state, 1);
        engine.Update(FRAME_SECONDS);
        for (uint32_t i = 0; i < 29; ++i)
        {
            (void)Pull(*fixture.state, FRAME_PULL);
            engine.Update(FRAME_SECONDS);
        }
        CHECK(engine.IsOpeningDevice());
        CHECK(std::abs(fixture.Position(voice) - 0.5) <= 0.001);

        fixture.state->release.release();
        WaitForDeviceOpen(engine);
        for (uint32_t i = 0; i < 30; ++i)
        {
            (void)Pull(*fixture.state, FRAME_PULL);
            engine.Update(FRAME_SECONDS);
        }
        CHECK(std::abs(fixture.Position(voice) - 1.0) <= 0.001);
    }

    TEST_CASE("audio device: an engine destroyed while the device opens waits for the open")
    {
        const AudioWarningCapture warnings;
        EngineWithBlockingDevice fixture;
        (void)Play(*fixture.engine, MakeConstantClip(0.5f, SAMPLE_RATE));
        fixture.engine->OpenDevice();
        WaitForEnteredOpen(*fixture.state, 1);
        fixture.engine->Update(FRAME_SECONDS);

        std::atomic<bool> is_destroying = false;
        {
            // 壊し始めたあとに、Open を戻す。
            const std::jthread releaser =
                SDEngine::StartThread("SD test release", [&is_destroying, state = fixture.state](std::stop_token) {
                    while (!is_destroying)
                    {
                        std::this_thread::yield();
                    }
                    for (uint32_t i = 0; i < 1000; ++i)
                    {
                        std::this_thread::yield();
                    }
                    state->release.release();
                });
            is_destroying = true;
            fixture.engine.reset();
        }

        CHECK(fixture.state->returned_open_count == 1);
        CHECK(fixture.state->close_count == 1);
        CHECK(fixture.state->close_inside_open_count == 0);
        CHECK(fixture.state->is_destroyed);
        CHECK(warnings.count == 0);
        CHECK(_CrtCheckMemory() != 0);
    }

    TEST_CASE("audio device: opening again does not block and time advances")
    {
        const AudioWarningCapture warnings;
        EngineWithBlockingDevice fixture;
        AudioEngine& engine = *fixture.engine;
        const VoiceId voice = Play(engine, MakeConstantClip(0.5f, SAMPLE_RATE * 10));
        fixture.state->release.release();
        engine.OpenDevice();
        WaitForDeviceOpen(engine);
        for (uint32_t i = 0; i < 30; ++i)
        {
            engine.Update(FRAME_SECONDS);
            (void)Pull(*fixture.state, FRAME_PULL);
        }

        // 装置が止まる。止まったとみなしてから 2 秒で、開き直しが始まる。
        uint32_t update_count = 0;
        while (!engine.IsOpeningDevice())
        {
            REQUIRE(update_count < 200);
            engine.Update(FRAME_SECONDS);
            ++update_count;
        }
        WaitForEnteredOpen(*fixture.state, 2);
        CHECK(fixture.state->close_count == 1);
        const double position = fixture.Position(voice);
        CHECK(std::abs(position - (0.5 + update_count * FRAME_SECONDS)) <= 0.05);
        for (uint32_t i = 0; i < 30; ++i)
        {
            engine.Update(FRAME_SECONDS);
        }
        CHECK(engine.IsOpeningDevice());
        CHECK(std::abs(fixture.Position(voice) - (position + 0.5)) <= 0.001);

        fixture.state->release.release();
        WaitForDeviceOpen(engine);
        std::vector<float> output;
        for (uint32_t i = 0; i < 30; ++i)
        {
            engine.Update(FRAME_SECONDS);
            output = Pull(*fixture.state, FRAME_PULL);
        }
        CHECK(LastLeft(output) == doctest::Approx(0.5f).epsilon(0.001));
        CHECK(std::abs(fixture.Position(voice) - (position + 1.0)) <= 0.05);
        CHECK(fixture.state->close_inside_open_count == 0);
        // 止まったときの 1 回だけ。
        CHECK(warnings.count == 1);
    }

    TEST_CASE("audio device: a failed open warns once, from Update")
    {
        const AudioWarningCapture warnings;
        EngineWithBlockingDevice fixture;
        AudioEngine& engine = *fixture.engine;
        const VoiceId voice = Play(engine, MakeConstantClip(0.5f, SAMPLE_RATE * 10));
        fixture.state->fails = true;
        fixture.state->release.release(3);

        engine.OpenDevice();
        WaitForDeviceOpen(engine);
        // 警告は、開く処理のスレッドからは出さない。
        CHECK(warnings.count == 0);
        engine.Update(FRAME_SECONDS);
        CHECK(warnings.count == 1);

        for (uint32_t i = 1; i < 300; ++i)
        {
            UpdateAndWait(engine, FRAME_SECONDS);
        }
        CHECK(fixture.state->returned_open_count == 3);
        CHECK(warnings.count == 1);
        CHECK(std::abs(fixture.Position(voice) - 5.0) <= 0.001);
    }

    TEST_CASE("audio device: a failed device warns once and time advances")
    {
        const AudioWarningCapture warnings;
        EngineWithFakeDevice fixture({false, false, true});
        AudioEngine& engine = *fixture.engine;
        const VoiceId voice = Play(engine, MakeConstantClip(0.5f, SAMPLE_RATE));

        engine.OpenDevice();
        WaitForDeviceOpen(engine);
        for (uint32_t i = 0; i < 30; ++i)
        {
            engine.Update(FRAME_SECONDS);
        }
        CHECK(std::abs(fixture.Position(voice) - 0.5) <= 0.001);
        CHECK(warnings.count == 1);
        CHECK(fixture.log->open_count == 1);

        // 合わせて 5 秒分。2 秒ごとに開き直し、3 回目で開く。
        for (uint32_t i = 30; i < 300; ++i)
        {
            UpdateAndWait(engine, FRAME_SECONDS);
        }
        CHECK(fixture.log->open_count == 3);
        CHECK(fixture.log->open_while_open_count == 0);
        CHECK(warnings.count == 1);

        (void)Play(engine, MakeConstantClip(0.5f, SAMPLE_RATE));
        engine.Update(FRAME_SECONDS);
        const std::vector<float> output = fixture.device->Pull(CHUNK_FRAMES);
        CHECK(LastLeft(output) == doctest::Approx(0.5f).epsilon(0.001));
    }

    TEST_CASE("audio device: the first sound waits for the first callback")
    {
        const AudioWarningCapture warnings;
        EngineWithFakeDevice fixture({true});
        AudioEngine& engine = *fixture.engine;
        const VoiceId voice = Play(engine, MakeConstantClip(0.5f, SAMPLE_RATE));

        engine.OpenDevice();
        WaitForDeviceOpen(engine);
        for (uint32_t i = 0; i < 10; ++i)
        {
            engine.Update(FRAME_SECONDS);
        }
        CHECK(fixture.Position(voice) == 0.0);
        CHECK(warnings.count == 0);

        const std::vector<float> output = fixture.device->Pull(CHUNK_FRAMES);
        CHECK(output[0] <= 0.01f);
        CHECK(MaxStep(0.0f, 0.0f, output) <= 0.01f);
        float max_error = 0.0f;
        for (uint32_t frame = SETTLE_FRAMES; frame < CHUNK_FRAMES; ++frame)
        {
            max_error = std::max(max_error, std::abs(output[static_cast<size_t>(frame) * 2] - 0.5f));
        }
        CHECK(max_error <= 0.001f);
        CHECK(std::abs(fixture.Position(voice) - 0.01) <= 0.0001);
    }

    TEST_CASE("audio device: a lost device hands over to the main thread")
    {
        const AudioWarningCapture warnings;
        EngineWithFakeDevice fixture({true});
        AudioEngine& engine = *fixture.engine;
        const VoiceId voice = Play(engine, MakeConstantClip(0.5f, SAMPLE_RATE * 10));
        engine.OpenDevice();
        WaitForDeviceOpen(engine);

        for (uint32_t i = 0; i < 30; ++i)
        {
            engine.Update(FRAME_SECONDS);
            (void)fixture.device->Pull(FRAME_PULL);
        }
        CHECK(std::abs(fixture.Position(voice) - 0.5) <= 0.05);
        CHECK(warnings.count == 0);

        for (uint32_t i = 0; i < 120; ++i)
        {
            engine.Update(FRAME_SECONDS);
        }
        CHECK(std::abs(fixture.Position(voice) - 2.5) <= 0.05);
        CHECK(warnings.count == 1);

        std::vector<float> output;
        for (uint32_t i = 0; i < 30; ++i)
        {
            engine.Update(FRAME_SECONDS);
            output = fixture.device->Pull(FRAME_PULL);
        }
        CHECK(std::abs(fixture.Position(voice) - 3.0) <= 0.05);
        CHECK(warnings.count == 1);
        CHECK(fixture.log->open_count == 1);
        CHECK(LastLeft(output) == doctest::Approx(0.5f).epsilon(0.001));
    }

    TEST_CASE("audio device: a lost device is opened again")
    {
        const AudioWarningCapture warnings;
        EngineWithFakeDevice fixture({true, false, true});
        AudioEngine& engine = *fixture.engine;
        const VoiceId voice = Play(engine, MakeConstantClip(0.5f, SAMPLE_RATE * 10));
        engine.OpenDevice();
        WaitForDeviceOpen(engine);

        for (uint32_t i = 0; i < 30; ++i)
        {
            engine.Update(FRAME_SECONDS);
            (void)fixture.device->Pull(FRAME_PULL);
        }
        for (uint32_t i = 0; i < 120; ++i)
        {
            engine.Update(FRAME_SECONDS);
        }
        CHECK(fixture.log->open_count == 1);
        for (uint32_t i = 120; i < 300; ++i)
        {
            UpdateAndWait(engine, FRAME_SECONDS);
        }
        CHECK(fixture.log->open_count == 3);
        CHECK(fixture.log->open_while_open_count == 0);
        CHECK(std::abs(fixture.Position(voice) - 5.5) <= 0.05);

        std::vector<float> output;
        for (uint32_t i = 0; i < 30; ++i)
        {
            engine.Update(FRAME_SECONDS);
            output = fixture.device->Pull(FRAME_PULL);
        }
        CHECK(std::abs(fixture.Position(voice) - 6.0) <= 0.05);
        CHECK(warnings.count == 1);
        CHECK(LastLeft(output) == doctest::Approx(0.5f).epsilon(0.001));
        CHECK(fixture.log->open_count == 3);
    }

    TEST_CASE("audio device: opening is explicit")
    {
        const AudioWarningCapture warnings;
        SUBCASE("a device is opened once, and only when asked")
        {
            EngineWithFakeDevice fixture({});
            (void)Play(*fixture.engine, MakeConstantClip(0.5f, SAMPLE_RATE));
            for (uint32_t i = 0; i < 10; ++i)
            {
                fixture.engine->Update(FRAME_SECONDS);
            }
            CHECK(fixture.log->open_count == 0);

            fixture.engine->OpenDevice();
            fixture.engine->OpenDevice();
            WaitForDeviceOpen(*fixture.engine);
            CHECK(fixture.log->open_count == 1);

            const uint32_t close_count = fixture.log->close_count;
            fixture.device = nullptr;
            fixture.engine.reset();
            CHECK(fixture.log->close_count == close_count + 1);
        }
        SUBCASE("an engine without a device ignores the request")
        {
            AudioEngine engine{AudioEngineDesc{}};
            engine.OpenDevice();
            engine.Update(FRAME_SECONDS);
        }
        CHECK(warnings.count == 0);
    }

    TEST_CASE("audio device: a render thread runs while voices change")
    {
        const auto result = std::make_shared<RenderThreadResult>();
        std::vector<std::weak_ptr<const AudioClipData>> clips;
        {
            AudioEngine engine{AudioEngineDesc{.device = std::make_unique<ThreadedAudioDevice>(result)}};
            engine.OpenDevice();

            std::vector<VoiceId> voices;
            uint32_t next_destroyed = 0;
            while (!result->is_done)
            {
                if (voices.size() - next_destroyed < 40)
                {
                    std::shared_ptr<const AudioClipData> clip = MakeConstantClip(0.25f, 4800);
                    clips.push_back(clip);
                    voices.push_back(
                        Play(engine, VoiceDesc{.clip = std::move(clip), .parameters = {.is_looping = true}}));
                }
                else
                {
                    engine.DestroyVoice(voices[next_destroyed]);
                    ++next_destroyed;
                }
                engine.SetVoicePosition(voices.back(), 0.05);
                engine.Update(0.0);
            }
            CHECK(result->callback_count == 5000);
        }

        CHECK(result->is_output_valid);
        if constexpr (!SDEngine::IS_DEBUG)
        {
            CHECK(result->allocation_count == 0);
        }
        bool is_every_clip_released = true;
        for (const std::weak_ptr<const AudioClipData>& clip : clips)
        {
            is_every_clip_released = is_every_clip_released && clip.expired();
        }
        CHECK(is_every_clip_released);
        CHECK(_CrtCheckMemory() != 0);
    }

    TEST_CASE("audio device: the real device leaves COM balanced on the opening and the closing thread")
    {
        // 装置が無い PC では Open が失敗する。そのときも、スレッドごとの COM の数は合う。
        auto device = SDEngine::Audio::CreateDefaultAudioDevice();
        HRESULT after_open = E_FAIL;
        HRESULT after_close = E_FAIL;
        StartThread("test audio open", [&](std::stop_token) {
            (void)device->Open([](std::span<float>) {});
            // STA で初期化できれば、このスレッドに MTA の初期化が残っていない。
            after_open = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            if (SUCCEEDED(after_open))
            {
                CoUninitialize();
            }
        }).join();
        StartThread("test audio close", [&](std::stop_token) {
            const HRESULT own = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            device->Close();
            // 閉じる処理が余分に終わらせていれば、このスレッドの MTA が外れて、STA で初期化できてしまう。
            after_close = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            if (SUCCEEDED(after_close))
            {
                CoUninitialize();
            }
            if (SUCCEEDED(own))
            {
                CoUninitialize();
            }
        }).join();
        CHECK(after_open == S_OK);
        CHECK(after_close == RPC_E_CHANGED_MODE);
    }
}
