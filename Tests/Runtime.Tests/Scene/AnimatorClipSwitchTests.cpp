#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Common/TestGuid.h"
#include "Scene/AnimatorControllerTestHelpers.h"

namespace
{
    using namespace SDEngine::Tests::AnimatorTesting;
    using SDEngine::AssetRef;
    using SDEngine::Guid;
    using SDEngine::Tests::TestGuid;
    using Quat = std::array<double, 4>;

    constexpr double ROTATION_TOLERANCE = 1e-5;    // tolerances.json の animation_pose_rotation
    constexpr double TRANSLATION_TOLERANCE = 1e-5; // 同 animation_pose_translation
    // 基準実装（double）。HumanoidRetargetTests と同じ式: ハミルトン積で、Mul(a, b) は b を先に当てる。
    Quat Mul(const Quat& a, const Quat& b)
    {
        return {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1],
                a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
                a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3],
                a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
    }

    Quat Inv(const Quat& q)
    {
        return {-q[0], -q[1], -q[2], q[3]};
    }

    template <typename T> Quat ToQuat(const T& q)
    {
        return {q.x, q.y, q.z, q.w};
    }

    // q と -q を同一視した、成分の差の最大。
    double RotationError(const Quat& actual, const Quat& expected)
    {
        double same = 0;
        double flipped = 0;
        for (int i = 0; i < 4; ++i)
        {
            same = std::max(same, std::abs(actual[i] - expected[i]));
            flipped = std::max(flipped, std::abs(actual[i] + expected[i]));
        }
        return std::min(same, flipped);
    }

    // モデルのノードの、レストのワールド回転（double。node が -1 なら単位）。
    Quat RestWorldRotation(const SDEngine::Asset::ModelData& model, int32_t node)
    {
        Quat result = {0, 0, 0, 1};
        for (int32_t i = node; i >= 0; i = model.nodes[static_cast<size_t>(i)].parent)
        {
            result = Mul(ToQuat(model.nodes[static_cast<size_t>(i)].rotation), result);
        }
        return result;
    }
}

TEST_CASE("AnimatorClipSwitch: switching the clip restarts the new clip from time 0 on the next update")
{
    ClipSwitchFixture f;
    f.Update(10);
    f.SetClip(1);
    f.Update(1);
    // 切り替えた更新では位置を 0 に戻し、進めない。
    CHECK(f.Position() == 0.0);

    const SDEngine::Asset::ModelData& model = f.provider.model.model;
    const auto world = model.ComputeWorldMatrices();
    size_t checked_rotations = 0;
    size_t checked_translations = 0;
    for (const SDEngine::Asset::BoneTrack& track : f.provider.walk.tracks)
    {
        const HumanoidBoneRest* bone = f.provider.rest.Find(track.bone);
        if (bone == nullptr)
        {
            continue;
        }
        CAPTURE(track.bone);
        const auto& node = model.nodes[bone->node];
        const Transform actual = f.scene.FindEntity(f.nodes[bone->node])->Read<Transform>();
        if (!track.rotation_keys.empty())
        {
            // t = 0 は最初のキー以前なので、補間せず最初のキーの値（ClipSamplerTests の ReferenceRotation と同じ）。
            REQUIRE(track.rotation_keys.front().time >= 0.0f);
            const Quat n = ToQuat(track.rotation_keys.front().value);
            const Quat w = RestWorldRotation(model, node.parent);
            // 列ベクトル: W⁻¹ · N · W · L
            const Quat expected = Mul(Mul(Mul(Inv(w), n), w), ToQuat(node.rotation));
            CHECK(RotationError(ToQuat(actual.local_rotation), expected) <= ROTATION_TOLERANCE);
            ++checked_rotations;
        }
        if (track.bone == "hips" && !track.translation_keys.empty())
        {
            REQUIRE(track.translation_keys.front().time >= 0.0f);
            REQUIRE(track.rest_translation.y > 0);
            // 腰の高さの比は、ファイルから計算する（数値を埋め込まない）。
            const double scale = static_cast<double>(world[bone->node].m[3][1]) / track.rest_translation.y;
            const auto& key = track.translation_keys.front().value;
            const double dx = actual.local_position.x - key.x * scale;
            const double dy = actual.local_position.y - key.y * scale;
            const double dz = actual.local_position.z - key.z * scale;
            CHECK(std::sqrt(dx * dx + dy * dy + dz * dz) <= TRANSLATION_TOLERANCE);
            ++checked_translations;
        }
    }
    CHECK(checked_rotations > 10);
    CHECK(checked_translations == 1);

    // 次の更新からは、替えた先を delta × speed ずつ進める。
    f.Update(1);
    CHECK(f.Position() == doctest::Approx(FRAME));
}

TEST_CASE("AnimatorClipSwitch: an invalid clip index keeps the pose and warns exactly once")
{
    enum class InvalidClip
    {
        OutOfRange,
        Negative,
        EmptyList,
        EmptyElement,
    };
    for (const InvalidClip variant :
         {InvalidClip::OutOfRange, InvalidClip::Negative, InvalidClip::EmptyList, InvalidClip::EmptyElement})
    {
        CAPTURE(static_cast<int>(variant));
        ClipSwitchFixture f;
        f.Update(3);
        const std::vector<Transform> before = f.CapturePose();
        const double position = f.Position();
        AnimationLog log;
        int32_t expected_index = 0;
        switch (variant)
        {
        case InvalidClip::OutOfRange:
            f.SetClip(expected_index = 5);
            break;
        case InvalidClip::Negative:
            f.SetClip(expected_index = -1);
            break;
        case InvalidClip::EmptyList:
            f.root.Get<Animator>().clips.clear();
            break;
        case InvalidClip::EmptyElement:
            f.root.Get<Animator>().clips[0] = AssetRef{};
            break;
        }
        f.Update(10);
        CHECK(SamePose(f.CapturePose(), before));
        CHECK(log.warnings.size() == 1);
        CHECK(log.info.empty());
        // 再生位置を進めず、番号を丸めない。
        CHECK(f.Position() == position);
        CHECK(f.root.Read<Animator>().current_clip == expected_index);
    }
}

TEST_CASE("AnimatorClipSwitch: switching logs one info line in the fixed form")
{
    ClipSwitchFixture f;
    AnimationLog log;
    // 初めの再生では出ない。
    f.Update(2);
    CHECK(log.info.empty());
    for (const int32_t clip : {1, 1, 0})
    {
        f.SetClip(clip);
        f.Update(2);
    }
    REQUIRE(log.info.size() == 2);
    CHECK(log.info[0] == "Animator: Character clip -> 1");
    CHECK(log.info[1] == "Animator: Character clip -> 0");
    CHECK(log.warnings.empty());
}

TEST_CASE("AnimatorClipSwitch: a long entity name is cut and the clip number stays in the log line")
{
    ClipSwitchFixture f;
    f.root.Get<EntityInfo>().name = std::string(300, 'x');
    AnimationLog log;
    f.Update(1);
    f.SetClip(1);
    f.Update(1);
    REQUIRE(log.info.size() == 1);
    CHECK(log.info[0].size() < 256);
    CHECK(log.info[0].starts_with("Animator: xxx"));
    CHECK(log.info[0].ends_with(" clip -> 1"));
}

TEST_CASE("AnimatorClipSwitch: returning to a valid index clears the warning so the next invalid index warns again")
{
    ClipSwitchFixture f;
    AnimationLog log;
    for (const int32_t clip : {5, 1, 5})
    {
        f.SetClip(clip);
        f.Update(3);
    }
    CHECK(log.warnings.size() == 2);
    // 無効な値が別の無効な値に変わったら、新しい番号として 1 回出す。
    f.SetClip(6);
    f.Update(3);
    CHECK(log.warnings.size() == 3);
}

TEST_CASE("AnimatorClipSwitch: no heap allocation per frame after a switch and while the index is invalid")
{
    ClipSwitchFixture f;
    f.Update(2);
    f.SetClip(1);
    // 切り替えた更新は、結び直しとログで確保する。
    f.Update(1);
    uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    f.Update(10);
    CHECK(SDEngine::Tests::GetThreadAllocationCount() == before);

    f.SetClip(5);
    // 警告を出す更新は、ログで確保する。
    f.Update(1);
    before = SDEngine::Tests::GetThreadAllocationCount();
    f.Update(10);
    CHECK(SDEngine::Tests::GetThreadAllocationCount() == before);
}
