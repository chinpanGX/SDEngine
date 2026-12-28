#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <memory>
#include <numbers>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AssetRegistry.h"
#include "Common/AllocationCounter.h"
#include "Common/TemporaryDirectory.h"
#include "Runtime/AnimationLibrary.h"
#include "Scene/Animation/ClipSampler.h"
#include "Scene/AnimatorControllerTestHelpers.h"
#include "Scene/SceneHolder.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneManagerTestScene.h"
#include "Scene/SceneWriter.h"

namespace
{
    using namespace SDEngine::Tests::AnimatorTesting;
    using SDEngine::AssetRef;
    using SDEngine::Float4;
    using SDEngine::Guid;
    using SDEngine::Asset::AnimationClip;
    using SDEngine::Asset::AnimatorControllerDesc;
    using SDEngine::Tests::TestGuid;
    using Quat = std::array<double, 4>;

    const AssetRef OTHER_CONTROLLER_REF{TestGuid(904), 9100000};
    const AssetRef CLIP_A_REF{TestGuid(910), 0};
    const AssetRef CLIP_B_REF{TestGuid(911), 0};
    constexpr double DEGREES = 180.0 / std::numbers::pi;

    template <typename T> Quat ToQuat(const T& q)
    {
        return {q.x, q.y, q.z, q.w};
    }

    double RotationDegrees(const Quat& q)
    {
        return 2.0 * std::atan2(std::hypot(q[0], q[1], q[2]), std::abs(q[3])) * DEGREES;
    }

    // a から b への回転の角度。
    template <typename A, typename B> double AngleDegrees(const A& from, const B& to)
    {
        const Quat a = ToQuat(from);
        const Quat b = ToQuat(to);
        // a の逆と b の積。
        return RotationDegrees({a[3] * b[0] - a[0] * b[3] - a[1] * b[2] + a[2] * b[1],
                                a[3] * b[1] + a[0] * b[2] - a[1] * b[3] - a[2] * b[0],
                                a[3] * b[2] - a[0] * b[1] + a[1] * b[0] - a[2] * b[3],
                                a[3] * b[3] + a[0] * b[0] + a[1] * b[1] + a[2] * b[2]});
    }

    Float4 AroundX(double degrees)
    {
        const double half = degrees / DEGREES / 2.0;
        return {static_cast<float>(std::sin(half)), 0.0f, 0.0f, static_cast<float>(std::cos(half))};
    }

    // 回転の 4 つの数と、位置の 3 つの数の、差の最大。
    double PoseDifference(const std::vector<Transform>& a, const std::vector<Transform>& b)
    {
        REQUIRE(a.size() == b.size());
        double worst = 0.0;
        for (size_t i = 0; i < a.size(); ++i)
        {
            const Quat p = ToQuat(a[i].local_rotation);
            const Quat q = ToQuat(b[i].local_rotation);
            for (size_t k = 0; k < 4; ++k)
            {
                worst = std::max(worst, std::abs(p[k] - q[k]));
            }
            worst = std::max({worst, std::abs(static_cast<double>(a[i].local_position.x - b[i].local_position.x)),
                              std::abs(static_cast<double>(a[i].local_position.y - b[i].local_position.y)),
                              std::abs(static_cast<double>(a[i].local_position.z - b[i].local_position.z))});
        }
        return worst;
    }

    double FrameProgress(const AnimationClip& clip)
    {
        return static_cast<double>(FRAME) / static_cast<double>(clip.GetLength());
    }

    // 初めの状態 Idle から、1 フレームだけ進んだところ。パラメータは初めの値。
    void CheckRestarted(ControllerFixture& f)
    {
        const AnimatorStateMachineOutput& output = f.Output();
        CHECK(output.current.state == 0);
        CHECK_FALSE(output.next.has_value());
        CHECK(output.current.progress == doctest::Approx(FrameProgress(Provider().idle)).epsilon(1e-4));
        CHECK_FALSE(f.GetBool(0));
    }

    Entity BoneEntity(ClipSwitchFixture& f, const char* bone)
    {
        const HumanoidBoneRest* rest = Provider().rest.Find(bone);
        REQUIRE(rest != nullptr);
        return *f.scene.FindEntity(f.nodes[rest->node]);
    }

    // Clips で動かしたときの姿勢を、AnimatorSystem を通さずに求めて比べる。
    void CheckClipsPose(ClipSwitchFixture& f, const AnimationClip& clip, double position)
    {
        const HumanoidRestPose& rest = Provider().rest;
        std::vector<SampledTrackPose> samples(clip.tracks.size());
        SampleClip(clip, WrapClipTime(position, clip.GetLength(), true), samples);
        const float hips_scale = ComputeHipsScale(rest, clip);
        size_t checked = 0;
        for (size_t t = 0; t < clip.tracks.size(); ++t)
        {
            const HumanoidBoneRest* bone = rest.Find(clip.tracks[t].bone);
            if (bone == nullptr)
            {
                continue;
            }
            CAPTURE(clip.tracks[t].bone);
            const Transform actual = f.scene.FindEntity(f.nodes[bone->node])->Read<Transform>();
            if (samples[t].has_rotation)
            {
                const Quat expected = ToQuat(RetargetRotation(*bone, samples[t].rotation));
                const Quat rotation = ToQuat(actual.local_rotation);
                for (size_t k = 0; k < 4; ++k)
                {
                    CHECK(std::abs(rotation[k] - expected[k]) <= 1e-5);
                }
                ++checked;
            }
            if (clip.tracks[t].bone == "hips" && samples[t].has_translation)
            {
                const SDEngine::Float3 expected = RetargetHipsTranslation(samples[t].translation, hips_scale);
                CHECK(std::abs(actual.local_position.x - expected.x) <= 1e-5f);
                CHECK(std::abs(actual.local_position.y - expected.y) <= 1e-5f);
                CHECK(std::abs(actual.local_position.z - expected.z) <= 1e-5f);
            }
        }
        CHECK(checked > 10);
    }

    // 30 フレームのあと、Walk を真にして 7 フレーム。Idle → Walk の割合は 6/15。
    void RunToMidTransition(ControllerFixture& f)
    {
        f.Update(30);
        f.SetBool(0, true);
        f.Update(7);
        REQUIRE(f.Output().next.has_value());
        REQUIRE(f.Output().weight == doctest::Approx(0.4).epsilon(0.001));
    }

    // 背骨（と extra のボーン）を、始めの姿勢から 60 度の一定の回転にするクリップ。
    AnimationClip MakeSpineClip(bool with_head = false)
    {
        std::vector<std::pair<std::string, Float4>> bones = {{"spine", AroundX(60.0)}};
        if (with_head)
        {
            bones.emplace_back("head", AroundX(30.0));
        }
        return MakeConstantClip(bones);
    }

    // ノードの番号の順に並べた Transform。読み直したシーンでは GUID に頼れないため、番号で引く。
    std::vector<Transform> NodeTransforms(Scene& scene)
    {
        std::vector<Transform> pose(Provider().model.model.nodes.size());
        scene.ForEach<VrmNodeReference>([&](Entity entity) {
            pose[static_cast<size_t>(entity.Read<VrmNodeReference>().node_index)] = entity.Read<Transform>();
        });
        return pose;
    }
}

TEST_CASE("animator controller: switching stays smooth")
{
    constexpr int BEFORE = 30;
    constexpr int AFTER = 20;
    // 0.25 秒の遷移のフレーム数。
    constexpr double TRANSITION_FRAMES = 15.0;
    ControllerFixture blend;
    ControllerFixture idle;
    ControllerFixture walk(MakeSingleStateController(WALK_REF));

    blend.Update(BEFORE);
    idle.Update(BEFORE);
    // 遷移を始めた更新では、次の状態は進まない。歩きだけの側も、進めずに初めの姿勢を出す。
    walk.Update(1, 0.0f);
    std::vector<Transform> blend_previous = blend.CapturePose();
    std::vector<Transform> idle_previous = idle.CapturePose();
    std::vector<Transform> walk_previous = walk.CapturePose();
    blend.SetBool(0, true);
    double largest_step = 0.0;
    for (int frame = 0; frame < AFTER; ++frame)
    {
        blend.Update(1);
        idle.Update(1);
        if (frame > 0)
        {
            walk.Update(1);
        }
        const std::vector<Transform> blend_pose = blend.CapturePose();
        const std::vector<Transform> idle_pose = idle.CapturePose();
        const std::vector<Transform> walk_pose = walk.CapturePose();
        for (size_t b = 0; b < blend_pose.size(); ++b)
        {
            const double gap = std::max(AngleDegrees(idle_previous[b].local_rotation, walk_previous[b].local_rotation),
                                        AngleDegrees(idle_pose[b].local_rotation, walk_pose[b].local_rotation));
            const double motion = std::max(AngleDegrees(idle_previous[b].local_rotation, idle_pose[b].local_rotation),
                                           AngleDegrees(walk_previous[b].local_rotation, walk_pose[b].local_rotation));
            const double step = AngleDegrees(blend_previous[b].local_rotation, blend_pose[b].local_rotation);
            largest_step = std::max(largest_step, step);
            CAPTURE(frame);
            CAPTURE(b);
            CHECK(step <= gap / TRANSITION_FRAMES * 1.5 + motion + 0.01);
        }
        blend_previous = blend_pose;
        idle_previous = idle_pose;
        walk_previous = walk_pose;
    }
    // 姿勢が動いていること（止まったままでも、上の式は通るため）。
    CHECK(largest_step > 0.1);
    CHECK(blend.Output().current.state == 1);
    CHECK_FALSE(blend.Output().next.has_value());
}

TEST_CASE("animator controller: an interruption keeps the pose")
{
    ControllerFixture f(MakeInterruptController());
    RunToMidTransition(f);
    CHECK(f.Output().current.state == 0);
    CHECK(f.Output().next->state == 1);
    const std::vector<Transform> p0 = f.CapturePose();

    f.SetBool(1, true);
    f.Update(1);
    CHECK(f.Output().current.state == 0);
    REQUIRE(f.Output().next.has_value());
    CHECK(f.Output().next->state == 2);
    CHECK(f.Output().weight == 0.0f);
    CHECK(f.Output().should_hold_pose);
    const std::vector<Transform> p1 = f.CapturePose();

    f.Update(1);
    CHECK(f.Output().weight == doctest::Approx(1.0 / 18.0).epsilon(0.001));
    const std::vector<Transform> p2 = f.CapturePose();

    CHECK(PoseDifference(p0, p1) <= 0.001);
    CHECK(PoseDifference(p1, p2) > 0.001);
}

TEST_CASE("animator controller: a finished transition keeps moving the clip")
{
    ControllerFixture f;
    f.Update(30);
    f.SetBool(0, true);
    f.Update(16);
    CHECK(f.Output().has_finished_transition);
    CHECK(f.Output().current.state == 1);

    ControllerFixture walk(MakeSingleStateController(WALK_REF));
    walk.Update(15);
    CHECK(PoseDifference(f.CapturePose(), walk.CapturePose()) <= 1e-4);
}

TEST_CASE("animator controller: a bone without a track uses the start pose")
{
    ControllerFixture f(MakeWalkController(0.4f, CLIP_A_REF, CLIP_B_REF));
    f.controllers.AddClip(CLIP_A_REF, MakeConstantClip({{"hips", {0, 0, 0, 1}}, {"spine", AroundX(90.0)}}));
    f.controllers.AddClip(CLIP_B_REF, MakeConstantClip({{"hips", {0, 0, 0, 1}}}));
    const HumanoidBoneRest* spine_rest = Provider().rest.Find("spine");
    REQUIRE(spine_rest != nullptr);
    Entity spine = BoneEntity(f, "spine");
    const Float4 start = RetargetRotation(*spine_rest, AroundX(40.0));
    spine.Get<Transform>().local_rotation = {start.x, start.y, start.z, start.w};

    f.Update(1, 0.1f);
    f.SetBool(0, true);
    f.Update(3, 0.1f);
    CHECK(f.Output().weight == doctest::Approx(0.5).epsilon(0.001));
    CHECK(AngleDegrees(RetargetRotation(*spine_rest, AroundX(65.0)), spine.Read<Transform>().local_rotation) <= 0.01);

    // どちらのクリップにも無い頭には、書かない。
    Entity head = BoneEntity(f, "head");
    const Float4 marker = AroundX(12.0);
    head.Get<Transform>().local_rotation = {marker.x, marker.y, marker.z, marker.w};
    f.Update(1, 0.1f);
    CHECK(AngleDegrees(marker, head.Read<Transform>().local_rotation) == 0.0);
}

TEST_CASE("animator controller: an empty controller uses the clips")
{
    ClipSwitchFixture f;
    f.Update(60);
    CHECK(f.Position() == doctest::Approx(1.0).epsilon(1e-5));
    CHECK_FALSE(f.root.Read<AnimatorPlaybackState>().targets.empty());
    CheckClipsPose(f, Provider().idle, f.Position());
    CHECK_FALSE(f.root.Has<AnimatorControllerPlayback>());
}

TEST_CASE("animator controller: clearing and restoring the controller restarts")
{
    ControllerFixture f;
    f.root.Get<Animator>().clips = {IDLE_REF, WALK_REF};
    f.root.Get<Animator>().current_clip = 1;
    RunToMidTransition(f);

    f.root.Get<Animator>().controller = {};
    f.Update(5);
    CHECK(f.Position() == doctest::Approx(5.0 / 60.0).epsilon(1e-5));
    CheckClipsPose(f, Provider().walk, f.Position());

    f.root.Get<Animator>().controller = CONTROLLER_REF;
    f.Update(1);
    CheckRestarted(f);
}

TEST_CASE("animator controller: clips, current clip and loop are ignored")
{
    ControllerFixture plain;
    ControllerFixture noisy;
    Animator& animator = noisy.root.Get<Animator>();
    animator.clips = {WALK_REF};
    animator.current_clip = 5;
    animator.loop = false;
    AnimationLog log;
    plain.Update(20);
    noisy.Update(20);
    CHECK(SamePose(plain.CapturePose(), noisy.CapturePose()));
    CHECK(log.warnings.empty());
    CHECK(noisy.Output().current.progress > 0.0);
}

TEST_CASE("animator controller: a negative speed is zero")
{
    ControllerFixture f;
    f.root.Get<Animator>().speed = -1.0f;
    AnimationLog log;
    f.Update(10);
    CHECK(f.Output().current.state == 0);
    CHECK(f.Output().current.progress == 0.0);
    CHECK(log.warnings.size() == 1);

    // 0 以上に戻したあとで負にすると、もう 1 回だけ出す。
    f.root.Get<Animator>().speed = 1.0f;
    f.Update(1);
    f.root.Get<Animator>().speed = -2.0f;
    f.Update(5);
    CHECK(log.warnings.size() == 2);
}

TEST_CASE("animator controller: an unreadable controller changes nothing")
{
    ClipSwitchFixture f;
    f.root.Get<Animator>().clips.clear();
    f.root.Get<Animator>().controller = CONTROLLER_REF;
    const std::vector<Transform> before = f.CapturePose();
    AnimationLog log;

    SUBCASE("引けない参照")
    {
        SDEngine::Tests::TemporaryDirectory directory;
        SDEngine::Asset::AssetRegistry registry;
        SDEngine::AnimationLibrary library(registry, directory.GetPath());
        SetAnimationProvider(&library);
        f.Update(10);
        // 警告は、読めなかったことを覚える側が 1 回だけ出す。
        CHECK(log.warnings.size() == 1);
    }
    SUBCASE("状態が 0 個")
    {
        SDEngine::Tests::TemporaryDirectory directory;
        std::filesystem::create_directories(directory.GetPath() / "Assets");
        SDEngine::Tests::WriteTextFile(directory.GetPath() / "Assets" / "Empty.controller",
                                       "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!91 &9100000\n"
                                       "AnimatorController:\n  m_Name: Empty\n  m_AnimatorParameters: []\n"
                                       "  m_AnimatorLayers: []\n");
        SDEngine::Tests::WriteTextFile(
            directory.GetPath() / "Assets" / "Empty.controller.meta",
            "fileFormatVersion: 2\nguid: " + SDEngine::Asset::AssetGuid(CONTROLLER_REF.guid).ToString() +
                "\nNativeFormatImporter:\n  mainObjectFileID: 9100000\n");
        SDEngine::Asset::AssetRegistry registry;
        registry.Scan(directory.GetPath());
        SDEngine::AnimationLibrary library(registry, directory.GetPath());
        SetAnimationProvider(&library);
        f.Update(10);
        // 警告は、ファイルを読んだときの 1 回だけ。フレームごとには出さない。
        REQUIRE(log.warnings.size() == 1);
        CHECK(log.warnings.front().find("状態が無い") != std::string::npos);
    }
    CHECK(SamePose(f.CapturePose(), before));
}

TEST_CASE("animator controller: returning from an unreadable controller restarts")
{
    ControllerFixture f;
    SUBCASE("引けない参照")
    {
    }
    SUBCASE("状態が 0 個")
    {
        f.controllers.Replace(OTHER_CONTROLLER_REF, AnimatorControllerDesc{});
    }
    RunToMidTransition(f);
    const std::vector<Transform> pose = f.CapturePose();

    f.root.Get<Animator>().controller = OTHER_CONTROLLER_REF;
    f.Update(3);
    CHECK(SamePose(f.CapturePose(), pose));

    f.root.Get<Animator>().controller = CONTROLLER_REF;
    f.Update(1);
    CheckRestarted(f);
}

TEST_CASE("animator controller: time scale zero stops")
{
    ControllerFixture f;
    f.Update(10);
    const double progress = f.Output().current.progress;
    const std::vector<Transform> pose = f.CapturePose();
    CHECK(progress > 0.0);
    f.Update(10, 0.0f);
    CHECK(f.Output().current.progress == progress);
    CHECK(SamePose(f.CapturePose(), pose));
}

TEST_CASE("animator controller: disabling the animator keeps everything")
{
    ControllerFixture f;
    RunToMidTransition(f);
    f.root.Get<Animator>().enabled = false;
    const std::vector<Transform> pose = f.CapturePose();
    f.Update(10);
    CHECK(SamePose(f.CapturePose(), pose));

    f.root.Get<Animator>().enabled = true;
    f.Update(1);
    REQUIRE(f.Output().next.has_value());
    CHECK(f.Output().current.state == 0);
    CHECK(f.Output().next->state == 1);
    CHECK(f.Output().weight == doctest::Approx(7.0 / 15.0).epsilon(0.001));
    CHECK(f.GetBool(0));
}

TEST_CASE("animator controller: disabling the entity restarts")
{
    ControllerFixture f;
    Entity parent = *f.scene.CreateEntity(TestGuid(2));
    parent.Add(Transform{});
    parent.Add(EntityInfo{.name = "Parent"});
    REQUIRE(f.scene.SetParent(f.root, parent, 0).has_value());
    Entity disabled = f.root;
    SUBCASE("自分")
    {
    }
    SUBCASE("親")
    {
        disabled = parent;
    }
    RunToMidTransition(f);
    disabled.Get<EntityInfo>().is_active = false;
    f.Update(10);
    disabled.Get<EntityInfo>().is_active = true;
    f.Update(1);
    CheckRestarted(f);
}

TEST_CASE("animator controller: a parameter set on the enabling frame survives")
{
    ControllerFixture f;
    f.Update(5);
    f.root.Get<EntityInfo>().is_active = false;
    f.Update(3);
    f.root.Get<EntityInfo>().is_active = true;
    f.SetBool(0, true);
    f.Update(1);
    REQUIRE(f.Output().next.has_value());
    CHECK(f.Output().next->state == 1);
    CHECK(f.Output().weight == 0.0f);
    CHECK(f.GetBool(0));
}

TEST_CASE("animator controller: an empty motion returns to the start pose")
{
    ControllerFixture f(MakeWalkController(0.4f, CLIP_A_REF, AssetRef{}));
    f.controllers.AddClip(CLIP_A_REF, MakeSpineClip());
    Entity spine = BoneEntity(f, "spine");
    const Transform start = spine.Read<Transform>();

    f.Update(1, 0.1f);
    CHECK(AngleDegrees(start.local_rotation, spine.Read<Transform>().local_rotation) ==
          doctest::Approx(60.0).epsilon(0.001));
    f.SetBool(0, true);
    // 0.1 秒を足した和の丸めで、終わる更新が 1 つずれてもよいようにする。
    int transition_frames = 0;
    for (int frame = 0; frame < 6 && !f.Output().has_finished_transition; ++frame)
    {
        f.Update(1, 0.1f);
        // 遷移の途中も、終わった更新も、始めの姿勢と混ぜない。
        CHECK(AngleDegrees(start.local_rotation, spine.Read<Transform>().local_rotation) ==
              doctest::Approx(60.0).epsilon(0.001));
        transition_frames += f.Output().next.has_value() ? 1 : 0;
    }
    CHECK(transition_frames >= 3);
    REQUIRE(f.Output().has_finished_transition);
    CHECK(f.Output().current.state == 1);

    f.Update(1, 0.1f);
    CHECK(AngleDegrees(start.local_rotation, spine.Read<Transform>().local_rotation) <= 0.001);
}

TEST_CASE("animator controller: leaving an empty motion shows only the clip")
{
    ControllerFixture f(MakeWalkController(0.4f, AssetRef{}, CLIP_A_REF));
    f.controllers.AddClip(CLIP_A_REF, MakeSpineClip());
    Entity spine = BoneEntity(f, "spine");
    const Transform start = spine.Read<Transform>();

    f.Update(1, 0.1f);
    CHECK(AngleDegrees(start.local_rotation, spine.Read<Transform>().local_rotation) <= 0.001);
    f.SetBool(0, true);
    f.Update(1, 0.1f);
    CHECK(f.Output().weight == 0.0f);
    CHECK(AngleDegrees(start.local_rotation, spine.Read<Transform>().local_rotation) ==
          doctest::Approx(60.0).epsilon(0.001));
    f.Update(1, 0.1f);
    CHECK(f.Output().weight == doctest::Approx(0.25).epsilon(0.001));
    CHECK(AngleDegrees(start.local_rotation, spine.Read<Transform>().local_rotation) ==
          doctest::Approx(60.0).epsilon(0.001));
}

TEST_CASE("animator controller: a replaced controller returns unused bones")
{
    ControllerFixture f(MakeSingleStateController(CLIP_A_REF));
    f.controllers.AddClip(CLIP_A_REF, MakeSpineClip(true));
    f.controllers.AddClip(CLIP_B_REF, MakeConstantClip({{"head", AroundX(30.0)}}));
    f.controllers.Replace(OTHER_CONTROLLER_REF, MakeSingleStateController(CLIP_B_REF));
    Entity spine = BoneEntity(f, "spine");
    Entity head = BoneEntity(f, "head");
    const Transform spine_start = spine.Read<Transform>();
    const Transform head_start = head.Read<Transform>();

    f.Update(3);
    CHECK(AngleDegrees(spine_start.local_rotation, spine.Read<Transform>().local_rotation) ==
          doctest::Approx(60.0).epsilon(0.001));

    f.root.Get<Animator>().controller = OTHER_CONTROLLER_REF;
    f.Update(1);
    CHECK(spine.Read<Transform>().local_rotation == spine_start.local_rotation);
    CHECK(AngleDegrees(head_start.local_rotation, head.Read<Transform>().local_rotation) ==
          doctest::Approx(30.0).epsilon(0.001));
}

TEST_CASE("animator controller: another controller starts from its entry")
{
    ControllerFixture f;
    f.controllers.Replace(OTHER_CONTROLLER_REF, MakeWalkController(0.25f, IDLE_REF, WALK_REF, 1, true));
    f.Update(10);
    f.root.Get<Animator>().controller = OTHER_CONTROLLER_REF;
    f.Update(1);
    CHECK(f.Output().current.state == 1);
    CHECK_FALSE(f.Output().next.has_value());
    CHECK(f.Output().current.progress == doctest::Approx(FrameProgress(Provider().walk)).epsilon(1e-4));
    CHECK(f.GetBool(0));
}

TEST_CASE("animator controller: a reloaded controller restarts from its entry")
{
    ControllerFixture f;
    f.Update(10);
    f.controllers.Replace(CONTROLLER_REF, MakeWalkController(0.25f, IDLE_REF, WALK_REF, 1, true));
    f.Update(1);
    CHECK(f.Output().current.state == 1);
    CHECK_FALSE(f.Output().next.has_value());
    CHECK(f.Output().current.progress == doctest::Approx(FrameProgress(Provider().walk)).epsilon(1e-4));
    CHECK(f.GetBool(0));
}

TEST_CASE("animator controller: stopping returns to the saved pose")
{
    ControllerFixture f;
    const auto saved = WriteSceneYaml(f.scene);
    REQUIRE(saved.has_value());
    const auto load = [&saved]() {
        auto scene = std::make_unique<Scene>();
        REQUIRE(LoadSceneYaml(*scene, *saved).has_value());
        return scene;
    };
    SceneHolder holder(load());
    const std::vector<Transform> saved_pose = NodeTransforms(holder.Get());
    SetAnimationProvider(&f.controllers);
    RunAnimator(holder.Get(), 10);
    CHECK_FALSE(SamePose(NodeTransforms(holder.Get()), saved_pose));

    holder.Replace(load());
    CHECK(SamePose(NodeTransforms(holder.Get()), saved_pose));
    size_t animators = 0;
    holder.Get().ForEach<Animator>([&](Entity entity) {
        ++animators;
        CHECK_FALSE(entity.Has<AnimatorControllerPlayback>());
    });
    CHECK(animators == 1);
}

TEST_CASE("animator controller: a kept entity continues")
{
    SDEngine::Tests::SceneSwitchFixture test;
    test.AddDefaultScenes();
    test.Start("A");
    Entity root = *test.scene.CreateEntity(TestGuid(1));
    root.Add(Transform{});
    root.Add(EntityInfo{.name = "Character"});
    Animator animator;
    animator.controller = CONTROLLER_REF;
    root.Add(animator);
    AddCharacterNodes(test.scene, root, 1000);
    ControllerProvider controllers;
    controllers.Replace(CONTROLLER_REF, MakeWalkController());
    SetAnimationProvider(&controllers);

    test.RunFrame();
    test.manager.DontDestroyOnLoad(root);
    RunAnimator(test.scene, 30);
    root.Get<AnimatorControllerPlayback>().machine.GetParameters()[0].bool_value = true;
    RunAnimator(test.scene, 7);
    const AnimatorStateMachineOutput before = root.Read<AnimatorControllerPlayback>().machine.GetOutput();
    REQUIRE(before.next.has_value());

    const uint32_t switches = test.manager.GetSwitchCount();
    test.manager.LoadScene("B");
    test.RunFrame();
    REQUIRE(test.manager.GetSwitchCount() == switches + 1);
    const auto kept = test.scene.FindEntity(TestGuid(1));
    REQUIRE(kept.has_value());
    RunAnimator(test.scene, 1);
    SetAnimationProvider(nullptr);

    const AnimatorStateMachineOutput after = kept->Read<AnimatorControllerPlayback>().machine.GetOutput();
    CHECK(after.current.state == before.current.state);
    REQUIRE(after.next.has_value());
    CHECK(after.next->state == before.next->state);
    CHECK(after.weight == doctest::Approx(before.weight + 1.0 / 15.0).epsilon(0.001));
    CHECK(after.current.progress - before.current.progress ==
          doctest::Approx(FrameProgress(Provider().idle)).epsilon(1e-3));
}

TEST_CASE("animator controller: ten characters do not allocate")
{
    constexpr uint32_t CHARACTERS = 10;
    ControllerFixture f;
    std::vector<Entity> roots = {f.root};
    for (uint32_t k = 1; k < CHARACTERS; ++k)
    {
        Entity root = *f.scene.CreateEntity(TestGuid(1 + k));
        root.Add(Transform{});
        root.Add(EntityInfo{.name = "Character"});
        root.Add(f.root.Read<Animator>());
        AddCharacterNodes(f.scene, root, 1000 + 1000 * k);
        roots.push_back(root);
    }
    f.Update(1);
    uint32_t finished = 0;
    // 遷移が終わるたびに Walk を反転して、混ぜ続ける。
    const auto step = [&]() {
        for (Entity& root : roots)
        {
            AnimatorStateMachine& machine = root.Get<AnimatorControllerPlayback>().machine;
            const AnimatorStateMachineOutput& output = machine.GetOutput();
            if (!output.next.has_value())
            {
                finished += output.has_finished_transition ? 1 : 0;
                machine.GetParameters()[0].bool_value = output.current.state == 0;
            }
        }
        f.Update(1);
    };
    for (int frame = 0; frame < 60; ++frame)
    {
        step();
    }
    finished = 0;
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    for (int frame = 0; frame < 600; ++frame)
    {
        step();
    }
    CHECK(SDEngine::Tests::GetThreadAllocationCount() == before);
    // 600 フレームのあいだ、どの体も遷移をくり返している。
    CHECK(finished >= CHARACTERS * 30);
}
