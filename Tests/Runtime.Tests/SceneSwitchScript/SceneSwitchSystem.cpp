#include <string_view>

#include "Core/FrameTiming.h"
#include "Scene/EntityInfo.h"
#include "Scene/Scene.h"
#include "Scene/SceneManager.h"
#include "Scene/System.h"
#include "Scene/SystemRegistry.h"

namespace SceneSwitchScript
{
    // ScriptFixture.dll の FixtureSystem は、テストの exe にだけあるシステムを順番に指定している。そのため、
    // 本物の Runtime.exe では読めない。エンジンのシステムだけを指定する DLL を、別に持つ。
    struct SceneSwitchSystem final : SDEngine::Scene::ISystem
    {
        // 名前が FixtureLoadScene:<シーン> のエンティティがあれば、そのシーンへ切り替える。
        void Update(SDEngine::Scene::SystemContext& context) override
        {
            constexpr std::string_view PREFIX = "FixtureLoadScene:";
            if (context.scene_manager == nullptr)
            {
                return;
            }
            context.scene.ForEach<SDEngine::Scene::EntityInfo>([&context, PREFIX](SDEngine::Scene::Entity entity) {
                const std::string_view name = entity.Read<SDEngine::Scene::EntityInfo>().name;
                if (name.starts_with(PREFIX))
                {
                    context.scene_manager->LoadScene(name.substr(PREFIX.size()));
                }
            });
        }
    };

    SDENGINE_SYSTEM(SceneSwitchSystem, SDEngine::FrameTiming::Simulation, .after = {"TransformSystem"})
}
