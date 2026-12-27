#include <array>
#include <optional>
#include <string>

#include <doctest/doctest.h>

#include "Common/TestGuid.h"
#include "Core/TaskScheduler.h"
#include "Scene/PlayController.h"
#include "Scene/PlayInput.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"
#include "Scene/UI/Button.h"
#include "Scene/UI/Slider.h"
#include "Scene/UI/Text.h"
#include "Scene/UI/Toggle.h"
#include "UiControlsDemo.h"

// UI Controls Demo のスクリプトは、参照が無効な部品の行だけを飛ばす。
namespace
{
    using SDEngine::Guid;
    using SDEngine::Scene::Button;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::Slider;
    using SDEngine::Scene::Text;
    using SDEngine::Scene::Toggle;
    using SDEngine::Scene::UiControlsDemo;
    using SDEngine::Tests::TestGuid;

    constexpr const char* UNTOUCHED = "untouched";

    // 自己登録された UiControlsDemoSystem だけを、ランタイムと同じ SystemRunner で 1 フレームずつ回す（再生中）。
    struct DemoFixture
    {
        DemoFixture()
        {
            const auto desc = SDEngine::Scene::SystemRegistry::Get().Find("UiControlsDemoSystem");
            REQUIRE(desc.has_value());
            CHECK(desc->get().timing == SDEngine::FrameTiming::Simulation);
            CHECK(desc->get().run_mode == SDEngine::Scene::SystemRunMode::PlayingOnly);
            const std::array<SDEngine::Scene::SystemDesc, 1> table = {desc->get()};
            const auto schedule = SDEngine::Scene::BuildSchedule(table);
            REQUIRE(schedule.has_value());
            this->runner.emplace(*schedule);
            this->controller.SetState(SDEngine::Scene::PlayState::Playing);
        }

        Entity AddText(uint32_t id, std::string text)
        {
            Entity entity = *this->scene.CreateEntity(TestGuid(id));
            entity.Add(Text{.text = std::move(text)});
            return entity;
        }

        void Run()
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
}

TEST_CASE("ui controls demo: missing references are skipped")
{
    DemoFixture fixture;
    Entity toggle = *fixture.scene.CreateEntity(TestGuid(0x9101));
    Toggle on;
    on.is_on = true;
    toggle.Add(on);
    const Entity button_text = fixture.AddText(0x9102, UNTOUCHED);
    const Entity toggle_text = fixture.AddText(0x9103, "");
    const Entity slider_text = fixture.AddText(0x9104, UNTOUCHED);

    UiControlsDemo demo;
    demo.toggle.guid = toggle.GetGuid();
    demo.button_text.guid = button_text.GetGuid();
    demo.toggle_text.guid = toggle_text.GetGuid();
    demo.slider_text.guid = slider_text.GetGuid();
    SUBCASE("empty references")
    {
    }
    SUBCASE("references to entities that do not exist")
    {
        demo.button.guid = TestGuid(0x91F1);
        demo.slider.guid = TestGuid(0x91F2);
    }
    SUBCASE("references to entities without the control")
    {
        // 部品の代わりに Text だけを持つエンティティを指す。
        demo.button.guid = fixture.AddText(0x9105, "").GetGuid();
        demo.slider.guid = demo.button.guid;
    }
    fixture.scene.CreateEntity(TestGuid(0x9100))->Add(demo);

    fixture.Run();
    fixture.Run();

    CHECK(toggle_text.Read<Text>().text == "Toggle: On");
    CHECK(button_text.Read<Text>().text == UNTOUCHED);
    CHECK(slider_text.Read<Text>().text == UNTOUCHED);
}

TEST_CASE("ui controls demo: all references empty does nothing")
{
    DemoFixture fixture;
    const Entity text = fixture.AddText(0x9111, UNTOUCHED);
    fixture.scene.CreateEntity(TestGuid(0x9110))->Add(UiControlsDemo{});

    fixture.Run();
    fixture.Run();

    CHECK(text.Read<Text>().text == UNTOUCHED);
}

TEST_CASE("ui controls demo: valid controls are written once per change")
{
    DemoFixture fixture;
    Entity button = *fixture.scene.CreateEntity(TestGuid(0x9121));
    button.Add(Button{});
    Entity toggle = *fixture.scene.CreateEntity(TestGuid(0x9122));
    toggle.Add(Toggle{});
    Entity slider = *fixture.scene.CreateEntity(TestGuid(0x9123));
    slider.Add(Slider{});
    Entity button_text = fixture.AddText(0x9124, "");
    Entity toggle_text = fixture.AddText(0x9125, "");
    Entity slider_text = fixture.AddText(0x9126, "");
    UiControlsDemo demo;
    demo.button.guid = button.GetGuid();
    demo.toggle.guid = toggle.GetGuid();
    demo.slider.guid = slider.GetGuid();
    demo.button_text.guid = button_text.GetGuid();
    demo.toggle_text.guid = toggle_text.GetGuid();
    demo.slider_text.guid = slider_text.GetGuid();
    fixture.scene.CreateEntity(TestGuid(0x9120))->Add(demo);

    fixture.Run();
    CHECK(button_text.Read<Text>().text == "Button: 0");
    CHECK(toggle_text.Read<Text>().text == "Toggle: Off");
    CHECK(slider_text.Read<Text>().text == "Slider: 0.00");

    // 値が同じフレームは書かない（外から書いた文字が残る）。
    button_text.Get<Text>().text = UNTOUCHED;
    slider.Get<Slider>().value = 0.756f;
    fixture.Run();
    CHECK(button_text.Read<Text>().text == UNTOUCHED);
    CHECK(toggle_text.Read<Text>().text == "Toggle: Off");
    CHECK(slider_text.Read<Text>().text == "Slider: 0.76");
}
