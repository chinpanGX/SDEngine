#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Scene/AnimatorControllerTestHelpers.h"

namespace
{
    using namespace SDEngine::Tests::AnimatorTesting;
    using SDEngine::AssetRef;
    using SDEngine::Float3;
    using SDEngine::Float4;
    using SDEngine::Asset::AnimationClip;
    using SDEngine::Asset::AnimatorControllerDesc;
    using SDEngine::Asset::BlendTreeChildDesc;
    using SDEngine::Asset::BlendTreeDesc;
    using SDEngine::Tests::TestGuid;

    const AssetRef CLIP_A{TestGuid(910), 0};
    const AssetRef CLIP_B{TestGuid(911), 0};
    const AssetRef CLIP_C{TestGuid(912), 0};
    constexpr size_t SPEED = 0;
    constexpr size_t GO = 1;
    constexpr size_t INNER = 2;
    // 3 つの状態の添字。
    constexpr int32_t TREE = 0;
    constexpr int32_t OTHER = 1;

    Float4 AroundX(double degrees)
    {
        const double half = degrees * std::numbers::pi / 360.0;
        return {static_cast<float>(std::sin(half)), 0.0f, 0.0f, static_cast<float>(std::cos(half))};
    }

    // 2 つの回転の間の角度。内積の acos は、小さい角で誤差が大きいので使わない。
    template <typename A, typename B> double AngleDegrees(const A& a, const B& b)
    {
        const std::array<double, 4> p = {a.x, a.y, a.z, a.w};
        const std::array<double, 4> q = {b.x, b.y, b.z, b.w};
        double difference = 0.0;
        double sum = 0.0;
        for (size_t i = 0; i < p.size(); ++i)
        {
            difference += (p[i] - q[i]) * (p[i] - q[i]);
            sum += (p[i] + q[i]) * (p[i] + q[i]);
        }
        // q と -q は同じ回転。
        return 4.0 * std::atan2(std::sqrt(std::min(difference, sum)), std::sqrt(std::max(difference, sum))) * 180.0 /
               std::numbers::pi;
    }

    // 0 秒の from 度から、length 秒の to 度まで、等しい速さで回る。
    AnimationClip MakeTurnClip(const std::string& bone, double from, double to, float length)
    {
        AnimationClip clip = MakeConstantClip({{bone, AroundX(from)}});
        clip.tracks[0].rotation_keys[1] = {length, AroundX(to)};
        return clip;
    }

    BlendTreeChildDesc Child(const AssetRef& motion, float threshold, float speed = 1.0f)
    {
        return {.motion = motion, .threshold = threshold, .speed = speed};
    }

    BlendTreeChildDesc Nested(int32_t tree, float threshold)
    {
        return {.blend_tree = tree, .threshold = threshold};
    }

    // 木の状態（TREE）と、other の状態（OTHER）。Bool の Go が真で TREE から OTHER、偽で OTHER から TREE。
    AnimatorControllerDesc MakeTreeController(std::vector<BlendTreeDesc> trees, float value, const AssetRef& other = {},
                                              float duration = 1.0f)
    {
        AnimatorControllerDesc desc;
        desc.parameters = {
            {.name = "Speed", .type = SDEngine::Asset::AnimatorParameterType::Float, .default_float = value},
            {.name = "Go", .type = SDEngine::Asset::AnimatorParameterType::Bool},
            {.name = "Inner", .type = SDEngine::Asset::AnimatorParameterType::Float, .default_float = 0.5f}};
        desc.states = {
            {.name = "Tree", .blend_tree = 0, .transitions = {MakeBoolTransition(OTHER, GO, true, duration)}},
            {.name = "Other", .motion = other, .transitions = {MakeBoolTransition(TREE, GO, false, duration)}}};
        desc.default_state = TREE;
        desc.blend_trees = std::move(trees);
        return desc;
    }

    BlendTreeDesc Tree(std::vector<BlendTreeChildDesc> children, int32_t parameter = SPEED)
    {
        return {.parameter_x = parameter, .children = std::move(children)};
    }

    struct PlacedClip
    {
        AssetRef motion;
        SDEngine::Float2 position;
        float threshold = 0.0f;
    };

    // X は Speed、Y は Inner。
    AnimatorControllerDesc Make2DController(SDEngine::Asset::BlendTreeType type, const std::vector<PlacedClip>& clips,
                                            const SDEngine::Float2& value)
    {
        BlendTreeDesc tree = {.type = type, .parameter_x = SPEED, .parameter_y = INNER};
        for (const PlacedClip& clip : clips)
        {
            tree.children.push_back({.motion = clip.motion, .threshold = clip.threshold, .position = clip.position});
        }
        AnimatorControllerDesc desc = MakeTreeController({tree}, value.x);
        desc.parameters[INNER].default_float = value.y;
        return desc;
    }

    const HumanoidBoneRest& Rest(const char* bone)
    {
        const HumanoidBoneRest* rest = Provider().rest.Find(bone);
        REQUIRE(rest != nullptr);
        return *rest;
    }

    Entity BoneEntity(ControllerFixture& f, const char* bone)
    {
        return *f.scene.FindEntity(f.nodes[Rest(bone).node]);
    }

    // 始めの姿勢を、角度 0 にする。初めの更新より前に呼ぶ。
    void StartAtZero(ControllerFixture& f, const char* bone)
    {
        const Float4 zero = RetargetRotation(Rest(bone), AroundX(0.0));
        BoneEntity(f, bone).Get<Transform>().local_rotation = {zero.x, zero.y, zero.z, zero.w};
    }

    double Degrees(ControllerFixture& f, const char* bone)
    {
        return AngleDegrees(RetargetRotation(Rest(bone), AroundX(0.0)),
                            BoneEntity(f, bone).Read<Transform>().local_rotation);
    }

    void SetFloat(ControllerFixture& f, size_t index, float value)
    {
        f.Machine().GetParameters()[index].float_value = value;
    }
}

TEST_CASE("animator blend tree: children stay at the same fraction")
{
    ControllerFixture f(MakeTreeController({Tree({Child(CLIP_A, 0.0f), Child(CLIP_B, 1.0f)})}, 0.5f));
    f.controllers.AddClip(CLIP_A, MakeTurnClip("leftUpperArm", 0.0, 40.0, 1.0f));
    f.controllers.AddClip(CLIP_B, MakeTurnClip("rightUpperArm", 0.0, 40.0, 2.0f));
    StartAtZero(f, "leftUpperArm");
    StartAtZero(f, "rightUpperArm");
    double largest = 0.0;
    for (int32_t i = 0; i < 20; ++i)
    {
        CAPTURE(i);
        f.Update(1, 0.15f);
        const double left = Degrees(f, "leftUpperArm");
        CHECK(std::abs(left - Degrees(f, "rightUpperArm")) <= 0.1);
        largest = std::max(largest, left);
    }
    // 動かない実装を通さない。
    CHECK(largest > 10.0);
}

TEST_CASE("animator blend tree: a negative child speed reads backward")
{
    AnimatorControllerDesc desc = MakeTreeController({Tree({Child(CLIP_A, 0.0f, -1.0f)})}, 0.0f);
    double expected = 67.5;
    SUBCASE("the state plays forward")
    {
    }
    SUBCASE("the state plays backward")
    {
        desc.states[TREE].speed = -1.0f;
        expected = 22.5;
    }
    ControllerFixture f(std::move(desc));
    f.controllers.AddClip(CLIP_A, MakeTurnClip("spine", 0.0, 90.0, 1.0f));
    f.Update(1, 0.25f);
    CHECK(std::abs(Degrees(f, "spine") - expected) <= 0.1);
}

TEST_CASE("animator blend tree: rotations are added in order")
{
    ControllerFixture f(MakeTreeController(
        {Tree({Child(CLIP_A, 0.0f), Nested(1, 1.0f)}), Tree({Child(CLIP_B, 0.0f), Child(CLIP_C, 1.0f)}, INNER)}, 0.5f));
    f.controllers.AddClip(CLIP_A, MakeConstantClip({{"spine", AroundX(0.0)}}));
    f.controllers.AddClip(CLIP_B, MakeConstantClip({{"spine", AroundX(90.0)}}));
    f.controllers.AddClip(CLIP_C, MakeConstantClip({{"spine", AroundX(170.0)}}));
    f.Update(1);
    CHECK(std::abs(Degrees(f, "spine") - 62.7306) <= 0.01);
}

TEST_CASE("animator blend tree: a missing bone uses the start pose")
{
    ControllerFixture f(MakeTreeController({Tree({Child(CLIP_A, 0.0f), Child(CLIP_B, 1.0f)})}, 0.25f));
    f.controllers.AddClip(CLIP_A, MakeConstantClip({{"spine", AroundX(120.0)}}));
    f.controllers.AddClip(CLIP_B, MakeConstantClip({{"head", AroundX(0.0)}}));
    StartAtZero(f, "spine");
    f.Update(1);
    CHECK(std::abs(Degrees(f, "spine") - 92.204) <= 0.01);
}

TEST_CASE("animator blend tree: an empty tree acts like an empty motion")
{
    const auto make = [](bool has_tree) {
        AnimatorControllerDesc desc = MakeTreeController({Tree({})}, 0.0f, WALK_REF, 0.5f);
        desc.states[TREE].blend_tree = has_tree ? 0 : -1;
        desc.default_state = OTHER;
        desc.parameters[GO].default_bool = true;
        return desc;
    };
    ControllerFixture tree(make(true));
    ControllerFixture empty(make(false));
    for (ControllerFixture* f : {&tree, &empty})
    {
        f->Update(10);
        f->SetBool(GO, false);
    }
    for (int32_t i = 0; i < 60; ++i)
    {
        CAPTURE(i);
        tree.Update(1);
        empty.Update(1);
        CHECK(tree.Output() == empty.Output());
        CHECK(SamePose(tree.CapturePose(), empty.CapturePose()));
    }
    CHECK(tree.Output().current.state == TREE);
}

TEST_CASE("animator blend tree: an empty nested tree blends the start pose in a transition")
{
    AnimatorControllerDesc desc =
        MakeTreeController({Tree({Child(CLIP_A, 0.0f), Nested(1, 1.0f)}), Tree({})}, 1.0f, CLIP_B);
    bool go = true;
    SUBCASE("from the tree")
    {
    }
    SUBCASE("to the tree")
    {
        go = false;
        desc.default_state = OTHER;
        desc.parameters[GO].default_bool = true;
    }
    ControllerFixture f(std::move(desc));
    f.controllers.AddClip(CLIP_A, MakeConstantClip({{"spine", AroundX(90.0)}}));
    f.controllers.AddClip(CLIP_B, MakeConstantClip({{"spine", AroundX(120.0)}}));
    StartAtZero(f, "spine");
    f.Update(1, 0.1f);
    f.SetBool(GO, go);
    f.Update(1, 0.1f);
    f.Update(2, 0.25f);
    REQUIRE(f.Output().next.has_value());
    CHECK(f.Output().weight == doctest::Approx(0.5).epsilon(1e-5));
    CHECK(std::abs(Degrees(f, "spine") - 60.0) <= 0.01);
}

TEST_CASE("animator blend tree: the value can change during a transition")
{
    const BlendTreeDesc tree = Tree({Child(CLIP_A, 0.0f), Child(CLIP_B, 1.0f)});
    AnimatorControllerDesc desc = MakeTreeController({tree, tree}, 0.0f);
    desc.states[OTHER].blend_tree = 1;
    ControllerFixture f(std::move(desc));
    f.controllers.AddClip(CLIP_A, MakeTurnClip("spine", 10.0, 10.0, 1.0f));
    f.controllers.AddClip(CLIP_B, MakeTurnClip("spine", 80.0, 80.0, 2.0f));
    f.Update(1, 0.1f);
    f.SetBool(GO, true);
    f.Update(1, 0.1f);
    const auto step = [&](double expected) {
        REQUIRE(f.Output().next.has_value());
        const AnimatorStateMachineOutput before = f.Output();
        f.Update(1, 0.1f);
        REQUIRE(f.Output().next.has_value());
        CHECK(std::abs(f.Output().current.progress - before.current.progress - expected) <= 0.001);
        CHECK(std::abs(f.Output().next->progress - before.next->progress - expected) <= 0.001);
        CHECK(std::isfinite(f.Output().weight));
    };
    step(0.1);
    step(0.1);
    CHECK(std::abs(Degrees(f, "spine") - 10.0) <= 0.01);
    SetFloat(f, SPEED, 1.0f);
    step(0.05);
    CHECK(std::abs(Degrees(f, "spine") - 80.0) <= 0.01);
    step(0.05);
}

TEST_CASE("animator blend tree: a changed value keeps the progress")
{
    ControllerFixture f(MakeTreeController({Tree({Child(CLIP_A, 0.0f), Child(CLIP_B, 1.0f)})}, 0.0f));
    f.controllers.AddClip(CLIP_A, MakeTurnClip("spine", 0.0, 90.0, 1.0f));
    f.controllers.AddClip(CLIP_B, MakeTurnClip("spine", 0.0, 90.0, 2.0f));
    f.Update(1, 0.5f);
    CHECK(std::abs(f.Output().current.progress - 0.5) <= 0.001);
    SetFloat(f, SPEED, 1.0f);
    f.Update(1, 0.1f);
    CHECK(std::abs(f.Output().current.progress - 0.55) <= 0.001);
}

TEST_CASE("animator blend tree: the relative duration follows the length")
{
    AnimatorControllerDesc desc = MakeTreeController({Tree({Child(CLIP_A, 0.0f), Child(CLIP_B, 1.0f)})}, 0.0f, CLIP_A);
    desc.states[TREE].transitions[0].has_fixed_duration = false;
    ControllerFixture f(std::move(desc));
    f.controllers.AddClip(CLIP_A, MakeTurnClip("spine", 0.0, 90.0, 1.0f));
    f.controllers.AddClip(CLIP_B, MakeTurnClip("spine", 0.0, 90.0, 2.0f));
    f.Update(1, 0.1f);
    f.SetBool(GO, true);
    f.Update(1, 0.1f);
    CHECK(f.Output().weight == 0.0f);
    f.Update(1, 0.2f);
    CHECK(std::abs(f.Output().weight - 0.2) <= 0.001);
    SetFloat(f, SPEED, 1.0f);
    f.Update(1, 0.2f);
    CHECK(std::abs(f.Output().weight - 0.3) <= 0.001);
}

TEST_CASE("animator blend tree: updating does not allocate")
{
    constexpr uint32_t CHARACTERS = 10;
    ControllerFixture f(MakeTreeController(
        {Tree({Child(IDLE_REF, 0.0f), Nested(1, 1.0f)}), Tree({Child(WALK_REF, 0.0f), Child(CLIP_A, 1.0f)}, INNER)},
        0.0f, WALK_REF, 0.25f));
    f.controllers.AddClip(CLIP_A, MakeConstantClip({{"spine", AroundX(30.0)}}));
    std::vector<Entity> roots = {f.root};
    for (uint32_t k = 1; k < CHARACTERS; ++k)
    {
        Entity root = *f.scene.CreateEntity(TestGuid(1 + k));
        root.Add(Transform{});
        root.Add(f.root.Read<Animator>());
        AddCharacterNodes(f.scene, root, 1000 + 1000 * k);
        roots.push_back(root);
    }
    f.Update(1);
    uint32_t transitions = 0;
    const auto step = [&](int32_t frame) {
        for (Entity& root : roots)
        {
            AnimatorStateMachine& machine = root.Get<AnimatorControllerPlayback>().machine;
            machine.GetParameters()[SPEED].float_value = static_cast<float>(frame % 11) * 0.1f;
            machine.GetParameters()[INNER].float_value = static_cast<float>(frame % 7) * 0.15f;
            if (!machine.GetOutput().next)
            {
                ++transitions;
                machine.GetParameters()[GO].bool_value = machine.GetOutput().current.state == TREE;
            }
        }
        f.Update(1);
    };
    for (int32_t frame = 0; frame < 60; ++frame)
    {
        step(frame);
    }
    transitions = 0;
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    for (int32_t frame = 0; frame < 120; ++frame)
    {
        step(frame);
    }
    CHECK(SDEngine::Tests::GetThreadAllocationCount() == before);
    CHECK(transitions >= CHARACTERS * 4);
    CHECK_FALSE(roots[0].Read<AnimatorControllerPlayback>().leaf_pose.empty());
}

TEST_CASE("animator blend tree: a 2d tree moves the bones")
{
    const auto measure = [](const std::vector<PlacedClip>& clips) {
        ControllerFixture f(Make2DController(SDEngine::Asset::BlendTreeType::FreeformCartesian2D, clips, {0.1f, 0.6f}));
        f.controllers.AddClip(CLIP_A, MakeConstantClip({{"spine", AroundX(0.0)}}));
        f.controllers.AddClip(CLIP_B, MakeConstantClip({{"spine", AroundX(120.0)}}));
        f.controllers.AddClip(CLIP_C, MakeConstantClip({{"spine", AroundX(240.0)}}));
        f.Update(1);
        return Degrees(f, "spine");
    };
    // しきい値で並べ替えると、2 つの結果が入れ替わる。
    const double up_first =
        measure({{CLIP_A, {0.0f, 0.0f}, 0.0f}, {CLIP_B, {0.0f, 1.0f}, 2.0f}, {CLIP_C, {1.0f, 0.0f}, 1.0f}});
    const double right_first =
        measure({{CLIP_A, {0.0f, 0.0f}, 0.0f}, {CLIP_C, {1.0f, 0.0f}, 2.0f}, {CLIP_B, {0.0f, 1.0f}, 1.0f}});
    CAPTURE(up_first);
    CAPTURE(right_first);
    CHECK(std::abs(up_first - 86.0078) <= 0.01);
    CHECK(std::abs(right_first - 60.0) <= 0.01);
}

TEST_CASE("animator blend tree: a 2d tree sets the cycle length")
{
    ControllerFixture f(Make2DController(SDEngine::Asset::BlendTreeType::SimpleDirectional2D,
                                         {{CLIP_A, {0.0f, 0.0f}},
                                          {CLIP_B, {0.0f, 1.0f}},
                                          {CLIP_C, {1.0f, 0.0f}},
                                          {CLIP_A, {0.0f, -1.0f}},
                                          {CLIP_A, {-1.0f, 0.0f}}},
                                         {0.25f, 0.5f}));
    f.controllers.AddClip(CLIP_A, MakeTurnClip("spine", 0.0, 90.0, 1.0f));
    f.controllers.AddClip(CLIP_B, MakeTurnClip("spine", 0.0, 90.0, 2.0f));
    f.controllers.AddClip(CLIP_C, MakeTurnClip("spine", 0.0, 90.0, 4.0f));
    f.Update(1, 0.1f);
    CHECK(std::abs(f.Output().current.progress - 0.1 / 2.25) <= 0.001);
}

TEST_CASE("animator blend tree: a 2d tree does not allocate")
{
    using SDEngine::Asset::BlendTreeType;
    for (const BlendTreeType type :
         {BlendTreeType::SimpleDirectional2D, BlendTreeType::FreeformDirectional2D, BlendTreeType::FreeformCartesian2D})
    {
        CAPTURE(static_cast<int32_t>(type));
        ControllerFixture f(Make2DController(
            type, {{IDLE_REF, {0.0f, 0.0f}}, {WALK_REF, {0.0f, 1.0f}}, {CLIP_A, {1.0f, 0.0f}}}, {0.0f, 0.0f}));
        f.controllers.AddClip(CLIP_A, MakeConstantClip({{"spine", AroundX(30.0)}}));
        const auto step = [&](int32_t frame) {
            SetFloat(f, SPEED, static_cast<float>(frame % 11) * 0.1f);
            SetFloat(f, INNER, static_cast<float>(frame % 7) * 0.15f);
            f.Update(1);
        };
        f.Update(1);
        for (int32_t frame = 0; frame < 60; ++frame)
        {
            step(frame);
        }
        const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
        for (int32_t frame = 0; frame < 120; ++frame)
        {
            step(frame);
        }
        CHECK(SDEngine::Tests::GetThreadAllocationCount() == before);
    }
}

TEST_CASE("animator blend tree: hip positions are added")
{
    const auto measure = [](AnimatorControllerDesc desc) {
        ControllerFixture f(std::move(desc));
        const auto make = [](const Float3& position) {
            AnimationClip clip = MakeConstantClip({{"hips", AroundX(0.0)}});
            clip.tracks[0].rest_translation = {0.0f, 1.0f, 0.0f};
            clip.tracks[0].translation_keys = {{0.0f, position}, {1.0f, position}};
            return clip;
        };
        f.controllers.AddClip(CLIP_A, make({0.2f, 1.0f, -0.4f}));
        f.controllers.AddClip(CLIP_B, make({-0.6f, 1.5f, 0.3f}));
        f.Update(1);
        return BoneEntity(f, "hips").Read<Transform>().local_position;
    };
    const auto a = measure(MakeSingleStateController(CLIP_A));
    const auto b = measure(MakeSingleStateController(CLIP_B));
    const auto average = measure(MakeTreeController({Tree({Child(CLIP_A, 0.0f), Child(CLIP_B, 1.0f)})}, 0.5f));
    const auto sum = measure(MakeTreeController({Tree({Child(CLIP_A, 1.0f), Child(CLIP_B, 1.0f)})}, 1.0f));
    REQUIRE(std::abs(a.x - b.x) > 0.1f);
    const auto check = [](double actual, double expected) { CHECK(std::abs(actual - expected) <= 0.001); };
    check(average.x, (a.x + b.x) / 2.0);
    check(average.y, (a.y + b.y) / 2.0);
    check(average.z, (a.z + b.z) / 2.0);
    check(sum.x, a.x + b.x);
    check(sum.y, a.y + b.y);
    check(sum.z, a.z + b.z);
}
