#include <optional>

#include "../Scripts/ClipKeyInput.h"
#include "DemoTestHelpers.h"
#include "Scene/Animator.h"
#include "Scene/KeyCode.h"
#include "Scene/ScriptTest.h"

using SDEngine::Scene::Animator;
using SDEngine::Scene::ClipKeyInput;
using SDEngine::Scene::Entity;
using SDEngine::Scene::KeyCode;

SDENGINE_PLAY_TEST(ClipKeyInputSwitchesOnlyMarkedAnimator, "Assets/Tests/Scenes/ClipKeyInputTest.scene")
{
    const auto marked = FindFirst<ClipKeyInput>(ctx.GetScene());
    std::optional<Entity> other;
    ctx.GetScene().ForEach<Animator>([&other](Entity entity) {
        if (!entity.Has<ClipKeyInput>())
        {
            other = entity;
        }
    });
    SDENGINE_CHECK(marked.has_value() && other.has_value());
    if (!marked.has_value() || !other.has_value())
    {
        return;
    }
    ctx.PressKey(KeyCode::Alpha2);
    ctx.Step(1);
    SDENGINE_CHECK_EQ(marked->Read<Animator>().current_clip, 1);
    SDENGINE_CHECK_EQ(other->Read<Animator>().current_clip, 0);
    ctx.ReleaseKey(KeyCode::Alpha2);
    ctx.Step(1);
    SDENGINE_CHECK_EQ(marked->Read<Animator>().current_clip, 1);
    SDENGINE_CHECK_EQ(other->Read<Animator>().current_clip, 0);
    ctx.PressKey(KeyCode::Alpha1);
    ctx.Step(1);
    SDENGINE_CHECK_EQ(marked->Read<Animator>().current_clip, 0);
    SDENGINE_CHECK_EQ(other->Read<Animator>().current_clip, 0);
}
