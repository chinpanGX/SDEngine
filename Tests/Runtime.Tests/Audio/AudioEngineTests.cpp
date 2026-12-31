#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <span>
#include <vector>

#include <doctest/doctest.h>

#include "Audio/AudioFileTestSupport.h"
#include "Audio/AudioTestSupport.h"
#include "Common/AllocationCounter.h"
#include "Core/Assert.h"

namespace SDEngine::Tests::Audio
{

    namespace
    {
        // 左のチャンネルの、frame 番目の値。
        [[nodiscard]] float Left(const std::vector<float>& output, uint32_t frame)
        {
            return output[static_cast<size_t>(frame) * 2];
        }

        [[nodiscard]] float Right(const std::vector<float>& output, uint32_t frame)
        {
            return output[static_cast<size_t>(frame) * 2 + 1];
        }

        [[nodiscard]] uint32_t FrameCount(const std::vector<float>& output)
        {
            return static_cast<uint32_t>(output.size() / 2);
        }

        void CheckSettled(const std::vector<float>& output, float expected_left, float expected_right)
        {
            float max_left_error = 0.0f;
            float max_right_error = 0.0f;
            for (uint32_t frame = SETTLE_FRAMES; frame < FrameCount(output); ++frame)
            {
                max_left_error = std::max(max_left_error, std::abs(Left(output, frame) - expected_left));
                max_right_error = std::max(max_right_error, std::abs(Right(output, frame) - expected_right));
            }
            CHECK(max_left_error <= 0.001f);
            CHECK(max_right_error <= 0.001f);
        }
    }

    TEST_CASE("audio engine: constant voices add up and clip")
    {
        const auto clip = MakeConstantClip(0.5f, SAMPLE_RATE);
        for (uint32_t voice_count = 1; voice_count <= 3; ++voice_count)
        {
            CAPTURE(voice_count);
            AudioEngine engine{AudioEngineDesc{}};
            for (uint32_t i = 0; i < voice_count; ++i)
            {
                (void)Play(engine, clip);
            }
            const std::vector<float> output = RenderFrames(engine, CHUNK_FRAMES);
            const float expected = std::min(1.0f, 0.5f * static_cast<float>(voice_count));
            CheckSettled(output, expected, expected);
        }
    }

    TEST_CASE("audio engine: gains apply per channel")
    {
        AudioEngine engine{AudioEngineDesc{}};
        SUBCASE("a mono clip is scaled by the volume and by each gain")
        {
            (void)Play(engine, VoiceDesc{.clip = MakeConstantClip(0.5f, SAMPLE_RATE),
                                         .parameters = {.volume = 0.5f, .left_gain = 0.25f, .right_gain = 0.0f}});
            CheckSettled(RenderFrames(engine, CHUNK_FRAMES), 0.0625f, 0.0f);
        }
        SUBCASE("a stereo clip keeps its channels apart")
        {
            std::vector<float> samples(static_cast<size_t>(SAMPLE_RATE) * 2);
            for (uint32_t frame = 0; frame < SAMPLE_RATE; ++frame)
            {
                samples[static_cast<size_t>(frame) * 2] = 0.5f;
                samples[static_cast<size_t>(frame) * 2 + 1] = -0.25f;
            }
            (void)Play(engine, AudioClipData::CreateFromSamples(std::move(samples), 2, SAMPLE_RATE));
            CheckSettled(RenderFrames(engine, CHUNK_FRAMES), 0.5f, -0.25f);
        }
    }

    TEST_CASE("audio engine: pitch changes the length")
    {
        AudioEngine engine{AudioEngineDesc{}};
        const VoiceId voice =
            Play(engine, VoiceDesc{.clip = MakeConstantClip(0.5f, SAMPLE_RATE), .parameters = {.pitch = 2.0f}});
        const std::vector<float> output = RenderUntilFinished(engine, voice, SAMPLE_RATE * 3);
        CHECK(engine.GetVoiceStatus(voice).is_finished);
        CHECK(std::abs(static_cast<int64_t>(FrameCount(output)) - 24000) <= CHUNK_FRAMES);
    }

    TEST_CASE("audio engine: negative pitch plays backwards")
    {
        AudioEngine engine{AudioEngineDesc{}};
        const VoiceId voice = Play(engine, VoiceDesc{.clip = MakeRampClip(SAMPLE_RATE),
                                                     .parameters = {.pitch = -1.0f},
                                                     .start_position_seconds = 1.0});
        const std::vector<float> output = RenderUntilFinished(engine, voice, SAMPLE_RATE * 3);
        CHECK(engine.GetVoiceStatus(voice).is_finished);
        CHECK(std::abs(static_cast<int64_t>(FrameCount(output)) - 48000) <= CHUNK_FRAMES);

        REQUIRE(FrameCount(output) >= 47000);
        float max_error = 0.0f;
        for (uint32_t frame = SETTLE_FRAMES; frame < 47000; ++frame)
        {
            const float expected = static_cast<float>(47999 - frame) / static_cast<float>(SAMPLE_RATE);
            max_error = std::max(max_error, std::abs(Left(output, frame) - expected));
        }
        CHECK(max_error <= 0.001f);
    }

    TEST_CASE("audio engine: pitch 2 doubles the frequency")
    {
        AudioEngine engine{AudioEngineDesc{}};
        (void)Play(engine, VoiceDesc{.clip = MakeSineClip(440.0, 0.5, SAMPLE_RATE * 2), .parameters = {.pitch = 2.0f}});
        const std::vector<float> output = RenderFrames(engine, 24480);

        uint32_t rising_count = 0;
        for (uint32_t frame = SETTLE_FRAMES + 1; frame <= SETTLE_FRAMES + 24000; ++frame)
        {
            if (Left(output, frame - 1) < 0.0f && Left(output, frame) >= 0.0f)
            {
                ++rising_count;
            }
        }
        CHECK(std::abs(static_cast<int32_t>(rising_count) - 440) <= 4);
    }

    TEST_CASE("audio engine: loops join without a step")
    {
        constexpr uint32_t CLIP_FRAMES = 4800;
        float pitch = 1.0f;
        SUBCASE("pitch 1")
        {
            pitch = 1.0f;
        }
        SUBCASE("pitch 0.7")
        {
            pitch = 0.7f;
        }
        SUBCASE("pitch -1")
        {
            pitch = -1.0f;
        }

        AudioEngine engine{AudioEngineDesc{}};
        (void)Play(engine, VoiceDesc{.clip = MakeSineClip(440.0, 0.5, CLIP_FRAMES),
                                     .parameters = {.pitch = pitch, .is_looping = true}});
        // 3 周より少し長く混ぜる。
        const uint32_t frame_count =
            (static_cast<uint32_t>(3.0 * CLIP_FRAMES / std::abs(pitch)) / CHUNK_FRAMES + 1) * CHUNK_FRAMES;
        const std::vector<float> output = RenderFrames(engine, frame_count);

        // 出力の frame 番目が、波形を何周したあとの値か。値が変わる所が、つなぎ目。
        const auto lap = [pitch](uint32_t frame) {
            return std::floor(static_cast<double>(frame) * static_cast<double>(pitch) / CLIP_FRAMES);
        };
        float max_step_at_joins = 0.0f;
        float max_step_elsewhere = 0.0f;
        uint32_t join_count = 0;
        for (uint32_t frame = SETTLE_FRAMES + 2; frame + 2 < frame_count; ++frame)
        {
            const float step = std::abs(Left(output, frame) - Left(output, frame - 1));
            const bool is_near_join = lap(frame - 2) != lap(frame + 1);
            if (lap(frame - 1) != lap(frame))
            {
                ++join_count;
            }
            if (is_near_join)
            {
                max_step_at_joins = std::max(max_step_at_joins, step);
            }
            else
            {
                max_step_elsewhere = std::max(max_step_elsewhere, step);
            }
        }
        CHECK(join_count >= 2);
        CHECK(max_step_elsewhere > 0.0f);
        CHECK(max_step_at_joins <= max_step_elsewhere + 0.00001f);

        if (pitch == 1.0f)
        {
            float max_error = 0.0f;
            for (uint32_t frame = SETTLE_FRAMES; frame < frame_count; ++frame)
            {
                const float expected = SineValue(440.0, 0.5, frame % CLIP_FRAMES);
                max_error = std::max(max_error, std::abs(Left(output, frame) - expected));
            }
            CHECK(max_error <= 0.001f);
        }
    }

    TEST_CASE("audio engine: changes are smooth")
    {
        AudioEngine engine{AudioEngineDesc{}};
        const VoiceId voice = Play(engine, MakeConstantClip(0.5f, SAMPLE_RATE));
        const std::vector<float> before = RenderFrames(engine, CHUNK_FRAMES);
        const float last_left = Left(before, CHUNK_FRAMES - 1);
        const float last_right = Right(before, CHUNK_FRAMES - 1);
        REQUIRE(last_left == doctest::Approx(0.5f).epsilon(0.001));

        constexpr uint32_t AFTER_FRAMES = 1920;
        // 20 ms より後ろ。
        constexpr uint32_t SILENT_FROM = 960;
        SUBCASE("destroying a voice fades it out")
        {
            engine.DestroyVoice(voice);
            const std::vector<float> after = RenderFrames(engine, AFTER_FRAMES);
            CHECK(MaxStep(last_left, last_right, after) <= 0.01f);
            CHECK(IsAllZero(std::span<const float>(after).subspan(static_cast<size_t>(SILENT_FROM) * 2)));
        }
        SUBCASE("pausing a voice fades it out")
        {
            engine.SetVoicePaused(voice, true);
            const std::vector<float> after = RenderFrames(engine, AFTER_FRAMES);
            CHECK(MaxStep(last_left, last_right, after) <= 0.01f);
            CHECK(IsAllZero(std::span<const float>(after).subspan(static_cast<size_t>(SILENT_FROM) * 2)));
        }
        SUBCASE("a volume change is a ramp")
        {
            engine.SetVoiceParameters(voice, VoiceParameters{.volume = 0.2f});
            const std::vector<float> after = RenderFrames(engine, AFTER_FRAMES);
            CHECK(MaxStep(last_left, last_right, after) <= 0.01f);
            CHECK(Left(after, AFTER_FRAMES - 1) == doctest::Approx(0.1f).epsilon(0.001));
            CHECK(Right(after, AFTER_FRAMES - 1) == doctest::Approx(0.1f).epsilon(0.001));
        }
        SUBCASE("a position change crosses over from the old sound")
        {
            engine.SetVoicePosition(voice, 0.5);
            const std::vector<float> after = RenderFrames(engine, AFTER_FRAMES);
            CHECK(MaxStep(last_left, last_right, after) <= 0.01f);
            float max_error = 0.0f;
            for (uint32_t frame = 0; frame < AFTER_FRAMES; ++frame)
            {
                max_error = std::max(max_error, std::abs(Left(after, frame) - 0.5f));
                max_error = std::max(max_error, std::abs(Right(after, frame) - 0.5f));
            }
            CHECK(max_error <= 0.001f);
        }
    }

    TEST_CASE("audio engine: a paused voice continues")
    {
        AudioEngine engine{AudioEngineDesc{}};
        const VoiceId voice = Play(engine, MakeRampClip(SAMPLE_RATE));
        (void)RenderFrames(engine, 4800);

        engine.SetVoicePaused(voice, true);
        (void)RenderFrames(engine, CHUNK_FRAMES);
        const double paused_position = engine.GetVoiceStatus(voice).position_seconds;
        for (uint32_t chunk = 1; chunk < 50; ++chunk)
        {
            (void)RenderFrames(engine, CHUNK_FRAMES);
            REQUIRE(engine.GetVoiceStatus(voice).position_seconds == paused_position);
        }
        CHECK_FALSE(engine.GetVoiceStatus(voice).is_finished);

        engine.SetVoicePaused(voice, false);
        const std::vector<float> resumed = RenderFrames(engine, 4800);
        engine.Update(0.0);
        CHECK(std::abs(engine.GetVoiceStatus(voice).position_seconds - 0.2) <= 0.01);
        CHECK_FALSE(engine.GetVoiceStatus(voice).is_finished);
        // 続きから鳴っている。初めからなら、値は 0.1 より小さい。
        CHECK(Left(resumed, 4799) > 0.15f);
    }

    TEST_CASE("audio engine: positions at and after the end")
    {
        AudioEngine engine{AudioEngineDesc{}};
        const auto clip = MakeRampClip(SAMPLE_RATE);

        SUBCASE("a finished voice stays finished")
        {
            const VoiceId voice = Play(engine, clip);
            (void)RenderUntilFinished(engine, voice, SAMPLE_RATE * 2);
            REQUIRE(engine.GetVoiceStatus(voice).is_finished);

            engine.SetVoicePosition(voice, 0.5);
            engine.SetVoiceParameters(voice, VoiceParameters{.is_looping = true});
            engine.SetVoicePaused(voice, false);
            const std::vector<float> output = RenderFrames(engine, 960);
            CHECK(IsAllZero(output));
            const VoiceStatus status = engine.GetVoiceStatus(voice);
            CHECK(status.is_finished);
            CHECK(status.position_seconds == 0.0);
            CHECK(engine.GetVoiceCount() == 1);
            engine.DestroyVoice(voice);
            CHECK(engine.GetVoiceCount() == 0);
        }
        SUBCASE("starting at the end without looping finishes in silence")
        {
            const VoiceId voice = Play(engine, VoiceDesc{.clip = clip, .start_position_seconds = 1.0});
            const std::vector<float> output = RenderFrames(engine, CHUNK_FRAMES);
            engine.Update(0.0);
            CHECK(IsAllZero(output));
            CHECK(engine.GetVoiceStatus(voice).is_finished);
        }
        SUBCASE("starting at the end with looping starts from the beginning")
        {
            (void)Play(engine,
                       VoiceDesc{.clip = clip, .parameters = {.is_looping = true}, .start_position_seconds = 1.0});
            const std::vector<float> output = RenderFrames(engine, 960);
            float max_error = 0.0f;
            for (uint32_t frame = SETTLE_FRAMES; frame < 960; ++frame)
            {
                const float expected = static_cast<float>(frame) / static_cast<float>(SAMPLE_RATE);
                max_error = std::max(max_error, std::abs(Left(output, frame) - expected));
            }
            CHECK(max_error <= 0.001f);
        }
        SUBCASE("starting at the end with a negative pitch starts from the last frame")
        {
            (void)Play(engine, VoiceDesc{.clip = clip,
                                         .parameters = {.pitch = -1.0f, .is_looping = true},
                                         .start_position_seconds = 1.0});
            const std::vector<float> output = RenderFrames(engine, 960);
            float max_error = 0.0f;
            for (uint32_t frame = SETTLE_FRAMES; frame < 960; ++frame)
            {
                const float expected = static_cast<float>(47999 - frame) / static_cast<float>(SAMPLE_RATE);
                max_error = std::max(max_error, std::abs(Left(output, frame) - expected));
            }
            CHECK(max_error <= 0.001f);
        }
    }

    TEST_CASE("audio engine: a voice that ran past the end reports a position inside the clip")
    {
        AudioEngine engine{AudioEngineDesc{}};
        constexpr uint32_t CLIP_FRAMES = 1000;
        const double clip_seconds = static_cast<double>(CLIP_FRAMES) / SAMPLE_RATE;
        const auto clip = MakeRampClip(CLIP_FRAMES);

        VoiceDesc desc{.clip = clip};
        SUBCASE("forwards")
        {
            desc.parameters.pitch = 0.7f;
        }
        SUBCASE("backwards")
        {
            desc.parameters.pitch = -0.7f;
            desc.start_position_seconds = clip_seconds;
        }
        SUBCASE("silent forwards")
        {
            desc.parameters.volume = 0.0f;
            desc.parameters.pitch = 0.7f;
        }
        SUBCASE("silent backwards")
        {
            desc.parameters.volume = 0.0f;
            desc.parameters.pitch = -0.7f;
            desc.start_position_seconds = clip_seconds;
        }
        const VoiceId voice = Play(engine, desc);
        engine.Update(0.0);
        // 音のスレッドが声を終わらせてから、次の Update までのあいだを作る。
        (void)RenderOnly(engine, CHUNK_FRAMES * 5);

        const VoiceStatus status = engine.GetVoiceStatus(voice);
        REQUIRE_FALSE(status.is_finished);
        CHECK(status.position_seconds >= 0.0);
        CHECK(status.position_seconds <= clip_seconds);
        // 読んだ位置は、そのまま戻せる。
        engine.SetVoicePosition(voice, status.position_seconds);
    }

    TEST_CASE("audio engine: the 33rd voice is chosen by the rule")
    {
        constexpr uint32_t VOICE_COUNT = 33;
        // 番号は 1 から数える。
        uint32_t expected_silent_number = 0;
        std::vector<VoiceParameters> parameters(VOICE_COUNT);
        SUBCASE("a larger priority number loses before the volume is compared")
        {
            for (VoiceParameters& each : parameters)
            {
                each.volume = 0.5f;
            }
            parameters[6].volume = 1.0f;
            parameters[6].priority = 200;
            expected_silent_number = 7;
        }
        SUBCASE("the quietest voice loses")
        {
            parameters[4].volume = 0.1f;
            expected_silent_number = 5;
        }
        SUBCASE("the newest voice loses")
        {
            expected_silent_number = 33;
        }

        AudioEngine engine{AudioEngineDesc{}};
        const auto clip = MakeConstantClip(1.0f / 64.0f, SAMPLE_RATE);
        std::vector<VoiceId> voices;
        for (const VoiceParameters& each : parameters)
        {
            voices.push_back(Play(engine, VoiceDesc{.clip = clip, .parameters = each}));
        }
        (void)RenderFrames(engine, 4800);

        std::vector<uint32_t> silent_numbers;
        for (uint32_t i = 0; i < VOICE_COUNT; ++i)
        {
            if (!engine.GetVoiceStatus(voices[i]).is_mixed)
            {
                silent_numbers.push_back(i + 1);
            }
        }
        REQUIRE(silent_numbers.size() == 1);
        CHECK(silent_numbers[0] == expected_silent_number);

        const VoiceId silent_voice = voices[expected_silent_number - 1];
        CHECK(std::abs(engine.GetVoiceStatus(silent_voice).position_seconds - 0.1) <= 0.01);

        // 1 番は、どの場合も混ぜている。
        engine.DestroyVoice(voices[0]);
        engine.Update(0.0);
        CHECK(engine.GetVoiceStatus(silent_voice).is_mixed);
        (void)RenderFrames(engine, CHUNK_FRAMES);
        CHECK(engine.GetVoiceStatus(silent_voice).position_seconds > 0.105);
    }

    TEST_CASE("audio engine: the 513th voice is refused")
    {
        AudioWarningCapture warnings;
        AudioEngine engine{AudioEngineDesc{}};
        const auto clip = MakeConstantClip(0.5f, CHUNK_FRAMES);
        std::vector<VoiceId> voices;
        for (uint32_t i = 0; i < 512; ++i)
        {
            voices.push_back(Play(engine, clip));
        }
        for (uint32_t i = 0; i < 2; ++i)
        {
            const auto refused = engine.CreateVoice(VoiceDesc{.clip = clip});
            REQUIRE_FALSE(refused.has_value());
            CHECK(refused.error() == AudioError::VoiceLimitExceeded);
        }
        CHECK(warnings.count == 1);
        CHECK(engine.GetVoiceCount() == 512);

        engine.DestroyVoice(voices[100]);
        CHECK(engine.CreateVoice(VoiceDesc{.clip = clip}).has_value());
        CHECK(engine.GetVoiceCount() == 512);
        CHECK(warnings.count == 1);
    }

    TEST_CASE("audio engine: a reused slot reports the requested position")
    {
        AudioEngine engine{AudioEngineDesc{}};
        const auto clip = MakeConstantClip(0.5f, SAMPLE_RATE);
        const auto position = [&engine](VoiceId voice) { return engine.GetVoiceStatus(voice).position_seconds; };
        constexpr double TOLERANCE = 0.0001;

        // 枠の数より多く回して、使い終えた枠を使い回させる。
        for (uint32_t i = 0; i < 1100; ++i)
        {
            const VoiceId voice = Play(engine, VoiceDesc{.clip = clip, .start_position_seconds = 0.25});
            REQUIRE(std::abs(position(voice) - 0.25) <= TOLERANCE);
            engine.Update(0.0);
            REQUIRE(std::abs(position(voice) - 0.25) <= TOLERANCE);
            (void)RenderOnly(engine, CHUNK_FRAMES);
            REQUIRE(std::abs(position(voice) - 0.26) <= TOLERANCE);
            engine.SetVoicePosition(voice, 0.75);
            REQUIRE(std::abs(position(voice) - 0.75) <= TOLERANCE);
            engine.Update(0.0);
            REQUIRE(std::abs(position(voice) - 0.75) <= TOLERANCE);
            (void)RenderOnly(engine, CHUNK_FRAMES);
            REQUIRE(std::abs(position(voice) - 0.76) <= TOLERANCE);

            engine.DestroyVoice(voice);
            engine.Update(0.0);
            (void)RenderOnly(engine, CHUNK_FRAMES);
            engine.Update(0.0);
        }
    }

    TEST_CASE("audio engine: a clip is released on the main thread after the fade")
    {
        AudioEngine engine{AudioEngineDesc{}};

        SUBCASE("a destroyed voice keeps its clip until the fade ends")
        {
            std::shared_ptr<const AudioClipData> clip = MakeConstantClip(0.5f, SAMPLE_RATE);
            const std::weak_ptr<const AudioClipData> weak_clip = clip;
            const VoiceId voice = Play(engine, std::move(clip));
            (void)RenderFrames(engine, CHUNK_FRAMES);

            engine.DestroyVoice(voice);
            engine.Update(0.0);
            CHECK_FALSE(weak_clip.expired());
            (void)RenderOnly(engine, 960);
            engine.Update(0.0);
            CHECK(weak_clip.expired());
        }
        SUBCASE("a voice that played to the end lets its clip go")
        {
            std::shared_ptr<const AudioClipData> clip = MakeConstantClip(0.5f, 4800);
            const std::weak_ptr<const AudioClipData> weak_clip = clip;
            const VoiceId voice = Play(engine, std::move(clip));
            (void)RenderFrames(engine, CHUNK_FRAMES);
            CHECK_FALSE(weak_clip.expired());
            (void)RenderUntilFinished(engine, voice, SAMPLE_RATE);
            CHECK(engine.GetVoiceStatus(voice).is_finished);
            CHECK(weak_clip.expired());
        }
        SUBCASE("slots come back while the position changes every frame")
        {
            const VoiceId voice = Play(engine, MakeConstantClip(0.5f, SAMPLE_RATE));
            std::vector<float> output;
            for (uint32_t i = 0; i < 2000; ++i)
            {
                engine.SetVoicePosition(voice, 0.1);
                output = RenderFrames(engine, CHUNK_FRAMES);
            }
            CHECK(Left(output, CHUNK_FRAMES - 1) == doctest::Approx(0.5f).epsilon(0.001));
            CHECK_FALSE(engine.GetVoiceStatus(voice).is_finished);
        }
    }

    TEST_CASE("audio engine: playing does not allocate")
    {
        constexpr uint32_t VOICE_COUNT = 100;
        constexpr uint32_t FRAME_COUNT = 600;
        AudioEngine engine{AudioEngineDesc{}};
        const auto clip = MakeSineClip(440.0, 0.5, 4800);
        const VoiceDesc desc{.clip = clip, .parameters = {.volume = 0.01f, .is_looping = true}};
        std::vector<VoiceId> voices;
        for (uint32_t i = 0; i < VOICE_COUNT; ++i)
        {
            voices.push_back(Play(engine, desc));
        }
        std::vector<float> output(800 * 2);
        engine.Update(0.0);
        engine.Render(output);

        const uint64_t allocations_before = SDEngine::Tests::GetThreadAllocationCount();
        for (uint32_t frame = 0; frame < FRAME_COUNT; ++frame)
        {
            VoiceParameters parameters = desc.parameters;
            parameters.volume = 0.01f + 0.00001f * static_cast<float>(frame);
            parameters.pitch = 1.0f + 0.001f * static_cast<float>(frame);
            for (const VoiceId voice : voices)
            {
                engine.SetVoiceParameters(voice, parameters);
            }
            engine.Update(0.0);
            engine.Render(output);

            VoiceId& replaced = voices[frame % VOICE_COUNT];
            engine.DestroyVoice(replaced);
            const auto created = engine.CreateVoice(desc);
            if (created.has_value())
            {
                replaced = *created;
            }
        }
        const uint64_t allocation_count = SDEngine::Tests::GetThreadAllocationCount() - allocations_before;

        CHECK(engine.GetVoiceCount() == VOICE_COUNT);
        CHECK_FALSE(IsAllZero(output));
        if constexpr (SDEngine::IS_DEBUG)
        {
            MESSAGE("allocations in 600 frames: ", allocation_count);
        }
        else
        {
            CHECK(allocation_count == 0);
        }

        // 100 個の声を 10 ms 分混ぜる時間。値を見るだけで、合否には使わない。
        std::vector<float> one_period(CHUNK_FRAMES * 2);
        engine.Update(0.0);
        const auto start = std::chrono::steady_clock::now();
        engine.Render(one_period);
        const auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start);
        MESSAGE("mixing 100 voices for 480 frames took ", elapsed.count(), " ms");
    }

    TEST_CASE("audio engine: invalid arguments are reported")
    {
        const ThrowingAssertionHandler handler;
        AudioEngine engine{AudioEngineDesc{}};
        const auto clip = MakeConstantClip(0.5f, SAMPLE_RATE);
        const VoiceId voice = Play(engine, clip);
        const uint32_t voice_count = engine.GetVoiceCount();

        SUBCASE("an empty clip")
        {
            CHECK_THROWS_AS((void)engine.CreateVoice(VoiceDesc{}), AssertionFailure);
        }
        SUBCASE("a pitch that is not a number")
        {
            const VoiceDesc desc{.clip = clip, .parameters = {.pitch = std::numeric_limits<float>::quiet_NaN()}};
            CHECK_THROWS_AS((void)engine.CreateVoice(desc), AssertionFailure);
        }
        SUBCASE("a negative volume")
        {
            CHECK_THROWS_AS(engine.SetVoiceParameters(voice, VoiceParameters{.volume = -0.5f}), AssertionFailure);
        }
        SUBCASE("a destroyed voice")
        {
            const VoiceId destroyed = Play(engine, clip);
            engine.DestroyVoice(destroyed);
            CHECK_THROWS_AS(engine.SetVoicePaused(destroyed, true), AssertionFailure);
        }
        SUBCASE("a position before the beginning")
        {
            CHECK_THROWS_AS(engine.SetVoicePosition(voice, -0.1), AssertionFailure);
        }
        SUBCASE("a position after the end")
        {
            CHECK_THROWS_AS(engine.SetVoicePosition(voice, 1.1), AssertionFailure);
        }
        SUBCASE("a start position before the beginning")
        {
            const VoiceDesc desc{.clip = clip, .start_position_seconds = -0.1};
            CHECK_THROWS_AS((void)engine.CreateVoice(desc), AssertionFailure);
        }
        SUBCASE("a start position after the end")
        {
            const VoiceDesc desc{.clip = clip, .start_position_seconds = 1.1};
            CHECK_THROWS_AS((void)engine.CreateVoice(desc), AssertionFailure);
        }
        SUBCASE("a clip with three channels")
        {
            CHECK_THROWS_AS((void)AudioClipData::CreateFromSamples(std::vector<float>(300, 0.0f), 3, SAMPLE_RATE),
                            AssertionFailure);
        }
        SUBCASE("a clip without samples")
        {
            CHECK_THROWS_AS((void)AudioClipData::CreateFromSamples({}, 1, SAMPLE_RATE), AssertionFailure);
        }
        SUBCASE("rendering from an engine that has a device")
        {
            AudioEngine engine_with_device{
                AudioEngineDesc{.device = std::make_unique<FakeAudioDevice>(std::vector<bool>{})}};
            std::vector<float> output(CHUNK_FRAMES * 2);
            CHECK_THROWS_AS(engine_with_device.Render(output), AssertionFailure);
        }

        CHECK(assertion_failure_count == 1);
        CHECK(engine.GetVoiceCount() == voice_count);
        // 位置を誤って受けていれば、ここで変わる。
        CHECK(engine.GetVoiceStatus(voice).position_seconds == 0.0);
    }

    namespace
    {
        // 左と右が、それぞれ一定の値のステレオの波形（左右を交互に並べたもの）。
        [[nodiscard]] std::vector<float> MakeStereoSamples(float left, float right, uint32_t frame_count)
        {
            std::vector<float> samples(static_cast<size_t>(frame_count) * 2);
            for (uint32_t frame = 0; frame < frame_count; ++frame)
            {
                samples[static_cast<size_t>(frame) * 2] = left;
                samples[static_cast<size_t>(frame) * 2 + 1] = right;
            }
            return samples;
        }
    }

    TEST_CASE("audio engine: cross gains mix the channels")
    {
        AudioEngine engine{AudioEngineDesc{}};
        VoiceParameters parameters{.left_gain = 0.5f,
                                   .right_gain = 0.25f,
                                   .left_to_right_gain = 0.125f,
                                   .right_to_left_gain = 0.75f,
                                   .is_looping = true};
        SUBCASE("a stereo clip")
        {
            (void)Play(engine, VoiceDesc{.clip = AudioClipData::CreateFromSamples(
                                             MakeStereoSamples(0.5f, 0.25f, SAMPLE_RATE), 2, SAMPLE_RATE),
                                         .parameters = parameters});
            const std::vector<float> output = RenderFrames(engine, CHUNK_FRAMES * 2);
            // 左 = 0.5 × 0.5 + 0.25 × 0.75。右 = 0.25 × 0.25 + 0.5 × 0.125。
            CHECK(Left(output, CHUNK_FRAMES * 2 - 1) == doctest::Approx(0.4375f).epsilon(0.001));
            CHECK(Right(output, CHUNK_FRAMES * 2 - 1) == doctest::Approx(0.125f).epsilon(0.001));
        }
        SUBCASE("a mono clip without cross gains is unchanged")
        {
            parameters.left_to_right_gain = 0.0f;
            parameters.right_to_left_gain = 0.0f;
            (void)Play(engine, VoiceDesc{.clip = MakeConstantClip(0.5f, SAMPLE_RATE), .parameters = parameters});
            const std::vector<float> output = RenderFrames(engine, CHUNK_FRAMES * 2);
            CHECK(Left(output, CHUNK_FRAMES * 2 - 1) == 0.25f);
            CHECK(Right(output, CHUNK_FRAMES * 2 - 1) == 0.125f);
        }
        SUBCASE("a streaming stereo clip")
        {
            StreamRig rig;
            const auto clip = LoadClip(MakeWavBytes(MakeStereoSamples(0.5f, 0.25f, SAMPLE_RATE * 12), 2, SAMPLE_RATE),
                                       AudioFileFormat::Wav);
            REQUIRE(clip->IsStreaming());
            const VoiceId voice = Play(engine, VoiceDesc{.clip = clip, .parameters = parameters});
            std::vector<float> output(static_cast<size_t>(CHUNK_FRAMES) * 2);
            for (uint32_t chunk = 0; chunk < 4; ++chunk)
            {
                rig.Step(engine);
                REQUIRE(rig.WaitForRefill(engine, voice));
                engine.Render(output);
            }
            CHECK(Left(output, CHUNK_FRAMES - 1) == doctest::Approx(0.4375f).epsilon(0.001));
            CHECK(Right(output, CHUNK_FRAMES - 1) == doctest::Approx(0.125f).epsilon(0.001));
        }
    }

    TEST_CASE("audio engine: cross gains fade out with the voice")
    {
        AudioEngine engine{AudioEngineDesc{}};
        std::shared_ptr<const AudioClipData> clip =
            AudioClipData::CreateFromSamples(MakeStereoSamples(0.5f, 0.25f, SAMPLE_RATE), 2, SAMPLE_RATE);
        const std::weak_ptr<const AudioClipData> weak_clip = clip;
        // 同じ側の倍率は 0。聞こえるのは、混ぜる倍率の分だけ。
        const VoiceId voice = Play(engine, VoiceDesc{.clip = std::move(clip),
                                                     .parameters = VoiceParameters{.volume = 0.5f,
                                                                                   .left_gain = 0.0f,
                                                                                   .right_gain = 0.0f,
                                                                                   .left_to_right_gain = 0.5f,
                                                                                   .right_to_left_gain = 0.5f,
                                                                                   .is_looping = true,
                                                                                   .priority = 200}});
        const std::vector<float> before = RenderFrames(engine, CHUNK_FRAMES);
        const float last_left = Left(before, CHUNK_FRAMES - 1);
        const float last_right = Right(before, CHUNK_FRAMES - 1);
        REQUIRE(last_left == doctest::Approx(0.0625f).epsilon(0.001));
        REQUIRE(last_right == doctest::Approx(0.125f).epsilon(0.001));

        constexpr uint32_t AFTER_FRAMES = 1920;
        // 20 ms より後ろ。
        constexpr uint32_t SILENT_FROM = 960;
        SUBCASE("destroying the voice")
        {
            engine.DestroyVoice(voice);
            const std::vector<float> after = RenderFrames(engine, AFTER_FRAMES);
            CHECK(MaxStep(last_left, last_right, after) <= 0.01f);
            CHECK(IsAllZero(std::span<const float>(after).subspan(static_cast<size_t>(SILENT_FROM) * 2)));
            engine.Update(0.0);
            CHECK(weak_clip.expired());
        }
        SUBCASE("pausing the voice")
        {
            engine.SetVoicePaused(voice, true);
            const std::vector<float> after = RenderFrames(engine, AFTER_FRAMES);
            CHECK(MaxStep(last_left, last_right, after) <= 0.01f);
            CHECK(IsAllZero(std::span<const float>(after).subspan(static_cast<size_t>(SILENT_FROM) * 2)));
            engine.Update(0.0);
            const double position = engine.GetVoiceStatus(voice).position_seconds;
            (void)RenderFrames(engine, AFTER_FRAMES);
            engine.Update(0.0);
            CHECK(engine.GetVoiceStatus(voice).position_seconds == position);
        }
        SUBCASE("losing its place to voices that come first")
        {
            for (uint32_t index = 0; index < SDEngine::Audio::MAX_MIXED_VOICES; ++index)
            {
                (void)Play(engine, VoiceDesc{.clip = MakeConstantClip(0.5f, SAMPLE_RATE),
                                             .parameters = VoiceParameters{.volume = 0.0f, .priority = 0}});
            }
            const std::vector<float> after = RenderFrames(engine, AFTER_FRAMES);
            CHECK(MaxStep(last_left, last_right, after) <= 0.01f);
            CHECK(IsAllZero(std::span<const float>(after).subspan(static_cast<size_t>(SILENT_FROM) * 2)));
            CHECK_FALSE(engine.GetVoiceStatus(voice).is_mixed);
        }
    }
}
