#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/Vrm/VrmaImporter.h"
#include "Common/AllocationCounter.h"
#include "Common/TestData.h"
#include "Scene/Animation/ClipSampler.h"

namespace
{
    using namespace SDEngine::Scene;
    using SDEngine::Asset::AnimationClip;
    using SDEngine::Asset::BoneTrack;

    // tolerances.json の animation_pose_rotation、animation_pose_translation。
    constexpr double ROTATION_TOLERANCE = 1e-5;
    constexpr double TRANSLATION_TOLERANCE = 1e-5;

    using Quat = std::array<double, 4>;

    // 基準実装（double）。最短経路の球面線形補間。実装と別の書き方（角度を使う）にしている。
    Quat ReferenceSlerp(Quat a, Quat b, double s)
    {
        double dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
        if (dot < 0)
        {
            for (double& v : b)
                v = -v;
            dot = -dot;
        }
        dot = std::min(dot, 1.0);
        const double theta = std::acos(dot);
        double wa = 1.0 - s;
        double wb = s;
        if (theta > 1e-9)
        {
            wa = std::sin((1.0 - s) * theta) / std::sin(theta);
            wb = std::sin(s * theta) / std::sin(theta);
        }
        Quat r{};
        for (int i = 0; i < 4; ++i)
            r[i] = wa * a[i] + wb * b[i];
        const double length = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2] + r[3] * r[3]);
        for (double& v : r)
            v /= length;
        return r;
    }

    Quat ReferenceRotation(const BoneTrack& track, double t)
    {
        const auto& keys = track.rotation_keys;
        auto to_quat = [](const SDEngine::Asset::RotationKey& key) {
            return Quat{key.value.x, key.value.y, key.value.z, key.value.w};
        };
        if (t <= keys.front().time)
            return to_quat(keys.front());
        if (t >= keys.back().time)
            return to_quat(keys.back());
        size_t i = 0;
        while (!(t < keys[i + 1].time))
            ++i;
        const double s = (t - keys[i].time) / (static_cast<double>(keys[i + 1].time) - keys[i].time);
        return ReferenceSlerp(to_quat(keys[i]), to_quat(keys[i + 1]), s);
    }

    std::array<double, 3> ReferenceTranslation(const BoneTrack& track, double t)
    {
        const auto& keys = track.translation_keys;
        auto to_vec = [](const SDEngine::Asset::TranslationKey& key) {
            return std::array<double, 3>{key.value.x, key.value.y, key.value.z};
        };
        if (t <= keys.front().time)
            return to_vec(keys.front());
        if (t >= keys.back().time)
            return to_vec(keys.back());
        size_t i = 0;
        while (!(t < keys[i + 1].time))
            ++i;
        const double s = (t - keys[i].time) / (static_cast<double>(keys[i + 1].time) - keys[i].time);
        const auto a = to_vec(keys[i]);
        const auto b = to_vec(keys[i + 1]);
        return {a[0] + (b[0] - a[0]) * s, a[1] + (b[1] - a[1]) * s, a[2] + (b[2] - a[2]) * s};
    }

    // q と -q を同一視した、成分の差の最大。
    double RotationError(const SDEngine::Float4& actual, const Quat& expected)
    {
        double same = 0;
        double flipped = 0;
        const double a[4] = {actual.x, actual.y, actual.z, actual.w};
        for (int i = 0; i < 4; ++i)
        {
            same = std::max(same, std::abs(a[i] - expected[i]));
            flipped = std::max(flipped, std::abs(a[i] + expected[i]));
        }
        return std::min(same, flipped);
    }

    AnimationClip MakeLoopClip()
    {
        AnimationClip clip;
        BoneTrack track;
        track.bone = "hips";
        track.rotation_keys = {
            {0.0f, {0, 0, 0, 1}}, {0.5f, {0, 0.38268343f, 0, 0.92387953f}}, {1.0f, {0, 0.7071068f, 0, 0.7071068f}}};
        track.translation_keys = {{0.0f, {0, 1, 0}}, {1.0f, {2, 1, 0}}};
        clip.tracks.push_back(track);
        return clip;
    }
}

TEST_CASE("ClipSampler: the walk clip matches the double reference at several times")
{
    const auto clip = SDEngine::Asset::ImportVrma(SDEngine::Tests::AssetsPath("Motions/Walk/walk_normal_002.vrma"));
    REQUIRE(clip.has_value());
    REQUIRE(!clip->tracks.empty());
    std::vector<SampledTrackPose> out(clip->tracks.size());
    for (const double t : {0.0, 0.0167, 0.25, 0.5, 0.731, 0.99})
    {
        SampleClip(*clip, t, out);
        for (size_t i = 0; i < clip->tracks.size(); ++i)
        {
            const BoneTrack& track = clip->tracks[i];
            CHECK(out[i].has_rotation == !track.rotation_keys.empty());
            if (!track.rotation_keys.empty())
                CHECK(RotationError(out[i].rotation, ReferenceRotation(track, t)) <= ROTATION_TOLERANCE);
            CHECK(out[i].has_translation == !track.translation_keys.empty());
            if (!track.translation_keys.empty())
            {
                const auto expected = ReferenceTranslation(track, t);
                CHECK(std::abs(out[i].translation.x - expected[0]) <= TRANSLATION_TOLERANCE);
                CHECK(std::abs(out[i].translation.y - expected[1]) <= TRANSLATION_TOLERANCE);
                CHECK(std::abs(out[i].translation.z - expected[2]) <= TRANSLATION_TOLERANCE);
            }
        }
    }
}

TEST_CASE("ClipSampler: before the first key and after the last key hold the end values")
{
    const AnimationClip clip = MakeLoopClip();
    std::vector<SampledTrackPose> out(1);
    SampleClip(clip, -1.0, out);
    CHECK(out[0].translation.x == doctest::Approx(0.0f));
    SampleClip(clip, 5.0, out);
    CHECK(out[0].translation.x == doctest::Approx(2.0f));
    CHECK(out[0].rotation.w == doctest::Approx(0.7071068f));
}

TEST_CASE("ClipSampler: slerp takes the shortest path when the dot product is negative")
{
    AnimationClip clip;
    BoneTrack track;
    track.bone = "hips";
    track.rotation_keys = {{0.0f, {0, 0, 0, 1}}, {1.0f, {0, -0.7071068f, 0, -0.7071068f}}};
    clip.tracks.push_back(track);
    std::vector<SampledTrackPose> out(1);
    SampleClip(clip, 0.5, out);
    CHECK(RotationError(out[0].rotation, ReferenceRotation(track, 0.5)) <= ROTATION_TOLERANCE);
    CHECK(std::abs(out[0].rotation.w) > 0.9f);
}

TEST_CASE("ClipSampler: loop wraps at the clip length and non-loop stops at it")
{
    constexpr double EPS = 1e-4;
    CHECK(WrapClipTime(1.0, 1.0f, true) == 0.0);
    CHECK(WrapClipTime(1.0 + EPS, 1.0f, true) == doctest::Approx(EPS).epsilon(1e-6));
    CHECK(WrapClipTime(2.25, 1.0f, true) == doctest::Approx(0.25));
    CHECK(WrapClipTime(0.0, 1.0f, true) == 0.0);
    CHECK(WrapClipTime(1.5, 1.0f, false) == doctest::Approx(1.0));
    CHECK(WrapClipTime(0.4, 1.0f, false) == doctest::Approx(0.4));
    CHECK(WrapClipTime(3.0, 0.0f, true) == 0.0);

    // 姿勢も、t = 1.0 と 0 が一致する。
    const AnimationClip clip = MakeLoopClip();
    std::vector<SampledTrackPose> a(1);
    std::vector<SampledTrackPose> b(1);
    SampleClip(clip, WrapClipTime(1.0, 1.0f, true), a);
    SampleClip(clip, 0.0, b);
    CHECK(RotationError(a[0].rotation, {b[0].rotation.x, b[0].rotation.y, b[0].rotation.z, b[0].rotation.w}) <=
          ROTATION_TOLERANCE);
    CHECK(a[0].translation.x == doctest::Approx(b[0].translation.x));
}

TEST_CASE("ClipSampler: sampling does not allocate on the heap")
{
    const AnimationClip clip = MakeLoopClip();
    std::vector<SampledTrackPose> out(1);
    const auto before = SDEngine::Tests::GetThreadAllocationCount();
    for (int i = 0; i < 100; ++i)
        SampleClip(clip, WrapClipTime(i * 0.016, 1.0f, true), out);
    CHECK(SDEngine::Tests::GetThreadAllocationCount() == before);
}

TEST_CASE("ClipSampler: the bundled walk loops without a seam at the clip length")
{
    const auto clip = SDEngine::Asset::ImportVrma(SDEngine::Tests::AssetsPath("Motions/Walk/walk_normal_002.vrma"));
    REQUIRE(clip.has_value());
    const float length = clip->GetLength();
    REQUIRE(length > 0.0f);
    constexpr double EPS = 1e-4;

    // 巻き戻さずに終わりの鍵をそのまま読んだ姿勢（t = len）と、始まり（t = 0）が一致する。
    // 巻き戻した位置（len + ε → ε）は、ε の姿勢と一致する。
    struct Case
    {
        double end_time;
        double start_time;
    };
    for (const Case& c : {Case{static_cast<double>(length), 0.0},
                          Case{WrapClipTime(static_cast<double>(length) + EPS, length, true), EPS}})
    {
        std::vector<SampledTrackPose> end_pose(clip->tracks.size());
        std::vector<SampledTrackPose> start_pose(clip->tracks.size());
        SampleClip(*clip, c.end_time, end_pose);
        SampleClip(*clip, c.start_time, start_pose);
        double worst_rotation = 0;
        double worst_translation = 0;
        for (size_t i = 0; i < clip->tracks.size(); ++i)
        {
            const SDEngine::Float4& a = end_pose[i].rotation;
            const SDEngine::Float4& b = start_pose[i].rotation;
            const double same =
                std::max({std::abs(a.x - b.x), std::abs(a.y - b.y), std::abs(a.z - b.z), std::abs(a.w - b.w)});
            const double flipped =
                std::max({std::abs(a.x + b.x), std::abs(a.y + b.y), std::abs(a.z + b.z), std::abs(a.w + b.w)});
            worst_rotation = std::max(worst_rotation, std::min(same, flipped));
            worst_translation =
                std::max({worst_translation,
                          static_cast<double>(std::abs(end_pose[i].translation.x - start_pose[i].translation.x)),
                          static_cast<double>(std::abs(end_pose[i].translation.y - start_pose[i].translation.y)),
                          static_cast<double>(std::abs(end_pose[i].translation.z - start_pose[i].translation.z))});
        }
        INFO("end_time=" << c.end_time << " start_time=" << c.start_time);
        MESSAGE("walk loop seam: rotation " << worst_rotation << " translation " << worst_translation);
        CHECK(worst_rotation <= ROTATION_TOLERANCE);
        CHECK(worst_translation <= TRANSLATION_TOLERANCE);
    }
}
