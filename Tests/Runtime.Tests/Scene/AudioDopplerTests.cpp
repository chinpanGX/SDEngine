#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <span>
#include <vector>

#include <doctest/doctest.h>

#include "Audio/AudioFileTestSupport.h"
#include "Common/AllocationCounter.h"
#include "Scene/Audio/AudioVelocity.h"
#include "Scene/AudioTestHelpers.h"
#include "Scene/Physics/PhysicsTestScene.h"
#include "Scene/Transform.h"

using SDEngine::AssetRef;
using SDEngine::Vector3;
using SDEngine::Scene::AudioListener;
using SDEngine::Scene::AudioSource;
using SDEngine::Scene::AudioVelocityTracker;
using SDEngine::Scene::Entity;
using SDEngine::Scene::FrameAdvance;
using SDEngine::Scene::Transform;
using SDEngine::Tests::AUDIO_FRAME_SECONDS;
using SDEngine::Tests::AudioFixture;
using SDEngine::Tests::AudioPositionOf;
using SDEngine::Tests::Near;
using SDEngine::Tests::TestGuid;
using SDEngine::Tests::Audio::CountRisingCrossings;
using SDEngine::Tests::Audio::MakeSineClip;
using SDEngine::Tests::Audio::SAMPLE_RATE;

namespace
{
    // 440 Hz の正弦波。1 秒のものと、くり返さずに測り終えられる 8 秒のもの。
    const AssetRef SINE_CLIP{TestGuid(4960), 0};
    const AssetRef LONG_CLIP{TestGuid(4961), 0};
    const AssetRef RATE_CLIP{TestGuid(4962), 0};
    constexpr double SINE_FREQUENCY = 440.0;
    constexpr double SINE_AMPLITUDE = 0.25;
    constexpr uint32_t LONG_SECONDS = 8;
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    constexpr float POSITIVE_INFINITY = std::numeric_limits<float>::infinity();
    constexpr double SPEED = 34.3;
    constexpr double APPROACH_RATIO = 1.0 / 0.9;
    // 初めの数フレームは、前の位置が無いので測らない。
    constexpr uint32_t SKIPPED_FRAMES = 10;
    constexpr FrameAdvance PLAYING{.run_play_only = true, .is_step = false};
    constexpr FrameAdvance PAUSED{.run_play_only = false, .is_step = false};

    [[nodiscard]] bool IsRatio(double actual, double expected, double tolerance = 0.01)
    {
        INFO("actual = " << actual << ", expected = " << expected);
        return Near(actual / expected, 1.0, tolerance);
    }

    [[nodiscard]] Vector3 Front(double distance)
    {
        return Vector3{0.0f, 0.0f, static_cast<float>(distance)};
    }

    void SetPosition(Entity entity, const Vector3& position)
    {
        entity.Get<Transform>().local_position = position;
    }

    // Min Distance が遠いので、音の大きさは距離で変わらない。
    [[nodiscard]] AudioSource MakeSource(const AssetRef& clip = SINE_CLIP)
    {
        AudioSource source{.audio_clip = clip};
        source.loop = true;
        source.spatial_blend = 1.0f;
        source.min_distance = 500.0f;
        return source;
    }

    [[nodiscard]] std::shared_ptr<const SDEngine::Audio::AudioClipData> MakeRateClip(uint32_t sample_rate,
                                                                                     uint32_t seconds)
    {
        std::vector<float> samples(static_cast<size_t>(sample_rate) * seconds);
        for (size_t index = 0; index < samples.size(); ++index)
        {
            samples[index] =
                SDEngine::Tests::Audio::SineValue(SINE_FREQUENCY * SAMPLE_RATE / static_cast<double>(sample_rate),
                                                  SINE_AMPLITUDE, static_cast<double>(index));
        }
        return SDEngine::Audio::AudioClipData::CreateFromSamples(std::move(samples), 1, sample_rate);
    }

    [[nodiscard]] double MixedSeconds(SDEngine::Scene::SystemRunner& runner)
    {
        return static_cast<double>(runner.GetAudioOutput().GetLastMix().size() / 2) / SAMPLE_RATE;
    }

    // Audio Listener は原点で +Z を向く。
    class Doppler : public AudioFixture
    {
      public:
        explicit Doppler(bool captures = true) : AudioFixture(captures), listener(this->AddListener())
        {
            this->listener.Add<Transform>(Transform{});
            this->provider.Set(SINE_CLIP, MakeSineClip(SINE_FREQUENCY, SINE_AMPLITUDE, SAMPLE_RATE));
        }

        Entity AddAt(const AudioSource& source, const Vector3& position)
        {
            Entity entity = this->AddSource(source);
            entity.Add<Transform>(Transform{.local_position = position});
            return entity;
        }

        // 位置を書いてから呼ぶ。
        void Step(double seconds = AUDIO_FRAME_SECONDS, FrameAdvance advance = PLAYING)
        {
            this->scheduler.BeginFrame();
            this->runner->Run(this->GetScene(), advance, static_cast<float>(seconds));
            this->provider.AdvanceFrame();
        }

        // 1 フレーム進め、再生の位置が進んだ長さ ÷ 混ぜた長さを返す。音は 1 秒のくり返し。
        [[nodiscard]] double StepRatio(Entity source)
        {
            const double before = this->PositionOf(source);
            this->Step();
            const double distance = this->PositionOf(source) - before;
            return (distance < 0.0 ? distance + 1.0 : distance) / MixedSeconds(*this->runner);
        }

        void SetTimeScale(float scale)
        {
            this->runner->GetGameClock().SetTimeScale(scale);
        }

        Entity listener;
    };

    // 時刻（秒）ごとの位置を書く。
    using Move = std::function<void(double)>;

    // 初めの 10 フレームを捨てた 0.5 秒の、左の波形。
    [[nodiscard]] std::vector<float> Record(Doppler& doppler, const Move& move, double seconds = AUDIO_FRAME_SECONDS)
    {
        const uint32_t frame_count = SKIPPED_FRAMES + static_cast<uint32_t>(std::lround(0.5 / seconds));
        std::vector<float> wave;
        for (uint32_t frame = 0; frame < frame_count; ++frame)
        {
            move(frame * seconds);
            doppler.Step(seconds);
            if (frame >= SKIPPED_FRAMES)
            {
                const std::span<const float> mix = doppler.runner->GetAudioOutput().GetLastMix();
                for (size_t index = 0; index < mix.size(); index += 2)
                {
                    wave.push_back(mix[index]);
                }
            }
        }
        return wave;
    }

    [[nodiscard]] double MeasureFrequency(Doppler& doppler, const Move& move, double seconds = AUDIO_FRAME_SECONDS)
    {
        const std::vector<float> wave = Record(doppler, move, seconds);
        REQUIRE(!wave.empty());
        return static_cast<double>(CountRisingCrossings(wave, 1)) * SAMPLE_RATE / static_cast<double>(wave.size());
    }

    // 正面 100 m の音が、speed（近づくと正）で動くときの周波数。
    [[nodiscard]] double SourceFrequency(const AudioSource& value, double speed, double seconds = AUDIO_FRAME_SECONDS)
    {
        Doppler doppler;
        const Entity source = doppler.AddAt(value, Front(100.0));
        return MeasureFrequency(
            doppler, [&](double time) { SetPosition(source, Front(100.0 - speed * time)); }, seconds);
    }

    [[nodiscard]] double ListenerFrequency(double speed, double seconds = AUDIO_FRAME_SECONDS)
    {
        Doppler doppler;
        static_cast<void>(doppler.AddAt(MakeSource(), Front(100.0)));
        return MeasureFrequency(
            doppler, [&](double time) { SetPosition(doppler.listener, Front(speed * time)); }, seconds);
    }

    // 部品の音を空にして、重ねた音だけを鳴らしたときの周波数。
    [[nodiscard]] double ShotFrequency(AudioSource value,
                                       const std::shared_ptr<const SDEngine::Audio::AudioClipData>& clip, double start,
                                       double speed)
    {
        Doppler doppler;
        doppler.provider.Set(LONG_CLIP, clip);
        value.audio_clip = AssetRef{};
        const Entity source = doppler.AddAt(value, Front(start));
        doppler.GetScene().GetOrCreateAudioScene().PlayOneShot(source, LONG_CLIP);
        return MeasureFrequency(doppler, [&](double time) { SetPosition(source, Front(start - speed * time)); });
    }
}

TEST_CASE("audio doppler: a moving source changes the pitch")
{
    CHECK(IsRatio(SourceFrequency(MakeSource(), SPEED), 488.9));
    CHECK(IsRatio(SourceFrequency(MakeSource(), -SPEED), 400.0));
    AudioSource flat = MakeSource();
    flat.doppler_level = 0.0f;
    CHECK(IsRatio(SourceFrequency(flat, SPEED), 440.0));
}

TEST_CASE("audio doppler: the wave stays continuous across frames")
{
    Doppler doppler;
    const Entity source = doppler.AddAt(MakeSource(), Front(100.0));
    const std::vector<float> wave =
        Record(doppler, [&](double time) { SetPosition(source, Front(100.0 - SPEED * time)); });
    const size_t frame_length = SAMPLE_RATE / 60;
    float inner_step = 0.0f;
    float border_step = 0.0f;
    for (size_t index = 1; index < wave.size(); ++index)
    {
        // 混ぜる長さは、丸めで 1 組ずれることがある。
        const size_t place = index % frame_length;
        float& max_step = place <= 1 || place == frame_length - 1 ? border_step : inner_step;
        max_step = std::max(max_step, std::abs(wave[index] - wave[index - 1]));
    }
    INFO("border_step = " << border_step << ", inner_step = " << inner_step);
    CHECK(border_step <= inner_step);
    CHECK(border_step > 0.0f);
}

TEST_CASE("audio doppler: a moving listener changes the pitch")
{
    CHECK(IsRatio(ListenerFrequency(SPEED), 484.0));
    CHECK(IsRatio(ListenerFrequency(-SPEED), 396.0));
}

TEST_CASE("audio doppler: moving together keeps the pitch")
{
    Doppler doppler;
    const Entity source = doppler.AddAt(MakeSource(), Front(100.0));
    CHECK(IsRatio(MeasureFrequency(doppler,
                                   [&](double time) {
                                       SetPosition(source, Front(100.0 + SPEED * time));
                                       SetPosition(doppler.listener, Front(SPEED * time));
                                   }),
                  440.0));
}

TEST_CASE("audio doppler: only the speed along the line counts")
{
    Doppler doppler;
    AudioSource value = MakeSource();
    value.min_distance = 2000.0f;
    const Entity source = doppler.AddAt(value, Vector3{-15.0f, 0.0f, 1000.0f});
    CHECK(IsRatio(MeasureFrequency(doppler,
                                   [&](double time) {
                                       const float x = static_cast<float>(SPEED * time - 15.0);
                                       SetPosition(source, Vector3{x, 0.0f, 1000.0f});
                                   }),
                  440.0));
}

TEST_CASE("audio doppler: a parent moves the source and the listener")
{
    for (const bool moves_listener : {false, true})
    {
        CAPTURE(moves_listener);
        Doppler doppler;
        const Entity source = doppler.AddAt(MakeSource(), Front(100.0));
        Entity parent = doppler.AddEntity();
        parent.Add<Transform>(Transform{});
        REQUIRE(doppler.GetScene().SetParent(moves_listener ? doppler.listener : source, parent, 0).has_value());
        const double direction = moves_listener ? 1.0 : -1.0;
        CHECK(IsRatio(
            MeasureFrequency(doppler, [&](double time) { SetPosition(parent, Front(direction * SPEED * time)); }),
            moves_listener ? 484.0 : 488.9));
    }
}

TEST_CASE("audio doppler: a jump keeps the pitch")
{
    struct Jump
    {
        bool moves_listener;
        double position;
    };
    for (const Jump& jump : {Jump{false, 200.0}, Jump{false, 400.0}, Jump{true, 100.0}})
    {
        CAPTURE(jump.moves_listener);
        CAPTURE(jump.position);
        Doppler doppler;
        const Entity source = doppler.AddAt(MakeSource(), Front(300.0));
        for (uint32_t frame = 0; frame < 20; ++frame)
        {
            CAPTURE(frame);
            if (frame == 10)
            {
                SetPosition(jump.moves_listener ? doppler.listener : source, Front(jump.position));
            }
            CHECK(IsRatio(doppler.StepRatio(source), 1.0, 0.001));
        }
    }
}

TEST_CASE("audio doppler: a jump while moving skips one frame")
{
    Doppler doppler;
    const Entity source = doppler.AddAt(MakeSource(), Front(300.0));
    for (uint32_t frame = 0; frame < 20; ++frame)
    {
        CAPTURE(frame);
        const double start = frame < 10 ? 300.0 : 200.0;
        SetPosition(source, Front(start - SPEED * frame / 60.0));
        CHECK(IsRatio(doppler.StepRatio(source), frame == 0 || frame == 10 ? 1.0 : APPROACH_RATIO));
    }
}

TEST_CASE("audio doppler: a slow jump just under the limit still counts")
{
    Doppler doppler;
    const Entity source = doppler.AddAt(MakeSource(), Front(100.0));
    doppler.Run(5);
    SetPosition(source, Front(105.0));
    CHECK(IsRatio(doppler.StepRatio(source), 343.0 / 643.0));
    CHECK(IsRatio(doppler.StepRatio(source), 1.0));
}

TEST_CASE("audio doppler: the frame length does not matter")
{
    constexpr double SLOW = 1.0 / 30.0;
    constexpr double FAST = 1.0 / 144.0;
    const auto check = [](double slow, double fast, double expected) {
        CHECK(IsRatio(slow, expected));
        CHECK(IsRatio(fast, expected));
        CHECK(IsRatio(slow, fast));
    };
    check(SourceFrequency(MakeSource(), SPEED, SLOW), SourceFrequency(MakeSource(), SPEED, FAST), 488.9);
    check(SourceFrequency(MakeSource(), -SPEED, SLOW), SourceFrequency(MakeSource(), -SPEED, FAST), 400.0);
    check(ListenerFrequency(SPEED, SLOW), ListenerFrequency(SPEED, FAST), 484.0);
}

TEST_CASE("audio doppler: an interpolated body keeps a steady pitch")
{
    SDEngine::Tests::FakeAudioClipProvider provider;
    provider.Set(SINE_CLIP, MakeSineClip(SINE_FREQUENCY, SINE_AMPLITUDE, SAMPLE_RATE));
    SDEngine::Scene::SetAudioClipProvider(&provider);
    {
        SDEngine::Tests::PhysicsTestScene scene;
        scene.GetRunner().GetAudioOutput().SetCaptureEnabled(true);
        Entity listener = scene.Create("Listener", Vector3{});
        listener.Add<AudioListener>(AudioListener{});
        Entity ball = scene.Create("Ball", Front(100.0));
        ball.Add(SDEngine::Scene::SphereCollider{});
        SDEngine::Scene::Rigidbody body;
        body.interpolate = SDEngine::Scene::RigidbodyInterpolation::Interpolate;
        body.use_gravity = false;
        body.linear_damping = 0.0f;
        body.angular_damping = 0.0f;
        ball.Add(body);
        ball.Add<AudioSource>(MakeSource());
        scene.Step();
        scene.SetVelocity(ball, Front(-SPEED));
        for (uint32_t frame = 0; frame < SKIPPED_FRAMES + 144; ++frame)
        {
            const double before = AudioPositionOf(scene.GetRunner(), scene.GetScene(), ball);
            scene.RunFrame(1.0f / 144.0f);
            const double distance = AudioPositionOf(scene.GetRunner(), scene.GetScene(), ball) - before;
            if (frame >= SKIPPED_FRAMES)
            {
                CAPTURE(frame);
                CHECK(IsRatio((distance < 0.0 ? distance + 1.0 : distance) / MixedSeconds(scene.GetRunner()),
                              APPROACH_RATIO));
            }
        }
    }
    SDEngine::Scene::SetAudioClipProvider(nullptr);
}

TEST_CASE("audio doppler: the time scale does not change the pitch")
{
    for (const float scale : {0.5f, 2.0f, 0.0f})
    {
        CAPTURE(scale);
        Doppler doppler;
        doppler.SetTimeScale(scale);
        const Entity source = doppler.AddAt(MakeSource(), Front(100.0));
        // 0 では、1 フレームに 1 m 動かす。
        const double speed = scale > 0.0f ? SPEED * static_cast<double>(scale) : 60.0;
        CHECK(IsRatio(MeasureFrequency(doppler, [&](double time) { SetPosition(source, Front(100.0 - speed * time)); }),
                      scale > 0.0f ? 488.9 : 440.0));
    }
}

TEST_CASE("audio doppler: moving at time scale zero does not leak into the next frame")
{
    Doppler doppler;
    const Entity source = doppler.AddAt(MakeSource(), Front(100.0));
    doppler.Run(2);
    doppler.SetTimeScale(0.0f);
    for (uint32_t frame = 1; frame <= 5; ++frame)
    {
        SetPosition(source, Front(100.0 - frame));
        doppler.Step();
    }
    doppler.SetTimeScale(1.0f);
    CHECK(IsRatio(doppler.StepRatio(source), 1.0));
    SetPosition(source, Front(95.0 - SPEED / 60.0));
    CHECK(IsRatio(doppler.StepRatio(source), APPROACH_RATIO));
}

TEST_CASE("audio doppler: levels scale the change")
{
    struct Row
    {
        float level;
        double speed;
        double ratio;
    };
    constexpr Row ROWS[] = {
        {0.5f, 34.3, 1.0556},   {0.5f, 100.0, 1.2058},  {0.5f, 300.0, 4.4884},  {0.5f, -34.3, 0.9545},
        {0.5f, -100.0, 0.8871}, {0.5f, -300.0, 0.7667}, {2.0f, 34.3, 1.2222},   {2.0f, 100.0, 1.8230},
        {2.0f, 300.0, 14.9535}, {2.0f, -34.3, 0.8182},  {2.0f, -100.0, 0.5485}, {2.0f, -300.0, 0.0669},
        {5.0f, 34.3, 1.5556},   {5.0f, 100.0, 3.0576},  {5.0f, 300.0, 20.833},  {5.0f, -34.3, 0.5455},
        {5.0f, -100.0, 0.0},    {5.0f, -300.0, 0.0},
    };
    for (const Row& row : ROWS)
    {
        CAPTURE(row.level);
        CAPTURE(row.speed);
        Doppler doppler;
        AudioSource value = MakeSource();
        value.doppler_level = row.level;
        const Entity source = doppler.AddAt(value, Front(300.0));
        doppler.Step();
        for (uint32_t frame = 1; frame < 10; ++frame)
        {
            CAPTURE(frame);
            SetPosition(source, Front(300.0 - row.speed * frame / 60.0));
            const double ratio = doppler.StepRatio(source);
            CHECK(std::isfinite(ratio));
            CHECK((row.ratio > 0.0 ? IsRatio(ratio, row.ratio) : Near(ratio, 0.0)));
        }
    }
}

TEST_CASE("audio doppler: broken levels use the default and the range")
{
    const auto ratio_at = [](float level) {
        Doppler doppler;
        AudioSource value = MakeSource();
        value.doppler_level = level;
        const Entity source = doppler.AddAt(value, Front(100.0));
        doppler.Step();
        SetPosition(source, Front(100.0 - SPEED / 60.0));
        return doppler.StepRatio(source);
    };
    CHECK(IsRatio(ratio_at(NOT_A_NUMBER), APPROACH_RATIO));
    CHECK(IsRatio(ratio_at(-1.0f), 1.0));
    CHECK(IsRatio(ratio_at(POSITIVE_INFINITY), 1.5556));
}

TEST_CASE("audio doppler: blend zero keeps the pitch")
{
    AudioSource flat = MakeSource();
    flat.spatial_blend = 0.0f;
    CHECK(IsRatio(SourceFrequency(flat, SPEED), 440.0));
    AudioSource half = MakeSource();
    half.spatial_blend = 0.5f;
    CHECK(IsRatio(SourceFrequency(half, SPEED), 464.4));
}

TEST_CASE("audio doppler: lowering the blend to zero resets the pitch")
{
    Doppler doppler;
    const Entity source = doppler.AddAt(MakeSource(), Front(100.0));
    for (uint32_t frame = 0; frame < 30; ++frame)
    {
        CAPTURE(frame);
        const bool is_flat = frame >= 10 && frame < 20;
        source.Get<AudioSource>().spatial_blend = is_flat ? 0.0f : 1.0f;
        SetPosition(source, Front(100.0 - SPEED * frame / 60.0));
        CHECK(IsRatio(doppler.StepRatio(source), is_flat || frame == 0 ? 1.0 : APPROACH_RATIO));
    }
}

TEST_CASE("audio doppler: a broken position keeps the pitch")
{
    for (const bool breaks_listener : {false, true})
    {
        for (const float broken : {NOT_A_NUMBER, POSITIVE_INFINITY})
        {
            CAPTURE(breaks_listener);
            CAPTURE(broken);
            Doppler doppler;
            AudioSource value = MakeSource();
            value.spread = 90.0f;
            const Entity source = doppler.AddAt(value, Front(100.0));
            const Entity target = breaks_listener ? doppler.listener : source;
            const Entity mover = breaks_listener ? source : doppler.listener;
            for (uint32_t frame = 0; frame < 25; ++frame)
            {
                CAPTURE(frame);
                const double moved = SPEED * frame / 60.0;
                SetPosition(mover, Front(breaks_listener ? 100.0 - moved : moved));
                const bool is_broken = frame >= 5 && frame < 15;
                target.Get<Transform>().local_position.x = is_broken ? broken : 0.0f;
                const double moving_ratio = breaks_listener ? APPROACH_RATIO : 1.1;
                CHECK(IsRatio(doppler.StepRatio(source), is_broken || frame == 0 ? 1.0 : moving_ratio));
            }
        }
    }
}

TEST_CASE("audio doppler: resets do not make a speed")
{
    Doppler doppler;
    const Entity source = doppler.AddAt(MakeSource(), Front(100.0));
    doppler.Run(3);
    SUBCASE("disabled and enabled")
    {
        source.Get<AudioSource>().enabled = false;
        doppler.Step();
        SetPosition(source, Front(95.0));
        source.Get<AudioSource>().enabled = true;
    }
    SUBCASE("paused while the source moves")
    {
        doppler.Step(AUDIO_FRAME_SECONDS, PAUSED);
        SetPosition(source, Front(95.0));
    }
    SUBCASE("paused while the listener moves")
    {
        doppler.Step(AUDIO_FRAME_SECONDS, PAUSED);
        SetPosition(doppler.listener, Front(5.0));
    }
    SUBCASE("another listener")
    {
        Entity other = doppler.AddListener();
        other.Add<Transform>(Transform{.local_position = Front(5.0)});
        doppler.listener.Get<AudioListener>().enabled = false;
    }
    CHECK(IsRatio(doppler.StepRatio(source), 1.0));
    CHECK(IsRatio(doppler.StepRatio(source), 1.0));
}

TEST_CASE("audio doppler: stop and play keep the speed")
{
    Doppler doppler;
    const Entity source = doppler.AddAt(MakeSource(), Front(100.0));
    for (uint32_t frame = 0; frame < 8; ++frame)
    {
        CAPTURE(frame);
        SetPosition(source, Front(100.0 - SPEED * frame / 60.0));
        if (frame == 5)
        {
            SDEngine::Scene::AudioScene& audio = doppler.GetScene().GetOrCreateAudioScene();
            audio.Stop(source);
            audio.Play(source);
            doppler.Step();
            CHECK(IsRatio(doppler.PositionOf(source) / MixedSeconds(*doppler.runner), APPROACH_RATIO));
            continue;
        }
        CHECK(IsRatio(doppler.StepRatio(source), frame == 0 ? 1.0 : APPROACH_RATIO));
    }
}

TEST_CASE("audio doppler: a reversed clip starts from the end while the factor is zero")
{
    Doppler doppler;
    AudioSource value = MakeSource();
    value.pitch = -1.0f;
    value.doppler_level = 5.0f;
    value.play_on_awake = false;
    const Entity source = doppler.AddAt(value, Front(300.0));
    doppler.Step();
    // 100 m/s で離れると、倍率は 0。
    SetPosition(source, Front(300.0 + 100.0 / 60.0));
    doppler.GetScene().GetOrCreateAudioScene().Play(source);
    doppler.Step();
    doppler.Step();
    CHECK(Near(doppler.PositionOf(source), 1.0 - 1.0 / 60.0));
}

TEST_CASE("audio doppler: the limit follows the sample rate")
{
    struct Row
    {
        uint32_t sample_rate;
        double ratio;
    };
    AudioSource value = MakeSource(RATE_CLIP);
    value.doppler_level = 5.0f;
    for (const Row& row : {Row{8000, 35.884}, Row{44100, 22.676}, Row{96000, 10.417}})
    {
        CAPTURE(row.sample_rate);
        Doppler doppler;
        doppler.provider.Set(RATE_CLIP, MakeRateClip(row.sample_rate, 1));
        const Entity source = doppler.AddAt(value, Front(300.0));
        doppler.Step();
        for (uint32_t frame = 1; frame < 10; ++frame)
        {
            SetPosition(source, Front(300.0 - 300.0 * frame / 60.0));
            CHECK(IsRatio(doppler.StepRatio(source), row.ratio));
        }
    }
    CHECK(IsRatio(ShotFrequency(value, MakeRateClip(96000, LONG_SECONDS), 300.0, 300.0), 4583.0));
}

TEST_CASE("audio doppler: one shots and the source pitch are multiplied")
{
    const auto clip = MakeSineClip(SINE_FREQUENCY, SINE_AMPLITUDE, SAMPLE_RATE * LONG_SECONDS);
    for (const float pitch : {2.0f, 3.0f})
    {
        CAPTURE(pitch);
        AudioSource value = MakeSource();
        value.pitch = pitch;
        const double expected = pitch == 2.0f ? 977.8 : 1466.7;
        CHECK(IsRatio(SourceFrequency(value, SPEED), expected));
        CHECK(IsRatio(ShotFrequency(value, clip, 100.0, SPEED), expected));
    }
}

TEST_CASE("audio doppler: moving sources do not allocate")
{
    Doppler doppler(false);
    std::vector<Entity> sources;
    for (uint32_t index = 0; index < 100; ++index)
    {
        AudioSource source = MakeSource();
        source.spread = static_cast<float>(index);
        sources.push_back(doppler.AddAt(source, Vector3{static_cast<float>(index), 0.0f, 1.0f}));
    }
    const auto run = [&](uint32_t frame_count) {
        for (uint32_t frame = 0; frame < frame_count; ++frame)
        {
            for (const Entity source : sources)
            {
                source.Get<Transform>().local_position.z = 1.0f + static_cast<float>(frame % 60);
            }
            doppler.Step();
        }
    };
    run(60);
    REQUIRE(doppler.VoiceCount() == 100);
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    run(600);
    CHECK(SDEngine::Tests::GetThreadAllocationCount() - before == 0);
}

TEST_CASE("audio velocity: the first position has no speed")
{
    const auto is_still = [](const AudioVelocityTracker& tracker) {
        const Vector3& velocity = tracker.GetVelocity();
        return velocity.x == 0.0f && velocity.y == 0.0f && velocity.z == 0.0f && !tracker.HasJumped();
    };
    const Vector3 position{1000.0f, 2.0f, 3.0f};
    for (const float seconds : {0.1f, 0.0f, -0.1f})
    {
        AudioVelocityTracker tracker;
        tracker.Update(position, seconds);
        CHECK(is_still(tracker));
    }
    for (const float seconds : {0.0f, -0.1f})
    {
        AudioVelocityTracker tracker;
        tracker.Update(Vector3{}, 0.1f);
        tracker.Update(position, seconds);
        CHECK(is_still(tracker));
    }
    for (const float broken : {NOT_A_NUMBER, POSITIVE_INFINITY})
    {
        AudioVelocityTracker tracker;
        tracker.Update(Vector3{}, 0.1f);
        tracker.Update(Vector3{0.0f, broken, 0.0f}, 0.1f);
        CHECK(is_still(tracker));
    }
}

TEST_CASE("audio velocity: the previous position after a zero speed")
{
    const auto check = [](AudioVelocityTracker& tracker, float x, float seconds, double expected) {
        tracker.Update(Vector3{x, 0.0f, 0.0f}, seconds);
        CAPTURE(x);
        CHECK(Near(tracker.GetVelocity().x, expected));
        CHECK_FALSE(tracker.HasJumped());
    };
    for (const float stopped : {0.0f, -0.1f})
    {
        AudioVelocityTracker tracker;
        check(tracker, 0.0f, 0.1f, 0.0);
        check(tracker, 1.0f, 0.1f, 10.0);
        check(tracker, 5.0f, stopped, 0.0);
        check(tracker, 6.0f, 0.1f, 10.0);
    }
    for (const float broken : {POSITIVE_INFINITY, NOT_A_NUMBER})
    {
        AudioVelocityTracker tracker;
        check(tracker, 0.0f, 0.1f, 0.0);
        check(tracker, 1.0f, 0.1f, 10.0);
        check(tracker, broken, 0.1f, 0.0);
        check(tracker, 3.0f, 0.1f, 0.0);
        check(tracker, 4.0f, 0.1f, 10.0);
    }
}
