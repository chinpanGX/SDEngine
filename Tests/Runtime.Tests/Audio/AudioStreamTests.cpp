#include <atomic>
#include <latch>
#include <optional>

#include "Audio/AudioDecoder.h"
#include "Audio/AudioFileTestSupport.h"
#include "Common/AllocationCounter.h"
#include "Core/AllocationCounting.h"
#include "Core/Async.h"
#include "Core/Assert.h"
#include "Core/TaskVoid.h"

namespace
{
    using namespace SDEngine::Tests::Audio;

    constexpr uint32_t LONG_FRAMES = SAMPLE_RATE * 12;

    // 12 秒の、少しずつ読む音。
    [[nodiscard]] std::shared_ptr<const AudioClipData> MakeStreamingClip(std::span<const float> samples)
    {
        const auto clip = LoadClip(MakeWavBytes(samples, 1, SAMPLE_RATE), AudioFileFormat::Wav);
        REQUIRE(clip->IsStreaming());
        return clip;
    }

    [[nodiscard]] std::shared_ptr<const AudioClipData> MakeConstantStreamingClip(float value)
    {
        return MakeStreamingClip(std::vector<float>(LONG_FRAMES, value));
    }

    // 440 Hz と 0.1 Hz の正弦波の積の半分。どの位置も、近くの位置と違う値になる。
    [[nodiscard]] std::vector<float> MakeModulatedSamples()
    {
        std::vector<float> samples(LONG_FRAMES);
        for (uint32_t i = 0; i < LONG_FRAMES; ++i)
        {
            samples[i] = FromPcm16(ToPcm16(SineValue(440.0, 1.0, i) * SineValue(0.1, 1.0, i) * 0.5f));
        }
        return samples;
    }

    [[nodiscard]] bool IsInRange(std::span<const float> values, float low, float high)
    {
        return std::ranges::all_of(values, [low, high](float value) { return value >= low && value <= high; });
    }

    [[nodiscard]] std::span<const float> AfterSettle(std::span<const float> interleaved)
    {
        return interleaved.subspan(static_cast<size_t>(SETTLE_FRAMES) * 2);
    }

    SDEngine::TaskVoid BlockWorker(std::latch* release, std::atomic<uint32_t>* blocked_count,
                                   std::atomic<uint32_t>* released_count)
    {
        co_await SDEngine::Async::SwitchToThreadPool();
        blocked_count->fetch_add(1);
        release->wait();
        released_count->fetch_add(1);
    }

    SDEngine::TaskVoid HopToWorker(std::atomic<uint32_t>* done_count)
    {
        co_await SDEngine::Async::SwitchToThreadPool();
        done_count->fetch_add(1);
    }

    [[nodiscard]] bool WaitForCount(const std::atomic<uint32_t>& count, uint32_t expected)
    {
        const auto limit = std::chrono::steady_clock::now() + WAIT_LIMIT;
        while (count.load() < expected)
        {
            if (std::chrono::steady_clock::now() > limit)
            {
                return false;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return true;
    }

    // ThreadPool の列は、初めて使う位置で確保する。1 個ずつ積むだけでは、2 個目より後ろの位置を使わない。
    // 数えているあいだに、2 つの声の読み足しが初めて重なると、確保が起きる。時間で待たずに、先に 8 個を同時に積む。
    void WarmUpThreadPoolQueue(SDEngine::TaskScheduler& scheduler)
    {
        constexpr uint32_t QUEUED_COUNT = 8;
        const uint32_t worker_count = scheduler.GetWorkerCount();
        std::latch release(1);
        std::atomic<uint32_t> blocked_count = 0;
        std::atomic<uint32_t> released_count = 0;
        std::atomic<uint32_t> done_count = 0;
        for (uint32_t index = 0; index < worker_count; ++index)
        {
            BlockWorker(&release, &blocked_count, &released_count).Forget();
        }
        const bool are_blocked = WaitForCount(blocked_count, worker_count);
        for (uint32_t index = 0; index < QUEUED_COUNT; ++index)
        {
            HopToWorker(&done_count).Forget();
        }
        release.count_down();
        // 全部のワーカーが待ちを抜けるまで、latch を壊さない。抜ける前に壊すと、そのワーカーは止まったままになる。
        const bool are_released = WaitForCount(released_count, worker_count);
        REQUIRE(are_blocked);
        REQUIRE(are_released);
        REQUIRE(WaitForCount(done_count, QUEUED_COUNT));
    }

    TEST_CASE("audio stream: a 12 second clip matches the decoded one")
    {
        const std::vector<float> samples = MakeModulatedSamples();
        const auto streamed = MakeStreamingClip(samples);
        const auto decoded = AudioClipData::CreateFromSamples(samples, 1, SAMPLE_RATE);

        StreamRig rig;
        AudioEngine stream_engine{AudioEngineDesc{}};
        AudioEngine decoded_engine{AudioEngineDesc{}};

        VoiceParameters parameters;
        uint32_t max_frames = LONG_FRAMES + SAMPLE_RATE;
        bool finishes = true;
        SUBCASE("to the end")
        {
        }
        SUBCASE("looping for 30 seconds")
        {
            parameters.is_looping = true;
            max_frames = SAMPLE_RATE * 30;
            finishes = false;
        }
        SUBCASE("with a pitch of 1.5")
        {
            parameters.pitch = 1.5f;
        }

        const VoiceId stream_voice = Play(stream_engine, VoiceDesc{.clip = streamed, .parameters = parameters});
        const VoiceId decoded_voice = Play(decoded_engine, VoiceDesc{.clip = decoded, .parameters = parameters});

        float max_difference = 0.0f;
        bool has_sound = false;
        bool finished_together = true;
        bool has_finished = false;
        std::vector<float> stream_output(CHUNK_FRAMES * 2);
        std::vector<float> decoded_output(CHUNK_FRAMES * 2);
        for (uint32_t frame = 0; frame < max_frames; frame += CHUNK_FRAMES)
        {
            rig.Step(stream_engine);
            decoded_engine.Update(0.0);
            REQUIRE(rig.WaitForRefill(stream_engine, stream_voice));
            const bool is_stream_finished = stream_engine.GetVoiceStatus(stream_voice).is_finished;
            const bool is_decoded_finished = decoded_engine.GetVoiceStatus(decoded_voice).is_finished;
            finished_together = finished_together && is_stream_finished == is_decoded_finished;
            if (is_stream_finished || is_decoded_finished)
            {
                has_finished = true;
                break;
            }
            stream_engine.Render(stream_output);
            decoded_engine.Render(decoded_output);
            max_difference = std::max(max_difference, MaxDifference(stream_output, decoded_output));
            has_sound = has_sound || !IsAllZero(stream_output);
        }

        CHECK(max_difference <= 0.001f);
        CHECK(has_sound);
        CHECK(finished_together);
        CHECK(has_finished == finishes);
    }

    TEST_CASE("audio stream: every format loops the same")
    {
        StreamRig rig;
        for (const SampleFile& sample : MONO_SAMPLES)
        {
            CAPTURE(sample.name);
            const std::vector<std::byte> bytes = ReadAudioSample(sample.name);
            const auto streamed = LoadClip(bytes, sample.format, 0.0);
            const auto decoded = LoadClip(bytes, sample.format, 10.0);
            REQUIRE(streamed->IsStreaming());
            REQUIRE_FALSE(decoded->IsStreaming());

            AudioEngine stream_engine{AudioEngineDesc{}};
            AudioEngine decoded_engine{AudioEngineDesc{}};
            const VoiceDesc stream_desc{.clip = streamed, .parameters = VoiceParameters{.is_looping = true}};
            const VoiceDesc decoded_desc{.clip = decoded, .parameters = VoiceParameters{.is_looping = true}};
            const VoiceId stream_voice = Play(stream_engine, stream_desc);
            static_cast<void>(Play(decoded_engine, decoded_desc));

            // 3.5 周。
            const uint32_t frame_count =
                static_cast<uint32_t>(decoded->GetFrameCount() * 7 / 2) / CHUNK_FRAMES * CHUNK_FRAMES;
            const std::vector<float> stream_output = rig.Render(stream_engine, stream_voice, frame_count);
            const std::vector<float> decoded_output = RenderFrames(decoded_engine, frame_count);
            CHECK(MaxDifference(stream_output, decoded_output) <= 0.001f);
            CHECK_FALSE(IsAllZero(stream_output));
        }
    }

    TEST_CASE("audio stream: an OGG clip starts in the middle")
    {
        StreamRig rig;
        const std::vector<std::byte> bytes = ReadAudioSample("sine440_stereo.ogg");
        const auto streamed = LoadClip(bytes, AudioFileFormat::Vorbis, 0.0);
        const auto decoded = LoadClip(bytes, AudioFileFormat::Vorbis, 10.0);
        REQUIRE(streamed->IsStreaming());
        REQUIRE_FALSE(decoded->IsStreaming());

        // 読んで捨てる 1 回分（4096）の前後を含む。
        for (const uint32_t start_frame : {0u, 1u, 4095u, 4096u, 30000u})
        {
            CAPTURE(start_frame);
            const double start_seconds = static_cast<double>(start_frame) / streamed->GetSampleRate();
            AudioEngine stream_engine{AudioEngineDesc{}};
            AudioEngine decoded_engine{AudioEngineDesc{}};
            const VoiceId stream_voice =
                Play(stream_engine, VoiceDesc{.clip = streamed, .start_position_seconds = start_seconds});
            static_cast<void>(
                Play(decoded_engine, VoiceDesc{.clip = decoded, .start_position_seconds = start_seconds}));

            const uint32_t frame_count = CHUNK_FRAMES * 20;
            const std::vector<float> stream_output = rig.Render(stream_engine, stream_voice, frame_count);
            const std::vector<float> decoded_output = RenderFrames(decoded_engine, frame_count);
            CHECK(MaxDifference(stream_output, decoded_output) <= 0.001f);
            CHECK_FALSE(IsAllZero(stream_output));
        }
    }

    // 声を通すと、位置を移す所がワーカーの進み方で変わる。そのため、デコーダーを直に確かめる。
    TEST_CASE("audio stream: an OGG decoder seeks from the middle")
    {
        const std::vector<std::byte> bytes = ReadAudioSample("sine440_stereo.ogg");
        const auto decoded = LoadClip(bytes, AudioFileFormat::Vorbis);
        const std::span<const float> expected = decoded->GetSamples();
        auto opened = SDEngine::Audio::AudioDecoder::Open(bytes, AudioFileFormat::Vorbis);
        REQUIRE(opened.has_value());
        SDEngine::Audio::AudioDecoder& decoder = **opened;
        REQUIRE(decoder.GetChannelCount() == 2);

        const auto check_read = [&](uint64_t first_frame, uint64_t frame_count) {
            CAPTURE(first_frame);
            std::vector<float> output(frame_count * 2);
            REQUIRE(decoder.Read(output) == frame_count);
            CHECK(MaxDifference(output, expected.subspan(first_frame * 2, frame_count * 2)) <= 0.001f);
        };
        check_read(0, 10000);
        // 前へ。今の位置（10000）からの差だけを捨てる。
        REQUIRE(decoder.Seek(20000));
        check_read(20000, 4096);
        // 後ろへ。初めから読み直す。
        REQUIRE(decoder.Seek(5000));
        check_read(5000, 4096);
    }

    TEST_CASE("audio stream: rendering never decodes")
    {
        StreamRig rig;
        AudioEngine engine{AudioEngineDesc{}};
        const VoiceId voice = Play(engine, MakeConstantStreamingClip(0.5f));
        REQUIRE(rig.WaitUntilFull(engine, voice));

        // スケジューラを進めないので、読み足しは起きない。読み終えた 4 秒を使い切る。
        constexpr uint32_t FRAME_COUNT = SAMPLE_RATE * 8;
        std::vector<float> output(static_cast<size_t>(FRAME_COUNT) * 2, -2.0f);
        const uint64_t allocations_before = SDEngine::Tests::GetThreadAllocationCount();
        for (uint32_t frame = 0; frame < FRAME_COUNT; frame += CHUNK_FRAMES)
        {
            engine.Update(0.0);
            engine.Render(std::span<float>(output).subspan(static_cast<size_t>(frame) * 2, CHUNK_FRAMES * 2));
        }
        const uint64_t allocation_count = SDEngine::Tests::GetThreadAllocationCount() - allocations_before;

        const std::span<const float> values(output);
        const size_t audible_end = static_cast<size_t>(SAMPLE_RATE * 39 / 10) * 2;
        const size_t silent_begin = static_cast<size_t>(SAMPLE_RATE * 41 / 10) * 2;
        CHECK(IsInRange(AfterSettle(values.first(audible_end)), 0.499f, 0.501f));
        CHECK(IsAllZero(values.subspan(silent_begin)));
        CHECK(MaxStep(0.0f, 0.0f, values) <= 0.01f);
        const double stopped_position = engine.GetVoiceStatus(voice).position_seconds;
        CHECK(std::abs(stopped_position - 4.0) <= 0.05);
        if constexpr (SDEngine::IS_DEBUG)
        {
            MESSAGE("allocations while rendering: ", allocation_count);
        }
        else
        {
            CHECK(allocation_count == 0);
        }

        REQUIRE(rig.WaitUntilFull(engine, voice));
        const std::vector<float> resumed = RenderFrames(engine, SAMPLE_RATE / 2);
        CHECK(MaxStep(0.0f, 0.0f, resumed) <= 0.01f);
        CHECK(IsInRange(AfterSettle(resumed), 0.499f, 0.501f));
        CHECK(std::abs(engine.GetVoiceStatus(voice).position_seconds - (stopped_position + 0.5)) <= 0.05);
    }

    TEST_CASE("audio stream: a short buffer fades without stale samples")
    {
        // 輪を 1 周したあとに古い値を読むと、初めの -0.5 が鳴る。
        std::vector<float> samples(LONG_FRAMES, 0.5f);
        std::fill_n(samples.begin(), SAMPLE_RATE / 2, -0.5f);

        StreamRig rig;
        AudioEngine engine{AudioEngineDesc{}};
        const VoiceId voice = Play(engine, MakeStreamingClip(samples));
        REQUIRE(rig.WaitUntilFull(engine, voice));

        // 残りは 480 フレーム。
        const std::vector<float> played = RenderFrames(engine, CHUNK_FRAMES * 399);
        REQUIRE(played[played.size() - 2] == doctest::Approx(0.5f));

        VoiceParameters parameters;
        parameters.pitch = 0.1f;
        engine.SetVoiceParameters(voice, parameters);
        engine.Update(0.0);
        const std::vector<float> slow = RenderOnly(engine, CHUNK_FRAMES);

        parameters.pitch = 3.0f;
        engine.SetVoiceParameters(voice, parameters);
        engine.Update(0.0);
        const std::vector<float> fast = RenderOnly(engine, CHUNK_FRAMES);
        const double fast_position = engine.GetVoiceStatus(voice).position_seconds;

        REQUIRE(rig.WaitUntilFull(engine, voice));
        const std::vector<float> refilled = RenderOnly(engine, CHUNK_FRAMES);

        CHECK(IsInRange(slow, 0.0f, 0.501f));
        CHECK(IsInRange(fast, 0.0f, 0.501f));
        CHECK(IsInRange(refilled, 0.0f, 0.501f));
        CHECK(MaxStep(0.5f, 0.5f, slow) <= 0.01f);
        CHECK(MaxStep(slow[slow.size() - 2], slow[slow.size() - 1], fast) <= 0.01f);
        CHECK(MaxStep(fast[fast.size() - 2], fast[fast.size() - 1], refilled) <= 0.01f);
        CHECK(IsAllZero(AfterSettle(fast)));
        CHECK(fast_position <= 4.0);
        CHECK(fast_position >= 3.99);
        CHECK(IsInRange(AfterSettle(refilled), 0.499f, 0.501f));
    }

    TEST_CASE("audio stream: a returned device waits for the refill")
    {
        StreamRig rig;
        auto device = std::make_unique<FakeAudioDevice>(std::vector<bool>{});
        FakeAudioDevice* const fake = device.get();
        AudioEngine engine{AudioEngineDesc{.device = std::move(device)}};
        engine.OpenDevice();
        WaitForDeviceOpen(engine);
        const VoiceId voice = Play(engine, MakeConstantStreamingClip(0.5f));
        REQUIRE(rig.WaitUntilFull(engine, voice));

        for (uint32_t index = 0; index < 30; ++index)
        {
            engine.Update(1.0 / 60.0);
            static_cast<void>(fake->Pull(800));
        }
        // 装置が止まる。エンジンが自分で位置を進め、読み終えた波形を追い越す。
        for (uint32_t index = 0; index < 300; ++index)
        {
            UpdateAndWait(engine, 1.0 / 60.0);
        }
        const double advanced_position = engine.GetVoiceStatus(voice).position_seconds;
        CHECK(std::abs(advanced_position - 5.5) <= 0.05);

        const std::vector<float> starved = fake->Pull(CHUNK_FRAMES);
        CHECK(IsAllZero(starved));
        CHECK(engine.GetVoiceStatus(voice).position_seconds == advanced_position);

        REQUIRE(rig.WaitUntilFull(engine, voice));
        const std::vector<float> refilled = fake->Pull(CHUNK_FRAMES);
        CHECK(MaxStep(0.0f, 0.0f, refilled) <= 0.01f);
        CHECK(IsInRange(AfterSettle(refilled), 0.499f, 0.501f));
    }

    TEST_CASE("audio stream: steady playback does not allocate")
    {
        StreamRig rig;
        AudioEngine engine{AudioEngineDesc{}};
        const auto clip = MakeConstantStreamingClip(0.25f);
        const VoiceDesc desc{.clip = clip, .parameters = VoiceParameters{.is_looping = true}};
        const VoiceId first = Play(engine, desc);
        const VoiceId second = Play(engine, desc);

        std::vector<float> output(800 * 2);
        for (uint32_t frame = 0; frame < 120; ++frame)
        {
            rig.Step(engine);
            REQUIRE(rig.WaitForRefill(engine, first));
            REQUIRE(rig.WaitForRefill(engine, second));
            engine.Render(output);
        }
        WarmUpThreadPoolQueue(rig.scheduler);
        const double position_before = engine.GetVoiceStatus(first).position_seconds;

        // 数えているあいだは、doctest のマクロを使わない。マクロが確保するため。
        bool has_waited = true;
        SDEngine::AllocationCounting::BeginRegion();
        for (uint32_t frame = 0; frame < 600; ++frame)
        {
            rig.Step(engine);
            has_waited = rig.WaitForRefill(engine, first) && has_waited;
            has_waited = rig.WaitForRefill(engine, second) && has_waited;
            engine.Render(output);
        }
        SDEngine::AllocationCounting::EndRegion();
        const uint64_t allocation_count = SDEngine::AllocationCounting::GetCount();

        CHECK(has_waited);
        CHECK_FALSE(IsAllZero(output));
        // 12 秒の音をくり返す。10 秒進むと、位置は 2 秒戻って見える。
        const double advanced = std::fmod(engine.GetVoiceStatus(first).position_seconds - position_before + 12.0, 12.0);
        CHECK(std::abs(advanced - 10.0) <= 0.05);
        if constexpr (SDEngine::IS_DEBUG)
        {
            MESSAGE("allocations in 600 frames: ", allocation_count);
        }
        else
        {
            CHECK(allocation_count == 0);
        }
    }

    TEST_CASE("audio stream: a destroyed voice releases the clip")
    {
        std::shared_ptr<const AudioClipData> clip = MakeConstantStreamingClip(0.5f);
        const std::weak_ptr<const AudioClipData> weak_clip = clip;

        SUBCASE("the voice is destroyed while the worker reads")
        {
            StreamRig rig;
            AudioEngine engine{AudioEngineDesc{}};
            const VoiceId voice = Play(engine, clip);
            clip.reset();
            rig.Step(engine);
            engine.DestroyVoice(voice);

            const auto limit = std::chrono::steady_clock::now() + WAIT_LIMIT;
            while (!weak_clip.expired() && std::chrono::steady_clock::now() < limit)
            {
                rig.Step(engine);
                static_cast<void>(RenderOnly(engine, CHUNK_FRAMES));
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            CHECK(weak_clip.expired());
        }

        SUBCASE("the engine and the scheduler are destroyed with a playing voice")
        {
            {
                StreamRig rig;
                {
                    AudioEngine engine{AudioEngineDesc{}};
                    static_cast<void>(Play(engine, clip));
                    clip.reset();
                    rig.Step(engine);
                    static_cast<void>(RenderOnly(engine, CHUNK_FRAMES));
                }
            }
            CHECK(weak_clip.expired());
        }
    }

    TEST_CASE("audio stream: negative pitch is refused")
    {
        StreamRig rig;
        AudioLogCapture log;
        AudioEngine engine{AudioEngineDesc{}};
        const VoiceId voice = Play(
            engine, VoiceDesc{.clip = MakeConstantStreamingClip(0.5f), .parameters = VoiceParameters{.pitch = -1.0f}});

        const std::vector<float> output = RenderFrames(engine, CHUNK_FRAMES * 10);

        CHECK(engine.GetVoiceStatus(voice).is_finished);
        CHECK(log.warnings.size() == 1);
        CHECK(log.errors.empty());
        CHECK(IsAllZero(output));
    }

    TEST_CASE("audio stream: time advances without a device")
    {
        // スケジューラは、読むコルーチンを始めるために要る。進めないので、読み足しは起きない。
        StreamRig rig;
        AudioEngine engine{AudioEngineDesc{}};
        const VoiceId voice = Play(engine, MakeConstantStreamingClip(0.5f));

        for (uint32_t index = 0; index < 360; ++index)
        {
            engine.Update(1.0 / 60.0);
        }
        CHECK(std::abs(engine.GetVoiceStatus(voice).position_seconds - 6.0) <= 0.001);

        for (uint32_t index = 0; index < 360; ++index)
        {
            engine.Update(1.0 / 60.0);
        }
        CHECK(engine.GetVoiceStatus(voice).is_finished);
    }
}
