#include "../Scripts/WalkInput.h"
#include "DemoTestHelpers.h"
#include "Scene/Animation/AnimatorControl.h"
#include "Scene/KeyCode.h"
#include "Scene/ScriptTest.h"

using SDEngine::Scene::AnimatorControl;
using SDEngine::Scene::AnimatorId;
using SDEngine::Scene::KeyCode;
using SDEngine::Scene::WalkInput;

SDENGINE_PLAY_TEST(WalkInputStartsTheTransitionInTheSameFrame, "Assets/Tests/Scenes/WalkInputTest.scene")
{
    const auto walker = FindFirst<WalkInput>(ctx.GetScene());
    SDENGINE_CHECK(walker.has_value());
    if (!walker.has_value())
    {
        return;
    }
    AnimatorControl control(ctx.GetScene(), *walker);
    ctx.Step(1);
    SDENGINE_CHECK(!control.IsInTransition());
    ctx.PressKey(KeyCode::W);
    ctx.Step(1);
    const auto next = control.GetNextState();
    SDENGINE_CHECK(control.IsInTransition());
    SDENGINE_CHECK(next.has_value() && next->name == AnimatorId("Walk"));
    ctx.Step(20);
    const auto current = control.GetCurrentState();
    SDENGINE_CHECK(current.has_value() && current->name == AnimatorId("Walk"));
    SDENGINE_CHECK(!control.IsInTransition());
}
