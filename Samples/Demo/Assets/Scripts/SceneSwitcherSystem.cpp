#include "SceneSwitcherSystem.h"

#include <format>

#include "Core/Log.h"
#include "Scene/Entity.h"
#include "Scene/Input.h"
#include "Scene/KeyCode.h"
#include "Scene/Scene.h"
#include "Scene/SceneManager.h"
#include "Scene/SystemRegistry.h"
#include "SceneSwitcher.h"

namespace SDEngine::Scene
{
    SDENGINE_SYSTEM(SceneSwitcherSystem, FrameTiming::Simulation)

    void SceneSwitcherSystem::Update(SystemContext& context)
    {
        if (context.scene_manager == nullptr)
        {
            return;
        }
        const bool pressed = Input(context.play_input).GetKeyDown(KeyCode::Space);
        bool requested = false;
        context.scene.ForEach<SceneSwitcher>([&](Entity entity) {
            if (requested || entity.Read<SceneSwitcher>().next_scene.empty())
            {
                return;
            }
            bool expired = false;
            if (entity.Read<SceneSwitcher>().wait_seconds > 0.0f)
            {
                SceneSwitcher& timed = entity.Get<SceneSwitcher>();
                timed.elapsed_seconds += context.time.delta_seconds;
                expired = timed.elapsed_seconds >= timed.wait_seconds;
            }
            if (!pressed && !expired)
            {
                return;
            }
            // 頼みが断られても（一覧に無い名前など）、次のフレームですぐ頼み直さないように、待ち時間を数え直す。
            entity.Get<SceneSwitcher>().elapsed_seconds = 0.0f;
            const SceneSwitcher& switcher = entity.Read<SceneSwitcher>();
            LogInfo(std::format("SceneSwitcher: {} -> {}", context.scene_manager->GetActiveScene().name,
                                switcher.next_scene));
            context.scene_manager->LoadScene(switcher.next_scene);
            requested = true;
        });
    }
}
