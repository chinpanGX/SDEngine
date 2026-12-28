#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "../Scripts/SceneSwitcher.h"
#include "Core/FrameTiming.h"
#include "Scene/EntityInfo.h"
#include "Scene/KeyCode.h"
#include "Scene/Scene.h"
#include "Scene/SceneManager.h"
#include "Scene/ScriptTest.h"
#include "Scene/System.h"
#include "Scene/SystemRegistry.h"

using SDEngine::Scene::Entity;
using SDEngine::Scene::EntityInfo;
using SDEngine::Scene::KeyCode;
using SDEngine::Scene::SceneEvent;
using SDEngine::Scene::SceneEventType;
using SDEngine::Scene::SceneSwitcher;
using SDEngine::Testing::PlayContext;

namespace
{
    constexpr std::string_view TEST_SCENE = "Assets/Tests/Scenes/SceneSwitcherTest.scene";
    constexpr std::string_view STAGE1 = "Assets/Scenes/stage1.scene";

    // 切り替えると元のエンティティが消えるので、テストはシステムの外の控えを読む。
    int32_t g_loaded_count = 0;
    std::string g_active_path;

    struct SceneSwitchWatchSystem final : SDEngine::Scene::ISystem
    {
        void Update(SDEngine::Scene::SystemContext& context) override
        {
            for (const SceneEvent& event : context.scene_manager->GetSceneEvents())
            {
                g_loaded_count += event.type == SceneEventType::Loaded ? 1 : 0;
            }
            g_active_path = context.scene_manager->GetActiveScene().path;
        }
    };

    SDENGINE_SYSTEM(SceneSwitchWatchSystem, SDEngine::FrameTiming::Simulation)

    // First と Second の値を書き、控えを空に戻す。
    void SetUp(PlayContext& context, std::string_view first_next, std::string_view second_next, float wait_seconds)
    {
        g_loaded_count = 0;
        g_active_path.clear();
        int32_t found = 0;
        context.GetScene().ForEach<SceneSwitcher>([&](Entity entity) {
            const bool is_first = entity.Read<EntityInfo>().name == "First";
            entity.Get<SceneSwitcher>() = {.next_scene = std::string(is_first ? first_next : second_next),
                                           .wait_seconds = wait_seconds};
            ++found;
        });
        SDENGINE_CHECK_EQ(found, 2);
    }
}

SDENGINE_PLAY_TEST(SceneSwitcherWithZeroWaitDoesNotSwitchByTime, TEST_SCENE)
{
    SetUp(ctx, "stage1", "", 0.0f);
    ctx.Step(120);
    SDENGINE_CHECK_EQ(g_loaded_count, 0);
    SDENGINE_CHECK_EQ(g_active_path, TEST_SCENE);
}

SDENGINE_PLAY_TEST(SceneSwitcherSwitchesOnceOnSpace, TEST_SCENE)
{
    SetUp(ctx, "stage1", "", 0.0f);
    ctx.Step(1);
    SDENGINE_CHECK_EQ(g_loaded_count, 0);
    ctx.PressKey(KeyCode::Space);
    ctx.Step(10);
    SDENGINE_CHECK_EQ(g_loaded_count, 1);
    SDENGINE_CHECK_EQ(g_active_path, STAGE1);
}

SDENGINE_PLAY_TEST(SceneSwitcherCallsLoadSceneOnceForTwoEntities, TEST_SCENE)
{
    SetUp(ctx, "stage1", "stage1", 3.0f);
    ctx.PressKey(KeyCode::Space);
    ctx.Step(10);
    SDENGINE_CHECK_EQ(g_loaded_count, 1);
    SDENGINE_CHECK_EQ(g_active_path, STAGE1);
}

// エンティティを調べる順は決まっていないので、空の側を入れ替えた 2 つで確かめる。
SDENGINE_PLAY_TEST(SceneSwitcherSkipsEmptyNextSceneOnFirst, TEST_SCENE)
{
    SetUp(ctx, "", "stage1", 3.0f);
    ctx.PressKey(KeyCode::Space);
    ctx.Step(10);
    SDENGINE_CHECK_EQ(g_loaded_count, 1);
    SDENGINE_CHECK_EQ(g_active_path, STAGE1);
}

SDENGINE_PLAY_TEST(SceneSwitcherSkipsEmptyNextSceneOnSecond, TEST_SCENE)
{
    SetUp(ctx, "stage1", "", 3.0f);
    ctx.PressKey(KeyCode::Space);
    ctx.Step(10);
    SDENGINE_CHECK_EQ(g_loaded_count, 1);
    SDENGINE_CHECK_EQ(g_active_path, STAGE1);
}

// 一覧に無い名前は断られる。待ち時間を 0 から数え直さないと、断られたあとの毎フレームで頼み直す。
SDENGINE_PLAY_TEST(SceneSwitcherRestartsWaitAfterRequest, TEST_SCENE)
{
    SetUp(ctx, "no_such_scene", "", 0.5f);
    ctx.Step(60);
    SDENGINE_CHECK_EQ(g_loaded_count, 0);
    int32_t found = 0;
    ctx.GetScene().ForEach<SceneSwitcher>([&](Entity entity) {
        if (entity.Read<EntityInfo>().name == "First")
        {
            SDENGINE_CHECK(entity.Read<SceneSwitcher>().elapsed_seconds < 0.5f);
            ++found;
        }
    });
    SDENGINE_CHECK_EQ(found, 1);
}
