#include <array>
#include <optional>
#include <string>
#include <utility>

#include <doctest/doctest.h>

#include "Common/TestGuid.h"
#include "Core/TaskScheduler.h"
#include "Scene/PlayController.h"
#include "Scene/PlayInput.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"
#include "Scene/UI/InputField.h"
#include "Scene/UI/InputFieldState.h"
#include "Scene/UI/Text.h"
#include "UiInputDemo.h"

// UI Input Demo のスクリプトは、名前を確定したフレームだけ、あいさつの文を書く。
namespace
{
    using SDEngine::Guid;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::InputField;
    using SDEngine::Scene::InputFieldState;
    using SDEngine::Scene::Text;
    using SDEngine::Scene::UiInputDemo;
    using SDEngine::Tests::TestGuid;

    constexpr const char* UNTOUCHED = "untouched";

    // 自己登録された UiInputDemoSystem だけを、ランタイムと同じ SystemRunner で 1 フレームずつ回す（再生中）。
    struct DemoFixture
    {
        DemoFixture()
        {
            const auto desc = SDEngine::Scene::SystemRegistry::Get().Find("UiInputDemoSystem");
            REQUIRE(desc.has_value());
            CHECK(desc->get().timing == SDEngine::FrameTiming::Simulation);
            CHECK(desc->get().run_mode == SDEngine::Scene::SystemRunMode::PlayingOnly);
            const std::array<SDEngine::Scene::SystemDesc, 1> table = {desc->get()};
            const auto schedule = SDEngine::Scene::BuildSchedule(table);
            REQUIRE(schedule.has_value());
            this->runner.emplace(*schedule);
            this->controller.SetState(SDEngine::Scene::PlayState::Playing);
        }

        Entity AddGreeting()
        {
            Entity entity = *this->scene.CreateEntity(TestGuid(0x9201));
            entity.Add(Text{.text = UNTOUCHED});
            return entity;
        }

        Entity AddInputField(std::string name, bool is_submitted)
        {
            Entity entity = *this->scene.CreateEntity(TestGuid(0x9202));
            InputField field;
            field.text = std::move(name);
            entity.Add(field);
            entity.Add(InputFieldState{.is_submitted = is_submitted});
            return entity;
        }

        void Run(const Guid& input_field, const Guid& greeting_text)
        {
            UiInputDemo demo;
            demo.input_field.guid = input_field;
            demo.greeting_text.guid = greeting_text;
            this->scene.CreateEntity(TestGuid(0x9200))->Add(demo);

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
}

TEST_CASE("ui input demo: submitted name is written")
{
    DemoFixture fixture;
    std::string name = "田中";
    bool is_submitted = true;
    std::string expected = UNTOUCHED;
    SUBCASE("submitted")
    {
        expected = "こんにちは、田中さん";
    }
    SUBCASE("not submitted")
    {
        is_submitted = false;
    }
    SUBCASE("submitted with an empty name")
    {
        name.clear();
    }
    const Entity greeting = fixture.AddGreeting();
    const Entity input_field = fixture.AddInputField(name, is_submitted);

    fixture.Run(input_field.GetGuid(), greeting.GetGuid());

    CHECK(greeting.Read<Text>().text == expected);
}

TEST_CASE("ui input demo: invalid input field does nothing")
{
    DemoFixture fixture;
    const Entity greeting = fixture.AddGreeting();
    Guid input_field;
    SUBCASE("empty reference")
    {
    }
    SUBCASE("reference to an entity that does not exist")
    {
        input_field = TestGuid(0x92F1);
    }
    SUBCASE("reference to an entity without InputField")
    {
        Entity other = *fixture.scene.CreateEntity(TestGuid(0x9203));
        other.Add(InputFieldState{.is_submitted = true});
        input_field = other.GetGuid();
    }

    fixture.Run(input_field, greeting.GetGuid());

    CHECK(greeting.Read<Text>().text == UNTOUCHED);
}

TEST_CASE("ui input demo: invalid greeting text does nothing")
{
    DemoFixture fixture;
    const Entity input_field = fixture.AddInputField("田中", true);
    const Entity other = *fixture.scene.CreateEntity(TestGuid(0x9204));
    Guid greeting_text;
    SUBCASE("empty reference")
    {
    }
    SUBCASE("reference to an entity that does not exist")
    {
        greeting_text = TestGuid(0x92F2);
    }
    SUBCASE("reference to an entity without Text")
    {
        greeting_text = other.GetGuid();
    }

    fixture.Run(input_field.GetGuid(), greeting_text);

    CHECK(input_field.Read<InputField>().text == "田中");
    CHECK_FALSE(other.Has<Text>());
}
