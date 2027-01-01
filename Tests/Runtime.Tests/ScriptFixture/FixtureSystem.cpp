#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Core/FrameTiming.h"
#include "Core/Reflection/Reflect.h"
#include "Core/TaskVoid.h"
#include "Scene/Animation/AnimatorControl.h"
#include "Scene/Audio/AudioOutput.h"
#include "Scene/Audio/AudioScene.h"
#include "Scene/Audio/AudioSource.h"
#include "Scene/EntityInfo.h"
#include "Scene/JsonUtility.h"
#include "Scene/Particles/ParticleCollisionEvents.h"
#include "Scene/Particles/ParticleControl.h"
#include "Scene/Particles/ParticleSimulation.h"
#include "Scene/Particles/ParticleSystem.h"
#include "Scene/Physics/CharacterControl.h"
#include "Scene/Physics/PhysicsEvents.h"
#include "Scene/Physics/PhysicsQueries.h"
#include "Scene/Physics/RigidbodyControl.h"
#include "Scene/PlayerPrefs.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoadOperation.h"
#include "Scene/SceneManager.h"
#include "Scene/System.h"
#include "Scene/SystemRegistry.h"

namespace ScriptFixture
{
    struct FixtureSaveItem
    {
        std::string name;
        int32_t count = 0;
        [[nodiscard]] bool operator==(const FixtureSaveItem&) const = default;
    };
    SDENGINE_STRUCT(FixtureSaveItem, SDENGINE_FIELD(name), SDENGINE_FIELD(count))

    struct FixtureSave
    {
        double time = 0.0;
        FixtureSaveItem best;
        std::vector<FixtureSaveItem> items;
        [[nodiscard]] bool operator==(const FixtureSave&) const = default;
    };
    SDENGINE_STRUCT(FixtureSave, SDENGINE_FIELD(time), SDENGINE_FIELD(best), SDENGINE_FIELD(items))

    struct FixtureSystem final : SDEngine::Scene::ISystem
    {
        // 名前が FixtureLoadScene:<シーン> のエンティティがあれば、そのシーンへ切り替える。スクリプトの DLL から
        // シーンの切り替えを呼べることを、テストが確かめるため。
        // 名前が FixturePlayOneShot の Audio Source には、毎フレーム、その音を重ねて鳴らす。スクリプトの DLL から
        // 音の関数を呼べることを、テストが確かめるため。
        void Update(SDEngine::Scene::SystemContext& context) override
        {
            // スクリプトの DLL から Animator の関数を呼べることを、テストが確かめるため。
            context.scene.ForEach<SDEngine::Scene::EntityInfo>([&context](SDEngine::Scene::Entity entity) {
                if (entity.Read<SDEngine::Scene::EntityInfo>().name == "FixtureAnimator")
                {
                    SDEngine::Scene::AnimatorControl control(context.scene, entity);
                    control.SetBool("Go", true);
                    control.Play("Walk");
                }
                // スクリプトの DLL から Particle System の関数を呼べることを、テストが確かめるため。
                if (entity.Read<SDEngine::Scene::EntityInfo>().name == "FixtureParticles")
                {
                    SDEngine::Scene::ParticleControl(context.scene, entity).Emit(5);
                }
                // スクリプトの DLL から粒の一覧を読み書きし、今の大きさと色を求められることを、テストが確かめるため。
                if (entity.Read<SDEngine::Scene::EntityInfo>().name == "FixtureParticleList")
                {
                    SDEngine::Scene::ParticleControl control(context.scene, entity);
                    std::array<SDEngine::Scene::Particle, 8> particles;
                    const uint32_t count = control.GetParticles(particles);
                    const SDEngine::Scene::ParticleSystem& system = entity.Read<SDEngine::Scene::ParticleSystem>();
                    for (uint32_t i = 0; i < count; ++i)
                    {
                        const float size = SDEngine::Scene::GetParticleSize(system, particles[i]);
                        const SDEngine::Color color = SDEngine::Scene::GetParticleColor(system, particles[i]);
                        particles[i].position.x = 7.0f;
                        particles[i].start_size = size;
                        particles[i].start_color = color;
                    }
                    control.SetParticles(std::span(particles).first(count));
                }
                // スクリプトの DLL から粒の当たりの知らせを読めることを、テストが確かめるため。
                if (entity.Read<SDEngine::Scene::EntityInfo>().name == "FixtureParticleCollisions")
                {
                    const auto count =
                        std::ranges::count(SDEngine::Scene::GetParticleCollisionEvents(context.scene), entity.GetGuid(),
                                           &SDEngine::Scene::ParticleCollisionEvent::particle_system);
                    if (count > 0)
                    {
                        entity.Get<SDEngine::Scene::EntityInfo>().name =
                            "FixtureParticleCollisions:" + std::to_string(count);
                    }
                }
                // スクリプトの DLL から物理の体の関数を呼べることを、テストが確かめるため。
                if (entity.Read<SDEngine::Scene::EntityInfo>().name == "FixtureAddForce")
                {
                    SDEngine::Scene::RigidbodyControl(context.scene, entity)
                        .AddForce({5.0f, 0.0f, 0.0f}, SDEngine::Scene::ForceMode::VelocityChange);
                }
                // スクリプトの DLL から Character Controller の関数を呼べることを、テストが確かめるため。
                if (entity.Read<SDEngine::Scene::EntityInfo>().name == "FixtureCharacter")
                {
                    SDEngine::Scene::CharacterControl(context.scene, entity).Move({0.5f, 0.0f, 0.0f});
                }
                // スクリプトの DLL から物理の検索を呼べることを、テストが確かめるため。
                if (entity.Read<SDEngine::Scene::EntityInfo>().name == "FixtureRaycast" &&
                    SDEngine::Scene::Raycast(context.scene, {}, {1.0f, 0.0f, 0.0f}).has_value())
                {
                    entity.Get<SDEngine::Scene::EntityInfo>().name = "FixtureRaycast:Hit";
                }
                // スクリプトの DLL から物理の知らせを読めることを、テストが確かめるため。
                if (entity.Read<SDEngine::Scene::EntityInfo>().name == "FixtureContacts")
                {
                    const SDEngine::Guid guid = entity.GetGuid();
                    for (const SDEngine::Scene::TriggerEvent& event : SDEngine::Scene::GetTriggerEvents(context.scene))
                    {
                        if (event.type == SDEngine::Scene::PhysicsEventType::Enter &&
                            (event.entity_a == guid || event.entity_b == guid))
                        {
                            entity.Get<SDEngine::Scene::EntityInfo>().name = "FixtureContacts:Enter";
                        }
                    }
                    for (const SDEngine::Scene::CollisionEvent& event :
                         SDEngine::Scene::GetCollisionEvents(context.scene))
                    {
                        if (event.type == SDEngine::Scene::PhysicsEventType::Enter &&
                            (event.entity_a == guid || event.entity_b == guid))
                        {
                            entity.Get<SDEngine::Scene::EntityInfo>().name =
                                "FixtureContacts:Enter" + std::to_string(event.contacts.size());
                        }
                    }
                }
                // スクリプトの DLL から入れた値が、エンジンと同じ表に入ることを、テストが確かめるため。
                if (entity.Read<SDEngine::Scene::EntityInfo>().name == "FixturePlayerPrefs")
                {
                    SDEngine::Scene::PlayerPrefs::SetInt("Fixture", 7);
                }
                // スクリプトの DLL で登録した構造体を、JSON にして読み戻せることを、テストが確かめるため。
                if (entity.Read<SDEngine::Scene::EntityInfo>().name == "FixtureJson")
                {
                    const FixtureSave save{0.1, FixtureSaveItem{"a", 1}, {FixtureSaveItem{"b", 2}, FixtureSaveItem{}}};
                    const auto text = SDEngine::Scene::JsonUtility::ToJson(save);
                    if (text && SDEngine::Scene::JsonUtility::FromJson<FixtureSave>(*text) == save)
                    {
                        entity.Get<SDEngine::Scene::EntityInfo>().name = "FixtureJson:Ok";
                    }
                }
            });
            // 当てはまるものが無いシーンに、AudioScene を作らない。
            context.scene.ForEach<SDEngine::Scene::AudioSource>([&context](SDEngine::Scene::Entity entity) {
                if (entity.Has<SDEngine::Scene::EntityInfo>() &&
                    entity.Read<SDEngine::Scene::EntityInfo>().name == "FixturePlayOneShot")
                {
                    context.scene.GetOrCreateAudioScene().PlayOneShot(
                        entity, entity.Read<SDEngine::Scene::AudioSource>().audio_clip);
                }
                // スクリプトの DLL から Audio Mixer の関数を呼べることを、テストが確かめるため。
                if (context.audio_output != nullptr && entity.Has<SDEngine::Scene::EntityInfo>() &&
                    entity.Read<SDEngine::Scene::EntityInfo>().name == "FixtureMixer")
                {
                    context.audio_output->GetMixers().SetFloat(entity.Read<SDEngine::Scene::AudioSource>().output,
                                                               "BgmVolume", -20.0f);
                }
            });

            constexpr std::string_view PREFIX = "FixtureLoadScene:";
            if (context.scene_manager == nullptr)
            {
                return;
            }
            constexpr std::string_view ASYNC_PREFIX = "FixtureLoadSceneAsync:";
            constexpr std::string_view ADD_PREFIX = "FixtureAddScene:";
            context.scene.ForEach<SDEngine::Scene::EntityInfo>(
                [this, &context, PREFIX, ASYNC_PREFIX, ADD_PREFIX](SDEngine::Scene::Entity entity) {
                    const std::string_view name = entity.Read<SDEngine::Scene::EntityInfo>().name;
                    if (name.starts_with(PREFIX))
                    {
                        context.scene_manager->LoadScene(name.substr(PREFIX.size()));
                    }
                    // 読み終わるまで何フレームもかかる。毎フレーム頼むと、その数だけ依頼が貯まる。
                    if (name.starts_with(ASYNC_PREFIX) && !this->has_requested_async)
                    {
                        this->has_requested_async = true;
                        this->async_operation = context.scene_manager->LoadSceneAsync(name.substr(ASYNC_PREFIX.size()));
                        if (this->async_operation != nullptr)
                        {
                            CountLoadedScene(this->async_operation).Forget();
                        }
                    }
                    // スクリプトの DLL から、シーンを重ねる関数を呼べることを、テストが確かめるため。
                    if (name.starts_with(ADD_PREFIX) && !this->has_added_scene)
                    {
                        this->has_added_scene = true;
                        context.scene_manager->LoadScene(name.substr(ADD_PREFIX.size()),
                                                         SDEngine::Scene::LoadSceneMode::Additive);
                    }
                });
            // スクリプトの DLL から、今のシーンを替える関数を呼べることを、テストが確かめるため。
            // 替えるとエンティティに部品を足すので、名前は ForEach の外で使う。
            constexpr std::string_view ACTIVATE_PREFIX = "FixtureActivateScene:";
            std::string activate_name;
            context.scene.ForEach<SDEngine::Scene::EntityInfo>(
                [&activate_name, ACTIVATE_PREFIX](SDEngine::Scene::Entity entity) {
                    const std::string_view name = entity.Read<SDEngine::Scene::EntityInfo>().name;
                    if (name.starts_with(ACTIVATE_PREFIX))
                    {
                        activate_name = name.substr(ACTIVATE_PREFIX.size());
                    }
                });
            for (uint32_t index = 0; !activate_name.empty() && index < context.scene_manager->GetSceneCount(); ++index)
            {
                const SDEngine::Scene::SceneInfo* row = context.scene_manager->GetSceneAt(index);
                if (row != nullptr && row->name == activate_name)
                {
                    static_cast<void>(context.scene_manager->SetActiveScene(context.scene, *row));
                    break;
                }
            }
            // 自分が足したシーンを読み終えたフレームに、1 回だけ閉じる。この DLL は、一度読むとテストのプロセスに
            // 残る。足した控えを見ないと、ほかのテストが足したシーンも閉じてしまう。
            if (this->has_added_scene && !this->has_unloaded_scene && context.scene_manager->GetSceneCount() == 2)
            {
                const SDEngine::Scene::SceneInfo* added = context.scene_manager->GetSceneAt(1);
                if (added != nullptr && added->is_loaded)
                {
                    this->has_unloaded_scene = true;
                    const SDEngine::Scene::SceneInfo target = *added;
                    static_cast<void>(context.scene_manager->UnloadSceneAsync(context.scene, target));
                }
            }
        }

      private:
        // スクリプトの DLL から、裏で読むシーンを待てることを、テストが確かめるため。
        static SDEngine::TaskVoid CountLoadedScene(std::shared_ptr<SDEngine::Scene::SceneLoadOperation> operation)
        {
            constexpr std::string_view COUNTER = "FixtureSceneLoaded";
            co_await SDEngine::Scene::SceneLoadOperation::Wait(operation);
            SDEngine::Scene::PlayerPrefs::SetInt(COUNTER, SDEngine::Scene::PlayerPrefs::GetInt(COUNTER) + 1);
        }

        bool has_requested_async = false;
        bool has_added_scene = false;
        bool has_unloaded_scene = false;
        std::shared_ptr<SDEngine::Scene::SceneLoadOperation> async_operation;
    };

    // 前と後ろの両方を指定して、エンジンのシステムとテストの exe のシステムの間に入ることを確かめられるようにする。
    SDENGINE_SYSTEM(FixtureSystem, SDEngine::FrameTiming::Simulation, .before = {"TestDummySystem"},
                    .after = {"TransformSystem"})
}
