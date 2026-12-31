#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <vector>

#include <doctest/doctest.h>

#include "Scene/Audio/AudioSource.h"
#include "Scene/Audio/AudioSpatialMath.h"
#include "Scene/AudioTestHelpers.h"

using SDEngine::Curve;
using SDEngine::CurveKey;
using SDEngine::Vector3;
using SDEngine::Scene::AudioRolloffMode;
using SDEngine::Scene::AudioSource;
using SDEngine::Scene::AudioSpatialState;
using SDEngine::Scene::AudioVoiceGains;
using SDEngine::Scene::ComputeDopplerPitch;
using SDEngine::Scene::ComputeRolloff;
using SDEngine::Scene::ComputeSpreadGains;
using SDEngine::Scene::ComputeStereoGains;
using SDEngine::Scene::ComputeVoiceGains;
using SDEngine::Scene::PanGains;
using SDEngine::Scene::SpreadGains;
using SDEngine::Tests::Near;

namespace
{
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    constexpr float POSITIVE_INFINITY = std::numeric_limits<float>::infinity();
    constexpr float CENTER = 0.70711f;
    constexpr double GAIN_TOLERANCE = 0.005;
    // Loop の、ファイルでの値。
    constexpr int32_t LOOP_INFINITY = 4;

    [[nodiscard]] AudioSource MakeSource(AudioRolloffMode mode, float min_distance, float max_distance)
    {
        AudioSource source;
        source.spatial_blend = 1.0f;
        source.volume_rolloff = mode;
        source.min_distance = min_distance;
        source.max_distance = max_distance;
        return source;
    }

    // 点 (0, 1)、(0.5, 0.25)、(1, 0.5)。傾きは 0。
    [[nodiscard]] Curve MakeDipCurve()
    {
        return Curve{.keys = {CurveKey{.time = 0.0f, .value = 1.0f}, CurveKey{.time = 0.5f, .value = 0.25f},
                              CurveKey{.time = 1.0f, .value = 0.5f}}};
    }

    [[nodiscard]] Vector3 Toward(double right_degrees, double up_degrees, float distance)
    {
        const double yaw = right_degrees * std::numbers::pi / 180.0;
        const double pitch = up_degrees * std::numbers::pi / 180.0;
        return Vector3{static_cast<float>(std::sin(yaw) * std::cos(pitch)) * distance,
                       static_cast<float>(std::sin(pitch)) * distance,
                       static_cast<float>(std::cos(yaw) * std::cos(pitch)) * distance};
    }

    void CheckGains(const Vector3& offset, float left, float right, double tolerance)
    {
        const PanGains gains = ComputeStereoGains(offset);
        INFO("offset = (" << offset.x << ", " << offset.y << ", " << offset.z << "), left = " << gains.left
                          << ", right = " << gains.right);
        CHECK(Near(gains.left, left, tolerance));
        CHECK(Near(gains.right, right, tolerance));
        CHECK(Near(gains.left * gains.left + gains.right * gains.right, 1.0, 0.0001));
    }

    // 広げたモノラルの音を、減衰なしで鳴らしたときの左右。
    void CheckSpread(const Vector3& offset, float spread, double left, double right, double tolerance = 0.001)
    {
        AudioSource source = MakeSource(AudioRolloffMode::Logarithmic, 1.0f, 500.0f);
        source.spread = spread;
        const AudioVoiceGains gains =
            ComputeVoiceGains(source, 1, AudioSpatialState{.gains = ComputeSpreadGains(offset, spread)});
        INFO("spread = " << spread << ", left = " << gains.left << ", right = " << gains.right << ", expected = ("
                         << left << ", " << right << ")");
        CHECK(Near(gains.left, left, tolerance));
        CHECK(Near(gains.right, right, tolerance));
        CHECK(gains.left_to_right == 0.0f);
        CHECK(gains.right_to_left == 0.0f);
    }

    [[nodiscard]] bool IsUnit(float value)
    {
        return std::isfinite(value) && value >= 0.0f && value <= 1.0f;
    }
}

TEST_CASE("audio spatial: logarithmic rolloff")
{
    const AudioSource source = MakeSource(AudioRolloffMode::Logarithmic, 1.0f, 500.0f);
    CHECK(Near(ComputeRolloff(source, 0.5f), 1.0));
    CHECK(Near(ComputeRolloff(source, 1.0f), 1.0));
    CHECK(Near(ComputeRolloff(source, 2.0f), 0.5));
    CHECK(Near(ComputeRolloff(source, 4.0f), 0.25));
    CHECK(Near(ComputeRolloff(source, 10.0f), 0.1));
    CHECK(Near(ComputeRolloff(source, 600.0f), 0.001667, 0.00001));
}

TEST_CASE("audio spatial: logarithmic rolloff scales with the min distance")
{
    const AudioSource source = MakeSource(AudioRolloffMode::Logarithmic, 2.0f, 500.0f);
    CHECK(Near(ComputeRolloff(source, 1.0f), 1.0));
    CHECK(Near(ComputeRolloff(source, 2.0f), 1.0));
    CHECK(Near(ComputeRolloff(source, 8.0f), 0.25));
}

TEST_CASE("audio spatial: min and max distances do not clamp each other")
{
    const AudioSource logarithmic = MakeSource(AudioRolloffMode::Logarithmic, 10.0f, 5.0f);
    CHECK(Near(ComputeRolloff(logarithmic, 5.0f), 1.0));
    CHECK(Near(ComputeRolloff(logarithmic, 10.0f), 1.0));
    CHECK(Near(ComputeRolloff(logarithmic, 20.0f), 0.5));

    AudioSource custom = MakeSource(AudioRolloffMode::Custom, 10.0f, 5.0f);
    custom.volume_rolloff_curve = MakeDipCurve();
    CHECK(Near(ComputeRolloff(custom, 2.5f), 0.25));
    CHECK(Near(ComputeRolloff(custom, 5.0f), 0.5));
    CHECK(Near(ComputeRolloff(custom, 10.0f), 0.5));
}

TEST_CASE("audio spatial: linear rolloff")
{
    const AudioSource source = MakeSource(AudioRolloffMode::Linear, 1.0f, 11.0f);
    CHECK(Near(ComputeRolloff(source, 1.0f), 1.0));
    CHECK(Near(ComputeRolloff(source, 6.0f), 0.5));
    CHECK(ComputeRolloff(source, 11.0f) == 0.0f);
    CHECK(ComputeRolloff(source, 20.0f) == 0.0f);
}

TEST_CASE("audio spatial: custom rolloff uses the distance over the max distance")
{
    AudioSource source = MakeSource(AudioRolloffMode::Custom, 3.0f, 10.0f);
    source.volume_rolloff_curve = MakeDipCurve();
    CHECK(Near(ComputeRolloff(source, 0.0f), 1.0));
    CHECK(Near(ComputeRolloff(source, 5.0f), 0.25));
    CHECK(Near(ComputeRolloff(source, 10.0f), 0.5));
    CHECK(Near(ComputeRolloff(source, 20.0f), 0.5));
}

TEST_CASE("audio spatial: the default custom curve falls from 1 to 0")
{
    const AudioSource source = MakeSource(AudioRolloffMode::Custom, 1.0f, 10.0f);
    CHECK(Near(ComputeRolloff(source, 0.0f), 1.0));
    CHECK(Near(ComputeRolloff(source, 5.0f), 0.5));
    CHECK(ComputeRolloff(source, 10.0f) == 0.0f);
    CHECK(ComputeRolloff(source, 30.0f) == 0.0f);
}

TEST_CASE("audio spatial: custom rolloff stays between 0 and 1")
{
    AudioSource source = MakeSource(AudioRolloffMode::Custom, 1.0f, 10.0f);
    SUBCASE("values outside the range are clamped")
    {
        source.volume_rolloff_curve =
            Curve{.keys = {CurveKey{.time = 0.0f, .value = -1.0f}, CurveKey{.time = 1.0f, .value = 3.0f}}};
        CHECK(ComputeRolloff(source, 0.0f) == 0.0f);
        CHECK(ComputeRolloff(source, 10.0f) == 1.0f);
    }
    SUBCASE("a curve without keys is silent")
    {
        source.volume_rolloff_curve = Curve{};
        CHECK(ComputeRolloff(source, 5.0f) == 0.0f);
    }
    SUBCASE("a key that is not a number is silent")
    {
        source.volume_rolloff_curve = Curve{
            .keys = {CurveKey{.time = 0.0f, .value = NOT_A_NUMBER}, CurveKey{.time = 1.0f, .value = NOT_A_NUMBER}}};
        CHECK(ComputeRolloff(source, 0.0f) == 0.0f);
        CHECK(ComputeRolloff(source, 5.0f) == 0.0f);
    }
    SUBCASE("a looping curve stops at the max distance")
    {
        source.volume_rolloff_curve = MakeDipCurve();
        source.volume_rolloff_curve.post_infinity = LOOP_INFINITY;
        // くり返しに従うと、横軸 0.5 の 0.25 になる。
        CHECK(Near(ComputeRolloff(source, 15.0f), 0.5));
    }
}

TEST_CASE("audio spatial: gains at the measured directions")
{
    for (const float distance : {1.0f, 50.0f})
    {
        CheckGains(Toward(90.0, 0.0, distance), 0.0f, 1.0f, GAIN_TOLERANCE);
        CheckGains(Toward(-90.0, 0.0, distance), 1.0f, 0.0f, GAIN_TOLERANCE);
        CheckGains(Toward(0.0, 0.0, distance), CENTER, CENTER, GAIN_TOLERANCE);
        CheckGains(Toward(180.0, 0.0, distance), CENTER, CENTER, GAIN_TOLERANCE);
        CheckGains(Toward(45.0, 0.0, distance), 0.2588f, 0.9659f, GAIN_TOLERANCE);
        CheckGains(Toward(-45.0, 0.0, distance), 0.9659f, 0.2588f, GAIN_TOLERANCE);
    }
}

TEST_CASE("audio spatial: gains between the front and the side match unity")
{
    struct Measured
    {
        double degrees;
        float left;
        float right;
    };
    constexpr Measured MEASURED[] = {{10.0, 0.6149f, 0.7886f}, {20.0, 0.5151f, 0.8571f}, {30.0, 0.4114f, 0.9114f},
                                     {40.0, 0.3085f, 0.9512f}, {50.0, 0.2114f, 0.9774f}, {60.0, 0.1260f, 0.9920f},
                                     {70.0, 0.0586f, 0.9983f}, {80.0, 0.0151f, 0.9999f}};
    for (const Measured& measured : MEASURED)
    {
        CheckGains(Toward(measured.degrees, 0.0, 1.0f), measured.left, measured.right, 0.001);
        CheckGains(Toward(180.0 - measured.degrees, 0.0, 1.0f), measured.left, measured.right, 0.001);
    }
    // 真右から、上と下へ。
    for (const double sign : {1.0, -1.0})
    {
        CheckGains(Toward(90.0, 30.0 * sign, 1.0f), 0.1260f, 0.9920f, 0.001);
        CheckGains(Toward(90.0, 60.0 * sign, 1.0f), 0.4114f, 0.9114f, 0.001);
        CheckGains(Toward(90.0, 90.0 * sign, 1.0f), CENTER, CENTER, 0.001);
    }
    CheckGains(Toward(0.0, 60.0, 1.0f), CENTER, CENTER, 0.001);
}

TEST_CASE("audio spatial: degenerate values stay finite")
{
    SUBCASE("the same position is the center")
    {
        CheckGains(Vector3{}, CENTER, CENTER, 0.0001);
    }
    SUBCASE("an offset that is not finite is the center")
    {
        for (const float broken : {NOT_A_NUMBER, POSITIVE_INFINITY, -POSITIVE_INFINITY})
        {
            CheckGains(Vector3{broken, 0.0f, 1.0f}, CENTER, CENTER, 0.0001);
            CheckGains(Vector3{1.0f, broken, 0.0f}, CENTER, CENTER, 0.0001);
            CheckGains(Vector3{1.0f, 0.0f, broken}, CENTER, CENTER, 0.0001);
        }
    }
    SUBCASE("a min distance of 0")
    {
        const AudioSource logarithmic = MakeSource(AudioRolloffMode::Logarithmic, 0.0f, 500.0f);
        CHECK(ComputeRolloff(logarithmic, 0.0f) == 1.0f);
        CHECK(ComputeRolloff(logarithmic, 1.0f) == 0.0f);
        const AudioSource linear = MakeSource(AudioRolloffMode::Linear, 0.0f, 10.0f);
        CHECK(ComputeRolloff(linear, 0.0f) == 1.0f);
        CHECK(Near(ComputeRolloff(linear, 1.0f), 0.9));
        const AudioSource custom = MakeSource(AudioRolloffMode::Custom, 0.0f, 10.0f);
        CHECK(ComputeRolloff(custom, 0.0f) == 1.0f);
        // 既定の曲線（傾き 0 のエルミート）の、横軸 0.1 の値。
        CHECK(Near(ComputeRolloff(custom, 1.0f), 0.972));
    }
    SUBCASE("a linear max distance at or under the min distance is 1 up to the min distance and 0 after it")
    {
        for (const float max_distance : {0.0f, 2.0f, 5.0f})
        {
            const AudioSource source = MakeSource(AudioRolloffMode::Linear, 5.0f, max_distance);
            CHECK(ComputeRolloff(source, 0.0f) == 1.0f);
            CHECK(ComputeRolloff(source, 5.0f) == 1.0f);
            CHECK(ComputeRolloff(source, 5.5f) == 0.0f);
            CHECK(ComputeRolloff(source, 100.0f) == 0.0f);
        }
    }
    SUBCASE("a custom max distance of 0 reads the left end of the curve")
    {
        AudioSource source = MakeSource(AudioRolloffMode::Custom, 1.0f, 0.0f);
        source.volume_rolloff_curve = MakeDipCurve();
        CHECK(ComputeRolloff(source, 0.0f) == 1.0f);
        CHECK(ComputeRolloff(source, 7.0f) == 1.0f);
    }
    SUBCASE("every broken value gives a finite rolloff and finite gains")
    {
        const float values[] = {0.0f, 1.0f, 5.0f, -3.0f, POSITIVE_INFINITY, -POSITIVE_INFINITY, NOT_A_NUMBER};
        for (const AudioRolloffMode mode :
             {AudioRolloffMode::Logarithmic, AudioRolloffMode::Linear, AudioRolloffMode::Custom})
        {
            for (const float min_distance : values)
            {
                for (const float max_distance : values)
                {
                    for (const float distance : values)
                    {
                        AudioSource source = MakeSource(mode, min_distance, max_distance);
                        const float rolloff = ComputeRolloff(source, distance);
                        INFO("min = " << min_distance << ", max = " << max_distance << ", distance = " << distance
                                      << ", rolloff = " << rolloff);
                        CHECK(IsUnit(rolloff));
                        if (!std::isfinite(distance))
                        {
                            CHECK(rolloff == 0.0f);
                        }
                        for (const float blend : {0.5f, 1.0f, NOT_A_NUMBER, POSITIVE_INFINITY})
                        {
                            source.spatial_blend = blend;
                            const AudioSpatialState state{.rolloff = rolloff,
                                                          .gains = ComputeSpreadGains(Vector3{}, 0.0f)};
                            for (const uint32_t channel_count : {1U, 2U})
                            {
                                const AudioVoiceGains gains = ComputeVoiceGains(source, channel_count, state);
                                CHECK(IsUnit(gains.left));
                                CHECK(IsUnit(gains.right));
                                CHECK(IsUnit(gains.left_to_right));
                                CHECK(IsUnit(gains.right_to_left));
                            }
                        }
                    }
                }
            }
        }
    }
    SUBCASE("distances that are not a number use the defaults")
    {
        const AudioSource source = MakeSource(AudioRolloffMode::Linear, NOT_A_NUMBER, NOT_A_NUMBER);
        // 既定は Min 1、Max 500。
        CHECK(ComputeRolloff(source, 1.0f) == 1.0f);
        CHECK(Near(ComputeRolloff(source, 250.5f), 0.5));
        CHECK(ComputeRolloff(source, 500.0f) == 0.0f);
    }
}

TEST_CASE("audio spatial: spread turns the side")
{
    const Vector3 right{1.0f, 0.0f, 0.0f};
    const Vector3 left{-1.0f, 0.0f, 0.0f};
    CheckSpread(right, 0.0f, 0.0, 1.0, 0.01);
    CheckSpread(right, 180.0f, CENTER, CENTER, 0.01);
    CheckSpread(right, 360.0f, 1.0, 0.0, 0.01);
    CheckSpread(left, 0.0f, 1.0, 0.0, 0.01);
    CheckSpread(left, 180.0f, CENTER, CENTER, 0.01);
    CheckSpread(left, 360.0f, 0.0, 1.0, 0.01);
}

TEST_CASE("audio spatial: spread between the fixed angles matches unity")
{
    struct Row
    {
        float spread;
        PanGains right;
        PanGains diagonal;
        PanGains front;
    };
    constexpr Row ROWS[] = {
        {45.0f, {0.0734f, 0.9973f}, {0.2814f, 0.9347f}, {0.6807f, 0.6807f}},
        {90.0f, {0.2588f, 0.9659f}, {0.3536f, 0.8536f}, {0.6124f, 0.6124f}},
        {135.0f, {0.4894f, 0.8721f}, {0.4728f, 0.7433f}, {0.5354f, 0.5354f}},
        {180.0f, {0.7071f, 0.7071f}, {0.6124f, 0.6124f}, {0.5f, 0.5f}},
        {270.0f, {0.9659f, 0.2588f}, {0.8536f, 0.3536f}, {0.6124f, 0.6124f}},
    };
    for (const Row& row : ROWS)
    {
        CheckSpread(Toward(90.0, 0.0, 1.0f), row.spread, row.right.left, row.right.right);
        CheckSpread(Toward(45.0, 0.0, 1.0f), row.spread, row.diagonal.left, row.diagonal.right);
        CheckSpread(Toward(0.0, 0.0, 1.0f), row.spread, row.front.left, row.front.right);
    }
    CheckSpread(Toward(90.0, 60.0, 1.0f), 90.0f, 0.5079, 0.8614);
}

TEST_CASE("audio spatial: spread gains stay finite")
{
    std::vector<Vector3> offsets{Vector3{}};
    for (const float broken : {NOT_A_NUMBER, POSITIVE_INFINITY, -POSITIVE_INFINITY})
    {
        offsets.push_back(Vector3{broken, 0.0f, 1.0f});
        offsets.push_back(Vector3{1.0f, broken, 0.0f});
        offsets.push_back(Vector3{1.0f, 0.0f, broken});
    }
    for (const Vector3& offset : offsets)
    {
        for (const float spread : {0.0f, 90.0f, 180.0f, 360.0f})
        {
            const SpreadGains gains = ComputeSpreadGains(offset, spread);
            CHECK(Near(gains.left_channel.left, CENTER));
            CHECK(Near(gains.left_channel.right, CENTER));
            CHECK(Near(gains.right_channel.left, CENTER));
            CHECK(Near(gains.right_channel.right, CENTER));
        }
    }
}

TEST_CASE("audio spatial: doppler pitch follows the formula")
{
    CHECK(Near(ComputeDopplerPitch(1.0f, 0.0f, 34.3f), 1.1111));
    CHECK(Near(ComputeDopplerPitch(1.0f, 0.0f, -34.3f), 0.9091));
    CHECK(Near(ComputeDopplerPitch(1.0f, 34.3f, 0.0f), 1.1));
    CHECK(Near(ComputeDopplerPitch(1.0f, -34.3f, 0.0f), 0.9));
    CHECK(Near(ComputeDopplerPitch(1.0f, 34.3f, 34.3f), 1.2222));
    CHECK(Near(ComputeDopplerPitch(1.0f, 0.0f, 0.0f), 1.0));
    CHECK(Near(ComputeDopplerPitch(0.5f, 0.0f, 34.3f), 1.0556));
    CHECK(ComputeDopplerPitch(5.0f, 0.0f, -100.0f) == 0.0f);
}

TEST_CASE("audio spatial: doppler pitch stays finite near the speed of sound")
{
    const auto check = [](float source_speed, double low, double high) {
        const float pitches[] = {ComputeDopplerPitch(0.0f, 0.0f, source_speed),
                                 ComputeDopplerPitch(0.01f, 0.0f, source_speed),
                                 ComputeDopplerPitch(5.0f, 0.0f, source_speed)};
        INFO("source_speed = " << source_speed << ", pitches = " << pitches[0] << ", " << pitches[1] << ", "
                               << pitches[2]);
        CHECK(pitches[0] == 1.0f);
        CHECK(Near(pitches[1] / low, 1.0));
        CHECK(Near(pitches[2] / high, 1.0));
    };
    check(342.9f, 35.29, 17146.0);
    for (const float source_speed : {std::nextafter(343.0f, 0.0f), 343.0f, 400.0f})
    {
        check(source_speed, 10000.99, 4999996.0);
    }
}

TEST_CASE("audio spatial: settings are clamped")
{
    constexpr float LARGEST = std::numeric_limits<float>::max();
    struct Case
    {
        float input;
        float spatial_blend;
        float min_distance;
        float max_distance;
    };
    const Case cases[] = {{NOT_A_NUMBER, 0.0f, 1.0f, 500.0f},
                          {-POSITIVE_INFINITY, 0.0f, 0.0f, 0.0f},
                          {-1.0f, 0.0f, 0.0f, 0.0f},
                          {0.0f, 0.0f, 0.0f, 0.0f},
                          {0.5f, 0.5f, 0.5f, 0.5f},
                          {3.0f, 1.0f, 3.0f, 3.0f},
                          {POSITIVE_INFINITY, 1.0f, LARGEST, LARGEST}};
    for (const Case& item : cases)
    {
        CAPTURE(item.input);
        AudioSource source;
        source.spatial_blend = item.input;
        source.min_distance = item.input;
        source.max_distance = item.input;
        const SDEngine::Scene::AudioSpatialSettings settings = SDEngine::Scene::GetAudioSpatialSettings(source);
        CHECK(settings.spatial_blend == item.spatial_blend);
        CHECK(settings.min_distance == item.min_distance);
        CHECK(settings.max_distance == item.max_distance);
    }

    // 2 つの距離は、互いに収めない。
    AudioSource crossed;
    crossed.min_distance = 5.0f;
    crossed.max_distance = 2.0f;
    const SDEngine::Scene::AudioSpatialSettings settings = SDEngine::Scene::GetAudioSpatialSettings(crossed);
    CHECK(settings.min_distance == 5.0f);
    CHECK(settings.max_distance == 2.0f);
}
