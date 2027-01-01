#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "Scene/Animation/AnimatorControl.h"
#include "Scene/AnimatorLayerTestHelpers.h"

namespace
{
    using namespace SDEngine::Tests::AnimatorTesting;
    using SDEngine::Asset::AnimatorControllerDesc;
    using SDEngine::Tests::TestGuid;

    AnimatorControl Control(ControllerFixture& f)
    {
        return AnimatorControl(f.scene, f.root);
    }

    void CheckState(const std::optional<AnimatorStateInfo>& state, const char* name)
    {
        CAPTURE(name);
        REQUIRE(state.has_value());
        CHECK(state->name == AnimatorId(name));
    }
}

TEST_CASE("animator layer control: weights")
{
    ControllerFixture f(
        MakeLayeredController(U(20), {MakeLayer({{.name = "Up", .motion = U(80)}}, 0.25f), MakeLayer({}, 0.3f)}));
    AddAngles(f);
    f.Update(1);
    {
        const AnimationLog log;
        Control(f).SetLayerWeight(0, 0.5f);
        CHECK(Control(f).GetLayerWeight(0) == 1.0f);
        CHECK(Control(f).GetLayerWeight(1) == 0.25f);
        Control(f).SetLayerWeight(1, 0.75f);
        CHECK(Control(f).GetLayerWeight(1) == 0.75f);
        CHECK(Control(f).GetLayerWeight(2) == 0.3f);
        CHECK(log.warnings.empty());
    }
    for (const auto& [layer, text] : std::array<std::pair<int32_t, std::string>, 2>{
             {{-1, "AnimatorControl: layer -1 does not exist"}, {9, "AnimatorControl: layer 9 does not exist"}}})
    {
        const AnimationLog log;
        Control(f).SetLayerWeight(layer, 0.5f);
        CHECK(Control(f).GetLayerWeight(layer) == 0.0f);
        CHECK(log.warnings == std::vector<std::string>{text, text});
    }

    // Animator だけを無効にしても、重みは残る。
    f.root.Get<Animator>().enabled = false;
    f.Update(1);
    f.root.Get<Animator>().enabled = true;
    f.Update(1);
    CHECK(Control(f).GetLayerWeight(1) == 0.75f);

    f.root.Get<EntityInfo>().is_active = false;
    f.Update(1);
    Control(f).SetLayerWeight(1, 0.9f);
    CHECK(Control(f).GetLayerWeight(1) == 0.0f);
    f.root.Get<EntityInfo>().is_active = true;
    f.Update(1);
    CHECK(Control(f).GetLayerWeight(1) == 0.25f);
}

TEST_CASE("animator layer control: weights are restored without a controller")
{
    const SDEngine::AssetRef other{TestGuid(5910), 9100000};
    ControllerFixture f(MakeLayeredController(U(20), {MakeLayer({{.name = "Up", .motion = U(80)}}, 0.5f)}));
    AddAngles(f);
    SUBCASE("a controller that cannot be read")
    {
    }
    SUBCASE("a controller without a state and a layer")
    {
        f.controllers.Replace(other, AnimatorControllerDesc{});
    }
    f.Update(1);
    Control(f).SetLayerWeight(1, 0.8f);
    f.root.Get<Animator>().controller = other;
    f.Update(1);
    f.root.Get<EntityInfo>().is_active = false;
    f.Update(1);
    CHECK(Upper(f).weight == 0.5f);

    f.root.Get<Animator>().controller = CONTROLLER_REF;
    f.root.Get<EntityInfo>().is_active = true;
    f.Update(1);
    CHECK(Control(f).GetLayerWeight(1) == 0.5f);
}

TEST_CASE("animator layer control: state queries use the layer")
{
    AnimatorControllerDesc desc = MakeLayeredController(
        U(20),
        {MakeLayer({{.name = "P", .motion = U(0)}, {.name = "Q", .motion = U(40)}, {.name = "R", .motion = U(80)}})});
    desc.states[0].name = "A";
    ControllerFixture f(std::move(desc));
    AddAngles(f);
    Control(f).Play("R", std::nullopt, 1);
    f.Update(1);
    Control(f).CrossFade("Q", 0.5f, 1);
    f.Update(1, 0.1f);

    CheckState(Control(f).GetCurrentState(1), "R");
    CheckState(Control(f).GetNextState(1), "Q");
    CHECK(Control(f).IsInTransition(1));
    CheckState(Control(f).GetCurrentState(), "A");
    CHECK_FALSE(Control(f).GetNextState().has_value());
    CHECK_FALSE(Control(f).IsInTransition());

    for (const auto& [layer, text] : std::array<std::pair<int32_t, std::string>, 2>{
             {{9, "AnimatorControl: layer 9 does not exist"}, {-1, "AnimatorControl: layer -1 does not exist"}}})
    {
        const AnimationLog log;
        CHECK_FALSE(Control(f).GetCurrentState(layer).has_value());
        CHECK_FALSE(Control(f).GetNextState(layer).has_value());
        CHECK_FALSE(Control(f).IsInTransition(layer));
        CHECK(log.warnings == std::vector<std::string>{text, text, text});
    }
}

TEST_CASE("animator layer control: play finds the layer")
{
    const auto make = [] {
        AnimatorControllerDesc desc = MakeLayeredController(U(20), {MakeLayer({{.name = "S", .motion = U(0)},
                                                                               {.name = "R", .motion = U(40)},
                                                                               {.name = "V", .motion = U(80)}})});
        desc.states.push_back({.name = "R", .motion = U(40)});
        desc.states.push_back({.name = "Q", .motion = U(80)});
        return desc;
    };
    const auto target = [](const AnimatorStateMachineOutput& output) {
        return output.next ? output.next->state : output.current.state;
    };
    using Start = void (*)(AnimatorControl, const char*, int32_t);
    const std::array<Start, 3> starts = {
        [](AnimatorControl control, const char* name, int32_t layer) { control.Play(name, std::nullopt, layer); },
        [](AnimatorControl control, const char* name, int32_t layer) { control.CrossFade(name, 0.5f, layer); },
        [](AnimatorControl control, const char* name, int32_t layer) {
            control.CrossFadeInFixedTime(AnimatorId(name), 0.5f, layer);
        },
    };
    for (size_t i = 0; i < starts.size(); ++i)
    {
        CAPTURE(i);
        ControllerFixture f(make());
        AddAngles(f);
        f.Update(1);
        starts[i](Control(f), "V", AnimatorControl::ANY_LAYER);
        starts[i](Control(f), "R", AnimatorControl::ANY_LAYER);
        f.Update(1);
        CHECK(target(f.Output()) == 1);
        CHECK(target(Upper(f).machine.GetOutput()) == 2);

        ControllerFixture g(make());
        AddAngles(g);
        g.Update(1);
        starts[i](Control(g), "R", 1);
        g.Update(1);
        CHECK(target(g.Output()) == 0);
        CHECK(target(Upper(g).machine.GetOutput()) == 1);

        // レイヤーを渡したら、ほかのレイヤーは探さない。無い番号も、何もしない。
        const AnimationLog log;
        starts[i](Control(g), "Q", 1);
        starts[i](Control(g), "Q", 2);
        g.Update(1);
        CHECK(target(g.Output()) == 0);
        REQUIRE(log.warnings.size() == 2);
        CHECK(log.warnings[1] == "AnimatorControl: layer 2 does not exist");
    }

    ControllerFixture both(make());
    AddAngles(both);
    both.Update(1);
    Control(both).Play("Q");
    Control(both).Play("V");
    both.Update(1);
    CHECK(both.Output().current.state == 2);
    CHECK(Upper(both).machine.GetOutput().current.state == 2);
}
