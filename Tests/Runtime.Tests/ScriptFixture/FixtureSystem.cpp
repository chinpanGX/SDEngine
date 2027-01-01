#include <string>
#include <string_view>

#include "Core/FrameTiming.h"
#include "Scene/Animation/AnimatorControl.h"
#include "Scene/Audio/AudioOutput.h"
#include "Scene/Audio/AudioScene.h"
#include "Scene/Audio/AudioSource.h"
#include "Scene/EntityInfo.h"
#include "Scene/Particles/ParticleControl.h"
#include "Scene/Physics/CharacterControl.h"
#include "Scene/Physics/PhysicsEvents.h"
#include "Scene/Physics/PhysicsQueries.h"
#include "Scene/Physics/RigidbodyControl.h"
#include "Scene/PlayerPrefs.h"
#include "Scene/Scene.h"
#include "Scene/SceneManager.h"
#include "Scene/System.h"
#include "Scene/SystemRegistry.h"

namespace ScriptFixture
{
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
            context.scene.ForEach<SDEngine::Scene::EntityInfo>([&context, PREFIX](SDEngine::Scene::Entity entity) {
                const std::string_view name = entity.Read<SDEngine::Scene::EntityInfo>().name;
                if (name.starts_with(PREFIX))
                {
                    context.scene_manager->LoadScene(name.substr(PREFIX.size()));
                }
            });
        }
    };

    // 前と後ろの両方を指定して、エンジンのシステムとテストの exe のシステムの間に入ることを確かめられるようにする。
    SDENGINE_SYSTEM(FixtureSystem, SDEngine::FrameTiming::Simulation, .before = {"TestDummySystem"},
                    .after = {"TransformSystem"})
}
