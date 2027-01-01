#include <string_view>

#include "Core/FrameTiming.h"
#include "Core/Guid.h"
#include "Core/Math.h"
#include "Scene/EntityInfo.h"
#include "Scene/Scene.h"
#include "Scene/SceneManager.h"
#include "Scene/SceneMembership.h"
#include "Scene/System.h"
#include "Scene/SystemRegistry.h"

namespace SceneSwitchScript
{
    // ScriptFixture.dll の FixtureSystem は、テストの exe にだけあるシステムを順番に指定している。そのため、
    // 本物の Runtime.exe では読めない。エンジンのシステムだけを指定する DLL を、別に持つ。
    struct SceneSwitchSystem final : SDEngine::Scene::ISystem
    {
        // 名前が FixtureLoadScene:<シーン> のエンティティがあれば、そのシーンへ切り替える。
        // 名前が FixtureInstantiate:<Prefab の GUID> のエンティティがあれば、再生ごとに 1 回、その Prefab を根に作る。
        // 名前が FixtureKeep のエンティティは、切り替えで消さないものにする。
        void Update(SDEngine::Scene::SystemContext& context) override
        {
            constexpr std::string_view PREFIX = "FixtureLoadScene:";
            constexpr std::string_view INSTANTIATE_PREFIX = "FixtureInstantiate:";
            constexpr std::string_view INSTANTIATED_NAME = "FixtureInstantiated";
            constexpr std::string_view KEEP_NAME = "FixtureKeep";
            if (context.scene_manager == nullptr)
            {
                return;
            }
            context.scene.ForEach<SDEngine::Scene::EntityInfo>([&](SDEngine::Scene::Entity entity) {
                const std::string_view name = entity.Read<SDEngine::Scene::EntityInfo>().name;
                if (name.starts_with(PREFIX))
                {
                    context.scene_manager->LoadScene(name.substr(PREFIX.size()));
                }
                else if (name.starts_with(INSTANTIATE_PREFIX))
                {
                    if (const auto prefab = SDEngine::Guid::Parse(name.substr(INSTANTIATE_PREFIX.size())))
                    {
                        static_cast<void>(
                            context.scene.Instantiate(*prefab, SDEngine::Vector3{}, {}, SDEngine::Guid()));
                    }
                    // 名前を替えて、次のフレームに作り直さない。止めると、エディタが元の名前のシーンを送り直すので、
                    // 次の再生でまた 1 回作る。
                    entity.Get<SDEngine::Scene::EntityInfo>().name = INSTANTIATED_NAME;
                }
                else if (name == KEEP_NAME && !(entity.Has<SDEngine::Scene::SceneMembership>() &&
                                                entity.Read<SDEngine::Scene::SceneMembership>().load_index ==
                                                    SDEngine::Scene::PERSISTENT_LOAD_INDEX))
                {
                    // 印は、次のフレームの先頭で付く。付くまで頼み直しても、結果は同じ。
                    context.scene_manager->DontDestroyOnLoad(entity.GetGuid());
                }
            });
        }
    };

    SDENGINE_SYSTEM(SceneSwitchSystem, SDEngine::FrameTiming::Simulation, .after = {"TransformSystem"})
}
