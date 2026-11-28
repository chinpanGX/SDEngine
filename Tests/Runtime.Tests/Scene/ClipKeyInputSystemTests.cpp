#include <algorithm>
#include <array>
#include <initializer_list>
#include <optional>
#include <string>
#include <utility>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/TestGuid.h"
#include "Core/Reflection/TypeRegistry.h"
#include "Core/TaskScheduler.h"
#include "Scene/Animator.h"
#include "Scene/ClipKeyInput.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/PlayController.h"
#include "Scene/PlayInput.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneWriter.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"

// Clip Key Input を付けたエンティティだけ、1、2 キーで Animator の Current Clip が変わる。
namespace
{
    using SDEngine::InputEvent;
    using SDEngine::InputEventType;
    using SDEngine::Scene::Animator;
    using SDEngine::Scene::ClipKeyInput;
    using SDEngine::Scene::Entity;
    using SDEngine::Tests::TestGuid;

    // 自己登録された PlayInputSystem と ClipKeyInputSystem を、ランタイムと同じ SystemRunner で 1 フレームずつ回す
    // （再生中）。入力は Game View と同じく collector に注入する。
    struct ClipKeyFixture
    {
        ClipKeyFixture()
        {
            const auto play_input_desc = SDEngine::Scene::SystemRegistry::Get().Find("PlayInputSystem");
            const auto clip_key_desc = SDEngine::Scene::SystemRegistry::Get().Find("ClipKeyInputSystem");
            REQUIRE(play_input_desc.has_value());
            REQUIRE(clip_key_desc.has_value());
            CHECK(clip_key_desc->get().timing == SDEngine::FrameTiming::Simulation);
            CHECK(clip_key_desc->get().run_mode == SDEngine::Scene::SystemRunMode::PlayingOnly);
            std::array<SDEngine::Scene::SystemDesc, 2> table = {play_input_desc->get(), clip_key_desc->get()};
            // AnimatorSystem はこの表に入れない（クリップの実体が要る）ので、前後の指定を外す。
            // 登録どおりの順番は、下の「runs before the Animator system」が確かめる。
            table[1].before.clear();
            const auto schedule = SDEngine::Scene::BuildSchedule(table);
            REQUIRE(schedule.has_value());
            this->runner.emplace(*schedule);
            this->controller.SetState(SDEngine::Scene::PlayState::Playing);
        }

        Entity AddAnimatorEntity(const SDEngine::Guid& guid, bool clip_key_input)
        {
            Entity entity = *this->scene.CreateEntity(guid);
            entity.Add(Animator{});
            if (clip_key_input)
            {
                entity.Add(ClipKeyInput{});
            }
            return entity;
        }

        void Inject(std::initializer_list<InputEvent> events)
        {
            this->play_input.collector.Collect(events);
        }

        // フォーカスのある Game View で、key を押して離す。
        void Press(int32_t key)
        {
            this->Inject({{.type = InputEventType::FocusGained},
                          {.type = InputEventType::KeyDown, .key = key},
                          {.type = InputEventType::KeyUp, .key = key}});
        }

        // ランタイムのフレームと同じ順（FrameLoop.cpp の UpdateScene）。
        void RunClipKeyInputSystem()
        {
            this->scheduler.BeginFrame();
            this->play_input.play_state = this->controller.GetState();
            this->runner->Run(this->scene, this->controller.BeginFrame(), &this->play_input);
        }

        SDEngine::TaskScheduler scheduler;
        std::optional<SDEngine::Scene::SystemRunner> runner;
        SDEngine::Scene::Scene scene;
        SDEngine::Scene::PlayController controller;
        SDEngine::Scene::PlayInput play_input;
    };

    int32_t CurrentClip(const Entity& entity)
    {
        return entity.Read<Animator>().current_clip;
    }
}

// 数字キーとテンキーで Current Clip が決まる
TEST_CASE("number keys and numpad keys set Current Clip on entities with Clip Key Input")
{
    ClipKeyFixture fixture;
    const Entity character = fixture.AddAnimatorEntity(TestGuid(1), true);
    for (const auto [key, expected] : {std::pair{int32_t{'2'}, 1}, std::pair{int32_t{'1'}, 0},
                                       std::pair{int32_t{VK_NUMPAD2}, 1}, std::pair{int32_t{VK_NUMPAD1}, 0}})
    {
        CAPTURE(key);
        fixture.Press(key);
        fixture.RunClipKeyInputSystem();
        CHECK(CurrentClip(character) == expected);
    }
}

// Clip Key Input が無いエンティティは変わらない
TEST_CASE("entities without Clip Key Input keep their Current Clip")
{
    ClipKeyFixture fixture;
    const Entity character = fixture.AddAnimatorEntity(TestGuid(1), true);
    const Entity other = fixture.AddAnimatorEntity(TestGuid(2), false);
    fixture.Press('2');
    fixture.RunClipKeyInputSystem();
    CHECK(CurrentClip(character) == 1);
    CHECK(CurrentClip(other) == 0);
}

// Clip Key Input を外す、付け替える
TEST_CASE("removing Clip Key Input stops the switching and moving it switches the other entity")
{
    ClipKeyFixture fixture;
    const Entity first = fixture.AddAnimatorEntity(TestGuid(1), true);
    const Entity second = fixture.AddAnimatorEntity(TestGuid(2), false);

    first.Remove<ClipKeyInput>();
    fixture.Press('2');
    fixture.RunClipKeyInputSystem();
    CHECK(CurrentClip(first) == 0);
    CHECK(CurrentClip(second) == 0);

    // 付け替えると、付けた方だけが変わる。
    second.Add(ClipKeyInput{});
    fixture.Press('2');
    fixture.RunClipKeyInputSystem();
    CHECK(CurrentClip(first) == 0);
    CHECK(CurrentClip(second) == 1);
}

// 作業の計画の「決めたこと 1」: 押した瞬間だけ書く。同じフレームの 1 と 2 は、表の後ろ（2）。
TEST_CASE("Clip Key Input writes only on the frame the key goes down, and 2 wins over 1 in the same frame")
{
    ClipKeyFixture fixture;
    const Entity character = fixture.AddAnimatorEntity(TestGuid(1), true);

    fixture.Inject({{.type = InputEventType::FocusGained},
                    {.type = InputEventType::KeyDown, .key = '2'},
                    {.type = InputEventType::KeyDown, .key = '1'}});
    fixture.RunClipKeyInputSystem();
    CHECK(CurrentClip(character) == 1);

    // 押したままの次のフレームでは書き直さない。
    character.Get<Animator>().current_clip = 0;
    fixture.RunClipKeyInputSystem();
    CHECK(CurrentClip(character) == 0);
}

TEST_CASE("Clip Key Input system runs before the Animator system")
{
    const auto schedule = SDEngine::Scene::BuildSchedule(SDEngine::Scene::SystemRegistry::Get().GetSystems());
    REQUIRE(schedule.has_value());
    const auto order = schedule->GetOrder(SDEngine::FrameTiming::Simulation);
    const auto clip_key = std::ranges::find(order, std::string("ClipKeyInputSystem"));
    const auto animator = std::ranges::find(order, std::string("AnimatorSystem"));
    REQUIRE(clip_key != order.end());
    REQUIRE(animator != order.end());
    CHECK(clip_key < animator);
}

// 作業の計画の「実装で確かめること」: 項目の無い型でも、追加、削除、YAML の書き出しと読み戻しが通る。
TEST_CASE("Clip Key Input has no fields, class ID 114, and survives a YAML round trip")
{
    const auto info = SDEngine::TypeRegistry::Get().FindComponent("ClipKeyInput");
    REQUIRE(info.has_value());
    CHECK(info->get().category == "Animation");
    CHECK(info->get().class_id == 114);
    CHECK(info->get().fields.empty());
    CHECK_FALSE(info->get().runtime_only);

    const SDEngine::Scene::ComponentOps& ops = SDEngine::Scene::ComponentRegistry::Get().Find("ClipKeyInput")->get();
    SDEngine::Scene::Scene scene;
    const Entity entity = *scene.CreateEntity(TestGuid(1));
    REQUIRE(ops.AddFromJson(entity, nlohmann::json::object()).has_value());
    CHECK(entity.Has<ClipKeyInput>());
    CHECK(ops.ToJson(entity) == nlohmann::json::object());

    const auto written = SDEngine::Scene::WriteSceneYaml(scene);
    REQUIRE(written.has_value());
    SDEngine::Scene::Scene loaded;
    REQUIRE(SDEngine::Scene::LoadSceneYaml(loaded, *written).has_value());
    const auto loaded_entity = loaded.FindEntity(TestGuid(1));
    REQUIRE(loaded_entity.has_value());
    CHECK(loaded_entity->Has<ClipKeyInput>());
    const auto rewritten = SDEngine::Scene::WriteSceneYaml(loaded);
    REQUIRE(rewritten.has_value());
    CHECK(*rewritten == *written);

    ops.Remove(entity);
    CHECK_FALSE(entity.Has<ClipKeyInput>());
}
