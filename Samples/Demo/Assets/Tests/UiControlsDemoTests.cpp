#include <array>
#include <optional>
#include <string_view>

#include "../Scripts/UiControlsDemo.h"
#include "DemoTestHelpers.h"
#include "Scene/ScriptTest.h"
#include "Scene/UI/RectTransform.h"
#include "Scene/UI/Text.h"

using SDEngine::Scene::Entity;
using SDEngine::Scene::RectTransform;
using SDEngine::Scene::Text;
using SDEngine::Scene::UiControlsDemo;

namespace
{
    // Button、Toggle、Slider の順の、3 つの Text の文字が expected と同じか。
    void CheckTexts(const std::array<std::optional<Entity>, 3>& texts, const std::array<std::string_view, 3>& expected)
    {
        for (size_t index = 0; index < texts.size(); ++index)
        {
            SDENGINE_CHECK_EQ(std::string_view(texts[index]->Read<Text>().text), expected[index]);
        }
    }

    // 画面の (x, y) px（左上が原点）へ動かして、左を押して離す。MoveMouse は移動量なので、前の位置との差を渡す。
    void ClickAt(SDEngine::Testing::PlayContext& ctx, int32_t x, int32_t y, int32_t& mouse_x, int32_t& mouse_y)
    {
        ctx.MoveMouse(x - mouse_x, y - mouse_y);
        mouse_x = x;
        mouse_y = y;
        ctx.PressMouseButton(0);
        ctx.Step(1);
        ctx.ReleaseMouseButton(0);
        ctx.Step(1);
    }
}

// 画面は 1920 x 1080 で、Canvas Scaler の倍率は 1。部品の位置は、見本のシーンの配置から決まる。
SDENGINE_PLAY_TEST(UiControlsChangeTheTexts, "Assets/Scenes/demo_ui_controls.scene")
{
    SDEngine::Scene::Scene& scene = ctx.GetScene();
    const auto demo = FindFirst<UiControlsDemo>(scene);
    SDENGINE_CHECK(demo.has_value());
    if (!demo.has_value())
    {
        return;
    }
    const UiControlsDemo& references = demo->Read<UiControlsDemo>();
    const std::array<std::optional<Entity>, 3> texts = {scene.FindEntity(references.button_text.guid),
                                                        scene.FindEntity(references.toggle_text.guid),
                                                        scene.FindEntity(references.slider_text.guid)};
    for (const std::optional<Entity>& text : texts)
    {
        SDENGINE_CHECK(text.has_value() && text->Has<Text>() && text->Has<RectTransform>());
        if (!text.has_value() || !text->Has<Text>() || !text->Has<RectTransform>())
        {
            return;
        }
    }

    // 配置は 1 フレーム目の終わりに付くので、操作の前に 1 フレーム進める。
    ctx.Step(1);
    CheckTexts(texts, {"Button: 0", "Toggle: Off", "Slider: 0.00"});
    // Text は部品の右に並び、画面の中にある（部品は X 220〜380、Text は X 440〜840）。
    constexpr std::array<float, 3> TEXT_Y = {900.0f, 780.0f, 660.0f};
    for (size_t index = 0; index < texts.size(); ++index)
    {
        const RectTransform& rect = texts[index]->Read<RectTransform>();
        SDENGINE_CHECK_NEAR(rect.anchored_position.x, 640.0f, 1e-3f);
        SDENGINE_CHECK_NEAR(rect.anchored_position.y, TEXT_Y[index], 1e-3f);
        SDENGINE_CHECK_NEAR(rect.size_delta.x, 400.0f, 1e-3f);
        SDENGINE_CHECK_NEAR(rect.size_delta.y, 60.0f, 1e-3f);
        SDENGINE_CHECK_NEAR(texts[index]->Read<Text>().font_size, 32.0f, 1e-3f);
    }

    int32_t mouse_x = 0;
    int32_t mouse_y = 0;
    ClickAt(ctx, 300, 180, mouse_x, mouse_y);
    CheckTexts(texts, {"Button: 1", "Toggle: Off", "Slider: 0.00"});

    ClickAt(ctx, 230, 300, mouse_x, mouse_y);
    CheckTexts(texts, {"Button: 1", "Toggle: On", "Slider: 0.00"});

    // つまみの動く幅は X 230〜370。(335 - 230) / 140 = 0.75。
    ClickAt(ctx, 335, 420, mouse_x, mouse_y);
    CheckTexts(texts, {"Button: 1", "Toggle: On", "Slider: 0.75"});

    // 部品の無い所を押しても、どれも変わらない。
    ClickAt(ctx, 900, 900, mouse_x, mouse_y);
    CheckTexts(texts, {"Button: 1", "Toggle: On", "Slider: 0.75"});
}
