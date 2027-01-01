#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AvatarMaskFile.h"
#include "Common/AllocationCounter.h"
#include "Scene/Animation/AnimatorControl.h"
#include "Scene/AnimatorLayerTestHelpers.h"

namespace
{
    using namespace SDEngine::Tests::AnimatorTesting;
    using SDEngine::AssetRef;
    using SDEngine::Asset::AnimationClip;
    using SDEngine::Asset::AnimatorControllerDesc;
    using SDEngine::Asset::AnimatorLayerBlending;
    using SDEngine::Asset::AnimatorParameterType;
    using SDEngine::Asset::AnimatorStateDesc;
    using SDEngine::Asset::AnimatorTransitionDesc;
    using SDEngine::Asset::AvatarMaskData;
    using SDEngine::Asset::AvatarMaskPart;
    using SDEngine::Tests::TestGuid;

    const AssetRef MASK_REF{TestGuid(5900), 31900000};
    constexpr double ANGLE_TOLERANCE = 0.01;
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    constexpr float POSITIVE_INFINITY = std::numeric_limits<float>::infinity();
    constexpr size_t GO = 0;
    constexpr size_t CUT = 1;

    AnimatorControl Control(ControllerFixture& f)
    {
        return AnimatorControl(f.scene, f.root);
    }

    std::vector<SDEngine::Asset::AnimatorParameterDesc> BoolParameters()
    {
        return {{.name = "Go", .type = AnimatorParameterType::Bool},
                {.name = "Cut", .type = AnimatorParameterType::Bool}};
    }

    void CheckArm(ControllerFixture& f, double expected)
    {
        CAPTURE(expected);
        const double actual = ArmDegrees(f);
        CAPTURE(actual);
        CHECK(std::abs(actual - expected) <= ANGLE_TOLERANCE);
    }

    // delta 秒ずつ進めて、左の上腕の角度を順に比べる。
    void CheckArmSteps(ControllerFixture& f, const std::vector<double>& expected, float delta = 0.25f)
    {
        for (const double degrees : expected)
        {
            f.Update(1, delta);
            CheckArm(f, degrees);
        }
    }

    AvatarMaskData MaskWithout(AvatarMaskPart part)
    {
        AvatarMaskData mask;
        mask.parts[static_cast<size_t>(part)] = false;
        return mask;
    }

    bool SameTransform(const Transform& a, const Transform& b)
    {
        return a.local_position == b.local_position && a.local_rotation == b.local_rotation;
    }

    // Humanoid の骨のうち、2 つの姿勢で違うもの。
    std::set<std::string> FindChangedBones(const std::vector<Transform>& a, const std::vector<Transform>& b)
    {
        std::set<std::string> changed;
        for (const HumanoidBoneRest& rest : Provider().rest.bones)
        {
            if (!SameTransform(a[rest.node], b[rest.node]))
            {
                changed.insert(rest.bone);
            }
        }
        return changed;
    }
}

TEST_CASE("animator layers: override follows the weight")
{
    ControllerFixture base(MakeLayeredController(U(20), {}));
    AddAngles(base);
    base.Update(1);
    for (const float weight : {0.0f, 0.25f, 0.5f, 1.0f})
    {
        CAPTURE(weight);
        ControllerFixture f(MakeLayeredController(U(20), {MakeLayer({{.name = "Up", .motion = U(80)}}, weight)}));
        AddAngles(f);
        f.Update(1);
        const auto actual = BoneEntity(f, ARM).Read<Transform>().local_rotation;
        const BonePose lower{.rotation = RetargetRotation(Rest(ARM), AroundX(20.0))};
        const BonePose upper{.rotation = RetargetRotation(Rest(ARM), AroundX(80.0))};
        BonePose expected;
        BlendPoses({&lower, 1}, {&upper, 1}, weight, {&expected, 1});
        CHECK(std::abs(actual.x - expected.rotation.x) <= 0.001f);
        CHECK(std::abs(actual.y - expected.rotation.y) <= 0.001f);
        CHECK(std::abs(actual.z - expected.rotation.z) <= 0.001f);
        CHECK(std::abs(actual.w - expected.rotation.w) <= 0.001f);
        if (weight == 0.0f)
        {
            CHECK(SamePose(f.CapturePose(), base.CapturePose()));
        }
    }
}

TEST_CASE("animator layers: weights are clamped when used")
{
    ControllerFixture f(MakeLayeredController(U(20), {MakeLayer({{.name = "Up", .motion = U(80)}})}));
    AddAngles(f);
    const auto pose_at = [&f](float weight) {
        Control(f).SetLayerWeight(1, weight);
        f.Update(1);
        return f.CapturePose();
    };
    const auto none = pose_at(0.0f);
    const auto full = pose_at(1.0f);
    REQUIRE_FALSE(SamePose(none, full));

    CHECK(SamePose(pose_at(-1.0f), none));
    CHECK(Control(f).GetLayerWeight(1) == -1.0f);
    CHECK(SamePose(pose_at(2.0f), full));
    CHECK(Control(f).GetLayerWeight(1) == 2.0f);
    CHECK(SamePose(pose_at(NOT_A_NUMBER), none));
    CHECK(std::isnan(Control(f).GetLayerWeight(1)));
    CHECK(SamePose(pose_at(POSITIVE_INFINITY), none));
    CHECK(Control(f).GetLayerWeight(1) == POSITIVE_INFINITY);
}

TEST_CASE("animator layers: additive weights are not limited to one")
{
    ControllerFixture f(MakeLayeredController(U(20), {MakeLayer({{.name = "Up", .motion = Step(120), .speed = 0.0f}},
                                                                0.0f, AnimatorLayerBlending::Additive)}));
    AddAngles(f);
    Control(f).Play("Up", 0.5f, 1);
    f.Update(1);
    const auto lower = f.CapturePose();
    const auto lower_arm = BoneEntity(f, ARM).Read<Transform>().local_rotation;
    for (const auto& [weight, expected] : std::array<std::pair<float, double>, 2>{{{1.0f, 120.0}, {2.0f, 147.796}}})
    {
        CAPTURE(weight);
        Control(f).SetLayerWeight(1, weight);
        f.Update(1);
        const double actual = AngleDegrees(lower_arm, BoneEntity(f, ARM).Read<Transform>().local_rotation);
        CAPTURE(actual);
        CHECK(std::abs(actual - expected) <= ANGLE_TOLERANCE);
        CHECK(Control(f).GetLayerWeight(1) == weight);
    }
    for (const float weight : {-1.0f, NOT_A_NUMBER, POSITIVE_INFINITY})
    {
        CAPTURE(weight);
        Control(f).SetLayerWeight(1, weight);
        f.Update(1);
        CHECK(SamePose(f.CapturePose(), lower));
    }
}

TEST_CASE("animator layers: three layers are applied in order")
{
    ControllerFixture f(MakeLayeredController(U(0), {MakeLayer({{.name = "First", .motion = U(40)}}, 0.5f),
                                                     MakeLayer({{.name = "Second", .motion = U(80)}}, 0.5f)}));
    AddAngles(f);
    f.Update(1);
    CheckArm(f, 50.0);
}

TEST_CASE("animator layers: an empty state leaves the lower pose")
{
    AnimatorControllerDesc desc = MakeLayeredController(
        U(20), {MakeLayer({{.name = "Up", .motion = U(80), .transitions = {MakeBoolTransition(1, GO, true, 1.0f)}},
                           {.name = "Empty"}})});
    desc.parameters = BoolParameters();
    ControllerFixture f(std::move(desc));
    AddAngles(f);
    f.Update(1);
    f.SetBool(GO, true);
    f.Update(1, 0.0f);
    CheckArm(f, 80.0);
    CheckArmSteps(f, {65.26, 50.0, 34.74, 20.0, 20.0});
}

TEST_CASE("animator layers: an interruption keeps the strength")
{
    // 状態 0 から 1 への遷移に、状態 0 から 2 への遷移が割り込む。
    AnimatorTransitionDesc first = MakeBoolTransition(1, GO, true, 1.0f);
    first.interruption_source = SDEngine::Asset::TransitionInterruptionSource::CurrentState;
    const std::vector<AnimatorTransitionDesc> transitions = {MakeBoolTransition(2, CUT, true, 1.0f), first};
    std::vector<AnimatorStateDesc> states;
    std::vector<double> expected;
    SUBCASE("a clip interrupts a fade to an empty state")
    {
        states = {{.name = "Up", .motion = U(80), .transitions = transitions},
                  {.name = "Empty"},
                  {.name = "Cut", .motion = U(100)}};
        expected = {50.0, 60.83, 72.92, 86.08, 100.0};
    }
    SUBCASE("an empty state interrupts a blend of two clips")
    {
        states = {{.name = "Low", .motion = U(0), .transitions = transitions},
                  {.name = "High", .motion = U(80)},
                  {.name = "Empty"}};
        expected = {40.0, 35.01, 30.0, 24.99, 20.0};
    }
    AnimatorControllerDesc desc = MakeLayeredController(U(20), {MakeLayer(states)});
    desc.parameters = BoolParameters();
    ControllerFixture f(std::move(desc));
    AddAngles(f);
    f.Update(1);
    f.SetBool(GO, true);
    f.Update(1, 0.0f);
    f.Update(2, 0.25f);
    CheckArm(f, expected[0]);
    f.SetBool(CUT, true);
    CheckArmSteps(f, expected);
}

TEST_CASE("animator layers: bones missing from a clip")
{
    SUBCASE("a transition")
    {
        AnimatorControllerDesc desc = MakeLayeredController(
            U(20), {MakeLayer({{.name = "Up", .motion = U(40), .transitions = {MakeBoolTransition(1, GO, true, 1.0f)}},
                               {.name = "Other", .motion = OTHER_BONE_REF}})});
        desc.parameters = BoolParameters();
        ControllerFixture f(std::move(desc));
        AddAngles(f);
        StartArmAt(f, 10.0);
        f.Update(1);
        f.SetBool(GO, true);
        f.Update(1, 0.0f);
        CheckArm(f, 40.0);
        CheckArmSteps(f, {32.53, 25.0, 17.47, 20.0});
    }
    SUBCASE("a blend tree")
    {
        AnimatorControllerDesc desc = MakeLayeredController(U(20), {MakeLayer({{.name = "Tree", .blend_tree = 0}})});
        desc.parameters = {{.name = "Speed", .default_float = 0.5f}};
        desc.blend_trees = {
            {.parameter_x = 0,
             .children = {{.motion = U(40), .threshold = 0.0f}, {.motion = OTHER_BONE_REF, .threshold = 1.0f}}}};
        ControllerFixture f(std::move(desc));
        AddAngles(f);
        StartArmAt(f, 10.0);
        f.Update(1);
        CheckArm(f, 25.0);
        Control(f).SetFloat("Speed", 0.0f);
        f.Update(1);
        CheckArm(f, 40.0);
        // 重み 0 の子だけにあるボーンは、下の姿勢のまま。
        Control(f).SetFloat("Speed", 1.0f);
        f.Update(1);
        CheckArm(f, 20.0);
    }
}

TEST_CASE("animator layers: the base pose is not mixed into held poses")
{
    const auto run = [](std::vector<SDEngine::Asset::AnimatorLayerDesc> layers) {
        AnimatorTransitionDesc first = MakeBoolTransition(1, GO, true, 1.0f);
        first.interruption_source = SDEngine::Asset::TransitionInterruptionSource::CurrentState;
        AnimatorControllerDesc desc;
        desc.parameters = BoolParameters();
        desc.states = {{.name = "A", .motion = U(0), .transitions = {MakeBoolTransition(2, CUT, true, 1.0f), first}},
                       {.name = "B", .motion = U(80)},
                       {.name = "C", .motion = U(20)}};
        desc.default_state = 0;
        desc.upper_layers = std::move(layers);
        ControllerFixture f(std::move(desc));
        AddAngles(f);
        f.Update(1);
        f.SetBool(GO, true);
        f.Update(3, 0.25f);
        f.SetBool(CUT, true);
        f.Update(1, 0.25f);
        REQUIRE(f.Output().blends_from_held_pose);
        return f.root.Read<AnimatorControllerPlayback>().held_pose;
    };
    const std::vector<BonePose> alone = run({});
    const std::vector<BonePose> layered = run({MakeLayer({{.name = "Up", .motion = U(100)}}, 0.5f)});
    CHECK(AngleDegrees(alone.at(0).rotation, RetargetRotation(Rest(ARM), AroundX(40.0))) <= ANGLE_TOLERANCE);
    CHECK(std::ranges::equal(alone, layered, [](const BonePose& a, const BonePose& b) {
        return a.rotation.x == b.rotation.x && a.rotation.y == b.rotation.y && a.rotation.z == b.rotation.z &&
               a.rotation.w == b.rotation.w;
    }));
}

TEST_CASE("animator layers: masked bones keep the lower pose")
{
    AnimatorLayerBlending blending = AnimatorLayerBlending::Override;
    SUBCASE("override")
    {
    }
    SUBCASE("additive")
    {
        blending = AnimatorLayerBlending::Additive;
    }
    const auto run = [blending](std::optional<AvatarMaskData> mask, bool has_layer) {
        auto layer = MakeLayer({{.name = "Walk", .motion = WALK_REF}}, 1.0f, blending);
        layer.mask = MASK_REF;
        ControllerFixture f(
            MakeLayeredController(IDLE_REF, has_layer ? std::vector{layer} : std::vector<decltype(layer)>{}));
        if (mask)
        {
            f.controllers.AddMask(MASK_REF, *mask);
        }
        f.Update(3, 0.1f);
        return f.CapturePose();
    };
    const auto base = run(std::nullopt, false);
    const std::set<std::string> moved = FindChangedBones(base, run(std::nullopt, true));
    for (uint8_t i = 0; i < SDEngine::Asset::AVATAR_MASK_PART_COUNT; ++i)
    {
        CAPTURE(i);
        const auto part = static_cast<AvatarMaskPart>(i);
        std::set<std::string> expected = moved;
        std::erase_if(expected,
                      [part](const std::string& bone) { return SDEngine::Asset::FindAvatarMaskPart(bone) == part; });
        // 同梱の歩きは、体の部位を全部動かす。外しても何も変わらないなら、確かめたことにならない。
        if (part <= AvatarMaskPart::RightArm)
        {
            CHECK(expected.size() < moved.size());
        }
        CHECK(FindChangedBones(base, run(MaskWithout(part), true)) == expected);
    }
}

TEST_CASE("animator layers: the base mask restores the start pose")
{
    AnimatorControllerDesc desc = MakeSingleStateController(WALK_REF);
    desc.base_mask = MASK_REF;
    ControllerFixture f(std::move(desc));
    f.controllers.AddMask(MASK_REF, MaskWithout(AvatarMaskPart::LeftArm));
    const auto start = f.CapturePose();
    f.Update(3, 0.1f);
    const std::set<std::string> moved = FindChangedBones(start, f.CapturePose());
    CHECK_FALSE(moved.contains("leftUpperArm"));
    CHECK_FALSE(moved.contains("leftLowerArm"));
    CHECK(moved.contains("rightUpperArm"));
}

TEST_CASE("animator layers: a changed mask keeps the states")
{
    auto layer = MakeLayer({{.name = "Up", .motion = U(80)}}, 0.0f);
    layer.mask = MASK_REF;
    ControllerFixture f(MakeLayeredController(U(20), {layer}));
    AddAngles(f);
    f.controllers.AddMask(MASK_REF, MaskWithout(AvatarMaskPart::LeftArm));
    Control(f).SetLayerWeight(1, 1.0f);
    f.Update(4, 0.1f);
    CheckArm(f, 20.0);
    REQUIRE(std::abs(Upper(f).machine.GetOutput().current.progress - 0.4) <= 1e-5);

    f.controllers.AddMask(MASK_REF, AvatarMaskData{});
    f.Update(1, 0.0f);
    CheckArm(f, 80.0);
    CHECK(std::abs(Upper(f).machine.GetOutput().current.progress - 0.4) <= 1e-5);
    CHECK(Control(f).GetLayerWeight(1) == 1.0f);

    f.controllers.AddMask(MASK_REF, MaskWithout(AvatarMaskPart::LeftArm));
    f.Update(1, 0.0f);
    CheckArm(f, 20.0);
}

TEST_CASE("animator layers: additive uses the first frame")
{
    const AssetRef turn{TestGuid(5901), 0};
    for (const float speed : {1.0f, -1.0f})
    {
        CAPTURE(speed);
        ControllerFixture f(MakeLayeredController(U(20), {MakeLayer({{.name = "Turn", .motion = turn, .speed = speed}},
                                                                    1.0f, AnimatorLayerBlending::Additive)}));
        AddAngles(f);
        AnimationClip clip = MakeConstantClip({{ARM, AroundX(10.0)}});
        clip.tracks[0].rotation_keys[1].value = AroundX(60.0);
        f.controllers.AddClip(turn, std::move(clip));
        Control(f).Play("Turn", 0.5f, 1);
        f.Update(1);
        CheckArm(f, 45.0);
    }
}

TEST_CASE("animator layers: additive ignores clips without the bone")
{
    const auto make = [](AnimatorStateDesc second) {
        AnimatorControllerDesc desc =
            MakeLayeredController(U(20), {MakeLayer({{.name = "Up",
                                                      .motion = Step(50),
                                                      .speed = 0.0f,
                                                      .transitions = {MakeBoolTransition(1, GO, true, 1.0f)}},
                                                     std::move(second)},
                                                    1.0f, AnimatorLayerBlending::Additive)});
        desc.parameters = BoolParameters();
        return desc;
    };
    SUBCASE("a transition to a clip without the bone")
    {
        ControllerFixture f(make({.name = "Other", .motion = OTHER_BONE_REF}));
        AddAngles(f);
        Control(f).Play("Up", 0.5f, 1);
        f.Update(1);
        f.SetBool(GO, true);
        f.Update(1, 0.0f);
        CheckArmSteps(f, {70.0, 70.0, 70.0, 20.0});
    }
    SUBCASE("a transition to an empty state")
    {
        ControllerFixture f(make({.name = "Empty"}));
        AddAngles(f);
        Control(f).Play("Up", 0.5f, 1);
        f.Update(1);
        f.SetBool(GO, true);
        f.Update(1, 0.0f);
        f.Update(2, 0.25f);
        CheckArm(f, 46.249);
    }
    SUBCASE("a blend tree")
    {
        AnimatorControllerDesc desc = MakeLayeredController(
            U(20),
            {MakeLayer({{.name = "Tree", .blend_tree = 0, .speed = 0.0f}}, 1.0f, AnimatorLayerBlending::Additive)});
        desc.parameters = {{.name = "Speed", .default_float = 0.5f}};
        desc.blend_trees = {
            {.parameter_x = 0,
             .children = {{.motion = Step(50), .threshold = 0.0f}, {.motion = OTHER_BONE_REF, .threshold = 1.0f}}}};
        ControllerFixture f(std::move(desc));
        AddAngles(f);
        Control(f).Play("Tree", 0.5f, 1);
        f.Update(1);
        CheckArm(f, 70.0);
    }
}

TEST_CASE("animator layers: layers run their own states")
{
    auto layer = MakeLayer({{.name = "P", .motion = U(40)}, {.name = "Q", .motion = U(80)}, {.name = "R"}}, 0.0f);
    layer.entry_transitions = {{.destination = 1}};
    layer.any_state_transitions = {MakeBoolTransition(2, GO, true, 0.5f)};
    AnimatorControllerDesc desc = MakeLayeredController(U(20), {layer, MakeLayer({{.name = "S", .motion = U(0)}})});
    desc.parameters = BoolParameters();
    desc.states[0].transitions = {MakeBoolTransition(0, CUT, true, 0.5f)};
    ControllerFixture f(std::move(desc));
    AddAngles(f);

    f.Update(1, 0.1f);
    CHECK(f.Output().current.state == 0);
    CHECK(Upper(f).machine.GetOutput().current.state == 1);
    CHECK(Upper(f, 1).machine.GetOutput().current.state == 0);

    f.SetBool(GO, true);
    f.Update(1, 0.1f);
    CHECK_FALSE(f.Output().next.has_value());
    REQUIRE(Upper(f).machine.GetOutput().next.has_value());
    CHECK(Upper(f).machine.GetOutput().next->state == 2);
    CHECK_FALSE(Upper(f, 1).machine.GetOutput().next.has_value());

    f.SetBool(GO, false);
    f.SetBool(CUT, true);
    f.Update(1, 0.1f);
    CHECK(f.Output().next.has_value());
    CHECK_FALSE(Upper(f, 1).machine.GetOutput().next.has_value());
}

TEST_CASE("animator layers: blend trees use the parameters of the same update")
{
    const AssetRef slow{TestGuid(5902), 0};
    AnimatorControllerDesc desc = MakeLayeredController(U(20), {MakeLayer({{.name = "Tree", .blend_tree = 0}})});
    desc.parameters = {{.name = "Speed"}};
    desc.blend_trees = {
        {.parameter_x = 0, .children = {{.motion = U(40), .threshold = 0.0f}, {.motion = slow, .threshold = 1.0f}}}};
    ControllerFixture f(std::move(desc));
    AddAngles(f);
    AnimationClip clip = MakeConstantClip({{ARM, AroundX(80.0)}});
    clip.tracks[0].rotation_keys[1].time = 2.0f;
    f.controllers.AddClip(slow, std::move(clip));

    f.Update(1, 0.0f);
    CheckArm(f, 40.0);
    REQUIRE(Control(f).GetCurrentState(1).has_value());
    CHECK(Control(f).GetCurrentState(1)->progress == 0.0);

    Control(f).SetFloat("Speed", 1.0f);
    f.Update(1, 0.5f);
    CheckArm(f, 80.0);
    CHECK(std::abs(Control(f).GetCurrentState(1)->progress - 0.25) <= 1e-5);
}

TEST_CASE("animator layers: a trigger is shared for one update")
{
    bool base_uses = false;
    bool upper_uses = false;
    bool needs_bool = false;
    SUBCASE("both layers use it")
    {
        base_uses = true;
        upper_uses = true;
    }
    SUBCASE("only the upper layer uses it")
    {
        upper_uses = true;
    }
    SUBCASE("the upper layer cannot use it later")
    {
        base_uses = true;
        upper_uses = true;
        needs_bool = true;
    }
    SUBCASE("no layer uses it")
    {
    }
    AnimatorTransitionDesc by_trigger = MakeBoolTransition(1, GO, true, 1.0f);
    AnimatorTransitionDesc by_both = by_trigger;
    if (needs_bool)
    {
        by_both.conditions.push_back({.parameter = CUT, .mode = SDEngine::Asset::AnimatorConditionMode::If});
    }
    const auto states = [](bool uses, const AnimatorTransitionDesc& transition) {
        std::vector<AnimatorStateDesc> result = {{.name = "A", .motion = U(0)}, {.name = "B", .motion = U(80)}};
        if (uses)
        {
            result[0].transitions = {transition};
        }
        return result;
    };
    AnimatorControllerDesc desc;
    desc.parameters = {{.name = "Hit", .type = AnimatorParameterType::Trigger},
                       {.name = "Ready", .type = AnimatorParameterType::Bool}};
    desc.states = states(base_uses, by_trigger);
    desc.default_state = 0;
    desc.upper_layers = {MakeLayer(states(upper_uses, by_both), 0.0f)};
    ControllerFixture f(std::move(desc));
    AddAngles(f);
    f.Update(1);

    Control(f).SetTrigger("Hit");
    f.Update(1);
    CHECK(f.Output().next.has_value() == base_uses);
    CHECK(Upper(f).machine.GetOutput().next.has_value() == (upper_uses && !needs_bool));
    CHECK(f.GetBool(0) == (!base_uses && !upper_uses));

    f.SetBool(CUT, true);
    f.Update(1);
    CHECK(Upper(f).machine.GetOutput().next.has_value() == (upper_uses && !needs_bool));
}

TEST_CASE("animator layers: layers do not need a base state")
{
    AnimatorControllerDesc desc;
    desc.upper_layers = {MakeLayer({{.name = "Up", .motion = U(80)}})};
    ControllerFixture f(std::move(desc));
    AddAngles(f);
    const AnimationLog log;
    f.Update(1);
    CheckArm(f, 80.0);
    CHECK_FALSE(Control(f).GetCurrentState().has_value());
    CHECK(Control(f).GetCurrentState(1).has_value());
    CHECK(log.warnings.empty());
}

TEST_CASE("animator layers: updating does not allocate")
{
    AnimatorTransitionDesc go = MakeBoolTransition(1, GO, true, 0.3f);
    go.interruption_source = SDEngine::Asset::TransitionInterruptionSource::CurrentState;
    AnimatorTransitionDesc hit = MakeBoolTransition(2, 2, true, 0.3f);
    auto first = MakeLayer({{.name = "Walk", .motion = WALK_REF, .transitions = {hit, go}},
                            {.name = "Empty", .transitions = {MakeBoolTransition(0, GO, false, 0.2f)}},
                            {.name = "Arm", .motion = U(80), .transitions = {MakeBoolTransition(0, GO, false, 0.2f)}}},
                           0.5f);
    auto second = MakeLayer({{.name = "Tree", .blend_tree = 0}}, 1.0f, AnimatorLayerBlending::Additive);
    second.mask = MASK_REF;
    AnimatorControllerDesc desc = MakeLayeredController(IDLE_REF, {first, second});
    desc.parameters = BoolParameters();
    desc.parameters.push_back({.name = "Hit", .type = AnimatorParameterType::Trigger});
    desc.parameters.push_back({.name = "Speed"});
    desc.blend_trees = {
        {.parameter_x = 3,
         .children = {{.motion = WALK_REF, .threshold = 0.0f}, {.motion = Step(50), .threshold = 1.0f}}}};
    desc.base_mask = MASK_REF;
    ControllerFixture f(std::move(desc));
    AddAngles(f);
    f.controllers.AddMask(MASK_REF, MaskWithout(AvatarMaskPart::Head));
    uint32_t transitions = 0;
    uint32_t interruptions = 0;
    const auto step = [&](int32_t frame) {
        Control(f).SetBool("Go", frame % 40 < 20);
        Control(f).SetFloat("Speed", static_cast<float>(frame % 11) * 0.1f);
        Control(f).SetLayerWeight(1, static_cast<float>(frame % 7) * 0.2f);
        if (frame % 80 == 6)
        {
            Control(f).SetTrigger("Hit");
        }
        f.Update(1);
        const AnimatorStateMachineOutput& output = Upper(f).machine.GetOutput();
        transitions += output.next ? 1 : 0;
        interruptions += output.should_hold_pose ? 1 : 0;
    };
    for (int32_t frame = 0; frame < 80; ++frame)
    {
        step(frame);
    }
    transitions = 0;
    interruptions = 0;
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    for (int32_t frame = 0; frame < 300; ++frame)
    {
        step(frame);
    }
    CHECK(SDEngine::Tests::GetThreadAllocationCount() == before);
    CHECK(transitions > 0);
    CHECK(interruptions > 0);
}
