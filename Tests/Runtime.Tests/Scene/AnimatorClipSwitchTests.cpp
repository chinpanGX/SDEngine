#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/Vrm/VrmImporter.h"
#include "Asset/Vrm/VrmaImporter.h"
#include "Common/AllocationCounter.h"
#include "Common/TestData.h"
#include "Common/TestGuid.h"
#include "Core/Log.h"
#include "Scene/Animation/AnimationProvider.h"
#include "Scene/Animator.h"
#include "Scene/AnimatorPlaybackState.h"
#include "Scene/AnimatorSystem.h"
#include "Scene/EntityInfo.h"
#include "Scene/Scene.h"
#include "Scene/Transform.h"
#include "Scene/VrmNodeReference.h"

namespace
{
    using namespace SDEngine::Scene;
    using SDEngine::AssetRef;
    using SDEngine::Guid;
    using SDEngine::Tests::TestGuid;
    using Quat = std::array<double, 4>;

    constexpr double ROTATION_TOLERANCE = 1e-5;    // tolerances.json の animation_pose_rotation
    constexpr double TRANSLATION_TOLERANCE = 1e-5; // 同 animation_pose_translation
    constexpr float FRAME = 1.0f / 60.0f;

    const AssetRef VRM_REF{TestGuid(900), 0};
    const AssetRef IDLE_REF{TestGuid(901), 0};
    const AssetRef WALK_REF{TestGuid(902), 0};

    // 同梱の VRM と、待機と歩行の .vrma を返す（AnimatorSystemTests の TestProvider はクリップが 1 つ）。
    class TwoClipProvider final : public IAnimationProvider
    {
      public:
        TwoClipProvider()
        {
            auto vrm = SDEngine::Asset::ImportVrm(SDEngine::Tests::AssetsPath(
                "Characters/VRM1_Constraint_Twist_Sample/VRM1_Constraint_Twist_Sample.vrm"));
            auto idle_result = SDEngine::Asset::ImportVrma(SDEngine::Tests::AssetsPath("Motions/Idle/idle_loop.vrma"));
            auto walk_result =
                SDEngine::Asset::ImportVrma(SDEngine::Tests::AssetsPath("Motions/Walk/walk_normal_002.vrma"));
            REQUIRE(vrm.has_value());
            REQUIRE(idle_result.has_value());
            REQUIRE(walk_result.has_value());
            this->model = std::move(*vrm);
            this->idle = std::move(*idle_result);
            this->walk = std::move(*walk_result);
            this->rest = MakeHumanoidRestPose(this->model);
        }

        const HumanoidRestPose* FindRestPose(const AssetRef& ref) override
        {
            return ref == VRM_REF ? &this->rest : nullptr;
        }

        const SDEngine::Asset::AnimationClip* FindClip(const AssetRef& ref) override
        {
            return ref == IDLE_REF ? &this->idle : ref == WALK_REF ? &this->walk : nullptr;
        }

        SDEngine::Asset::VrmModel model;
        SDEngine::Asset::AnimationClip idle;
        SDEngine::Asset::AnimationClip walk;
        HumanoidRestPose rest;
    };

    // 読むだけなので、テストケースの間で使い回す（VRM を何度も読まない）。
    TwoClipProvider& Provider()
    {
        static TwoClipProvider provider;
        return provider;
    }

    // モデルの全ノードをエンティティにし、根（名前は Character）に Clips = {待機, 歩行} の Animator を付ける。
    struct ClipSwitchFixture
    {
        TwoClipProvider& provider = Provider();
        Scene scene;
        Entity root;
        std::vector<Guid> nodes;

        ClipSwitchFixture() : root(*scene.CreateEntity(TestGuid(1)))
        {
            SetAnimationProvider(&this->provider);
            root.Add(Transform{});
            root.Add(EntityInfo{.name = "Character"});
            Animator animator;
            animator.clips = {IDLE_REF, WALK_REF};
            root.Add(animator);

            const auto& model_nodes = this->provider.model.model.nodes;
            std::vector<Entity> entities;
            for (size_t i = 0; i < model_nodes.size(); ++i)
            {
                Entity e = *scene.CreateEntity(TestGuid(1000 + static_cast<uint32_t>(i)));
                Transform transform;
                const auto& n = model_nodes[i];
                transform.local_position = {n.translation.x, n.translation.y, n.translation.z};
                transform.local_rotation = {n.rotation.x, n.rotation.y, n.rotation.z, n.rotation.w};
                transform.local_scale = {n.scale.x, n.scale.y, n.scale.z};
                e.Add(transform);
                e.Add(VrmNodeReference{VRM_REF, static_cast<int32_t>(i)});
                entities.push_back(e);
                this->nodes.push_back(e.GetGuid());
            }
            std::vector<uint32_t> counts(model_nodes.size() + 1, 0);
            for (size_t i = 0; i < model_nodes.size(); ++i)
            {
                const int32_t parent = model_nodes[i].parent;
                const size_t slot = parent < 0 ? model_nodes.size() : static_cast<size_t>(parent);
                const Entity& parent_entity = parent < 0 ? root : entities[static_cast<size_t>(parent)];
                REQUIRE(scene.SetParent(entities[i], parent_entity, counts[slot]++).has_value());
            }
        }

        ~ClipSwitchFixture()
        {
            SetAnimationProvider(nullptr);
        }

        void Update(int frames, float delta = FRAME)
        {
            AnimatorSystem system;
            for (int i = 0; i < frames; ++i)
            {
                SystemContext context{this->scene, FrameTime{delta, 0}};
                system.Update(context);
            }
        }

        void SetClip(int32_t index)
        {
            this->root.Get<Animator>().current_clip = index;
        }

        double Position()
        {
            return this->root.Read<AnimatorPlaybackState>().position;
        }

        std::vector<Transform> CapturePose()
        {
            std::vector<Transform> pose;
            for (const Guid& guid : this->nodes)
            {
                pose.push_back(this->scene.FindEntity(guid)->Read<Transform>());
            }
            return pose;
        }
    };

    bool SamePose(const std::vector<Transform>& a, const std::vector<Transform>& b)
    {
        return std::ranges::equal(a, b, [](const Transform& x, const Transform& y) {
            return x.local_position == y.local_position && x.local_rotation == y.local_rotation &&
                   x.local_scale == y.local_scale;
        });
    }

    // カテゴリ Animation のログの文を、情報と警告に分けて集める。
    struct AnimationLog
    {
        std::vector<std::string> info;
        std::vector<std::string> warnings;
        SDEngine::LogSinkHandle handle = SDEngine::AddLogSink([this](const SDEngine::LogEntry& entry) {
            if (entry.category != "Animation")
            {
                return;
            }
            if (entry.level == SDEngine::LogLevel::Info)
            {
                this->info.push_back(entry.message);
            }
            else if (entry.level == SDEngine::LogLevel::Warning)
            {
                this->warnings.push_back(entry.message);
            }
        });

        AnimationLog() = default;
        AnimationLog(const AnimationLog&) = delete;
        AnimationLog& operator=(const AnimationLog&) = delete;
        ~AnimationLog()
        {
            SDEngine::RemoveLogSink(this->handle);
        }
    };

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
