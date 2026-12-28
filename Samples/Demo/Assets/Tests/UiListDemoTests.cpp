#include <optional>
#include <string_view>

#include "DemoTestHelpers.h"
#include "Scene/EntityInfo.h"
#include "Scene/ScriptTest.h"
#include "Scene/UI/UiLayoutResult.h"

using SDEngine::Scene::Entity;
using SDEngine::Scene::EntityInfo;
using SDEngine::Scene::UiLayoutResult;

namespace
{
    std::optional<Entity> FindByName(SDEngine::Scene::Scene& scene, std::string_view name)
    {
        std::optional<Entity> found;
        scene.ForEach<EntityInfo>([&](Entity entity) {
            if (!found.has_value() && entity.Read<EntityInfo>().name == name)
            {
                found = entity;
            }
        });
        return found;
    }

    // 四角の下の辺の、Canvas の Y（下が 0）。回転と拡大の無い要素だけに使う。
    float GetBottom(const Entity& entity)
    {
        const UiLayoutResult& layout = entity.Read<UiLayoutResult>();
        return layout.world._42 + layout.rect.min.y;
    }
}

// 画面は 1920 x 1080 で、Canvas Scaler の倍率は 1。枠（Viewport）は、Canvas の Y 250〜850。
SDENGINE_PLAY_TEST(UiListScrollsToTheLastItem, "Assets/Scenes/demo_ui_list.scene")
{
    SDEngine::Scene::Scene& scene = ctx.GetScene();
    // 配置は 1 フレーム目の終わりに付くので、操作の前に 1 フレーム進める。
    ctx.Step(1);
    const std::optional<Entity> last = FindByName(scene, "Item 30");
    SDENGINE_CHECK(last.has_value() && last->Has<UiLayoutResult>());
    if (!last.has_value() || !last->Has<UiLayoutResult>())
    {
        return;
    }
    // 初めは、枠の下の端より下にある。
    SDENGINE_CHECK(GetBottom(*last) + last->Read<UiLayoutResult>().rect.size.y < 250.0f);

    // 枠の中を押して、上へ 500 引く。1 回で 480 より多く動くので、4 回で、動く量の 1510 を超える。
    // MoveMouse は移動量。画面の Y は下向き。
    ctx.MoveMouse(960, 780);
    for (int32_t count = 0; count < 4; ++count)
    {
        ctx.PressMouseButton(0);
        ctx.Step(1);
        ctx.MoveMouse(0, -20);
        ctx.Step(1);
        ctx.MoveMouse(0, -480);
        ctx.Step(1);
        ctx.ReleaseMouseButton(0);
        ctx.Step(1);
        ctx.MoveMouse(0, 500);
    }
    // 行き過ぎた分が戻り、慣性が止まるまで待つ。
    ctx.Step(180);

    // 枠の下の端 250 に、Padding の 10 を足した所に、最後の項目（高さ 60）の下の辺が来る。
    const float bottom = GetBottom(*last);
    SDENGINE_CHECK_NEAR(bottom, 260.0f, 1.0f);
    SDENGINE_CHECK_NEAR(bottom + last->Read<UiLayoutResult>().rect.size.y, 320.0f, 1.0f);
}
