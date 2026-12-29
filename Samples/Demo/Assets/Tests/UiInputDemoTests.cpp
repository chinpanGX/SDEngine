#include <optional>
#include <string_view>

#include "../Scripts/UiInputDemo.h"
#include "DemoTestHelpers.h"
#include "Scene/ScriptTest.h"
#include "Scene/UI/InputField.h"
#include "Scene/UI/InputFieldState.h"
#include "Scene/UI/RectTransform.h"
#include "Scene/UI/Text.h"

using SDEngine::Scene::Entity;
using SDEngine::Scene::InputField;
using SDEngine::Scene::KeyCode;
using SDEngine::Scene::RectTransform;
using SDEngine::Scene::Text;
using SDEngine::Scene::UiInputDemo;

namespace
{
    // 今のマウスの位置で、左を押して離す。
    void Click(SDEngine::Testing::PlayContext& ctx)
    {
        ctx.PressMouseButton(0);
        ctx.Step(1);
        ctx.ReleaseMouseButton(0);
        ctx.Step(1);
    }
}

// 画面は 1920 x 1080 で、Canvas Scaler の倍率は 1。欄の中心は、左上が原点の px で (960, 480)。
SDENGINE_PLAY_TEST(NameIsShownInTheGreeting, "Assets/Scenes/demo_ui_input.scene")
{
    SDEngine::Scene::Scene& scene = ctx.GetScene();
    const auto demo = FindFirst<UiInputDemo>(scene);
    SDENGINE_CHECK(demo.has_value());
    if (!demo.has_value())
    {
        return;
    }
    const std::optional<Entity> field = scene.FindEntity(demo->Read<UiInputDemo>().input_field.guid);
    const std::optional<Entity> greeting = scene.FindEntity(demo->Read<UiInputDemo>().greeting_text.guid);
    const bool is_ready = field.has_value() && field->Has<InputField>() && greeting.has_value() &&
                          greeting->Has<Text>() && greeting->Has<RectTransform>();
    SDENGINE_CHECK(is_ready);
    if (!is_ready)
    {
        return;
    }
    const auto name = [&field] { return std::string_view(field->Read<InputField>().text); };
    const auto message = [&greeting] { return std::string_view(greeting->Read<Text>().text); };
    constexpr std::string_view INITIAL = "名前を入力してください";
    constexpr std::string_view GREETED = "こんにちは、田中さん";

    // 配置は 1 フレーム目の終わりに付くので、操作の前に 1 フレーム進める。
    ctx.Step(1);
    SDENGINE_CHECK_EQ(message(), INITIAL);
    const RectTransform& rect = greeting->Read<RectTransform>();
    SDENGINE_CHECK_NEAR(rect.anchored_position.x, 960.0f, 1e-3f);
    SDENGINE_CHECK_NEAR(rect.anchored_position.y, 480.0f, 1e-3f);
    SDENGINE_CHECK_NEAR(rect.size_delta.x, 600.0f, 1e-3f);
    SDENGINE_CHECK_NEAR(rect.size_delta.y, 60.0f, 1e-3f);
    SDENGINE_CHECK_NEAR(greeting->Read<Text>().font_size, 32.0f, 1e-3f);

    ctx.MoveMouse(960, 480);
    Click(ctx);
    SDENGINE_CHECK(IsEditing(*field));

    // 空のまま確定しても、あいさつは変わらない。
    ctx.PressKey(KeyCode::Return);
    ctx.Step(1);
    SDENGINE_CHECK(!IsEditing(*field));
    SDENGINE_CHECK_EQ(message(), INITIAL);
    ctx.ReleaseKey(KeyCode::Return);
    ctx.Step(1);
    SDENGINE_CHECK_EQ(message(), INITIAL);

    Click(ctx);
    SDENGINE_CHECK(IsEditing(*field));

    // 変換中の文字と、確定の前の文字は、あいさつに出ない。
    ctx.SetComposition("たなか");
    ctx.Step(1);
    SDENGINE_CHECK_EQ(name(), std::string_view(""));
    SDENGINE_CHECK_EQ(message(), INITIAL);
    ctx.TypeText("田中");
    ctx.SetComposition("");
    ctx.Step(1);
    SDENGINE_CHECK_EQ(name(), std::string_view("田中"));
    SDENGINE_CHECK_EQ(message(), INITIAL);

    ctx.PressKey(KeyCode::Return);
    ctx.Step(1);
    SDENGINE_CHECK_EQ(message(), GREETED);
    SDENGINE_CHECK(!IsEditing(*field));
    ctx.ReleaseKey(KeyCode::Return);
    ctx.Step(1);
    SDENGINE_CHECK_EQ(message(), GREETED);
}
