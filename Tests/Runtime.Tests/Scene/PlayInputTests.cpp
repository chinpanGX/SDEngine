#include <array>
#include <initializer_list>
#include <optional>
#include <utility>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Core/TaskScheduler.h"
#include "Scene/PlayController.h"
#include "Scene/PlayInput.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"

// 再生中で、Game View にフォーカスがあるときだけ、入力がシステムに届く。
namespace
{
    using SDEngine::InputEvent;
    using SDEngine::InputEventType;
    using SDEngine::Scene::PlayState;

    InputEvent FocusEvent(bool focused)
    {
        return {.type = focused ? InputEventType::FocusGained : InputEventType::FocusLost};
    }

    InputEvent KeyDown(int32_t key)
    {
        return {.type = InputEventType::KeyDown, .key = key};
    }

    InputEvent Text(const char* text, uint32_t generation = 0)
    {
        return {.type = InputEventType::Text, .text = text, .generation = generation};
    }

    InputEvent MouseMoveTo(float x, float y)
    {
        return {.type = InputEventType::MouseMove, .x = x, .y = y};
    }

    InputEvent Wheel(float steps)
    {
        return {.type = InputEventType::MouseWheel, .wheel = steps};
    }

    InputEvent RightDown()
    {
        return {.type = InputEventType::MouseDown, .button = SDEngine::MouseButton::Right};
    }

    // 自己登録された PlayInputSystem だけを、ランタイムと同じ SystemRunner で 1 フレームずつ回す。
    struct PlayInputFixture
    {
        explicit PlayInputFixture(PlayState state)
        {
            const auto desc = SDEngine::Scene::SystemRegistry::Get().Find("PlayInputSystem");
            REQUIRE(desc.has_value());
            CHECK(desc->get().timing == SDEngine::FrameTiming::Initialization);
            CHECK(desc->get().run_mode == SDEngine::Scene::SystemRunMode::Always);
            const std::array<SDEngine::Scene::SystemDesc, 1> table = {desc->get()};
            const auto schedule = SDEngine::Scene::BuildSchedule(table);
            REQUIRE(schedule.has_value());
            this->runner.emplace(*schedule);
            this->controller.SetState(state);
        }

        void Inject(std::initializer_list<InputEvent> events)
        {
            this->play_input.collector.Collect(events);
        }

        // ランタイムのフレームと同じ順（FrameLoop.cpp の UpdateScene）。
        void RunPlayInputSystem()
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

    void CheckEmpty(const SDEngine::Scene::PlayInput& input)
    {
        CHECK_FALSE(input.IsKeyDown('2'));
        CHECK_FALSE(input.WasKeyPressed('2'));
        CHECK(input.mouse_delta == SDEngine::Int2{0, 0});
        CHECK(input.wheel_steps == 0.0f);
        CHECK_FALSE(input.right_button);
    }
}

// 停止中、一時停止中、フォーカス無しでは空
TEST_CASE("play input is empty while stopped, paused, or without focus")
{
    for (const auto [state, focus] : {std::pair{PlayState::Stopped, true}, std::pair{PlayState::Paused, true},
                                      std::pair{PlayState::Playing, false}})
    {
        CAPTURE(static_cast<int>(state));
        PlayInputFixture fixture(state);
        fixture.Inject(
            {FocusEvent(focus), KeyDown('2'), RightDown(), MouseMoveTo(0, 0), MouseMoveTo(10, 10), Wheel(+1)});
        fixture.RunPlayInputSystem();
        CheckEmpty(fixture.play_input);
        CHECK(fixture.play_input.has_focus == focus);
        CHECK(fixture.play_input.play_state == state);
    }
}

TEST_CASE("play input holds the frame input while playing with focus")
{
    PlayInputFixture fixture(PlayState::Playing);
    fixture.Inject({FocusEvent(true), KeyDown('2'), RightDown(), MouseMoveTo(0, 0), MouseMoveTo(10, 10), Wheel(+1)});
    fixture.RunPlayInputSystem();
    CHECK(fixture.play_input.has_focus);
    CHECK(fixture.play_input.IsKeyDown('2'));
    CHECK(fixture.play_input.WasKeyPressed('2'));
    CHECK(fixture.play_input.right_button);
    CHECK(fixture.play_input.mouse_delta == SDEngine::Int2{10, 10});
    CHECK(fixture.play_input.wheel_steps == 1.0f);

    // 次のフレーム: 押したままのキーと右ボタンは残り、「押した瞬間」、移動量、ホイールは 0 に戻る。
    fixture.RunPlayInputSystem();
    CHECK(fixture.play_input.IsKeyDown('2'));
    CHECK_FALSE(fixture.play_input.WasKeyPressed('2'));
    CHECK(fixture.play_input.right_button);
    CHECK(fixture.play_input.mouse_delta == SDEngine::Int2{0, 0});
    CHECK(fixture.play_input.wheel_steps == 0.0f);

    // フォーカスを失ったフレームから空になる。
    fixture.Inject({FocusEvent(false)});
    fixture.RunPlayInputSystem();
    CheckEmpty(fixture.play_input);
    CHECK_FALSE(fixture.play_input.has_focus);
}

TEST_CASE("input from before play does not leak into the first playing frame")
{
    PlayInputFixture fixture(PlayState::Stopped);
    fixture.Inject({FocusEvent(true), KeyDown('2'), MouseMoveTo(0, 0), MouseMoveTo(10, 10), Wheel(+1)});
    fixture.RunPlayInputSystem();

    fixture.controller.SetState(PlayState::Playing);
    fixture.RunPlayInputSystem();
    // 押したままのキーは見えるが、止まっているあいだの「押した瞬間」、移動量、ホイールは流れてこない。
    CHECK(fixture.play_input.IsKeyDown('2'));
    CHECK_FALSE(fixture.play_input.WasKeyPressed('2'));
    CHECK(fixture.play_input.mouse_delta == SDEngine::Int2{0, 0});
    CHECK(fixture.play_input.wheel_steps == 0.0f);
}

TEST_CASE("frame step lets the input of that frame through")
{
    PlayInputFixture fixture(PlayState::Paused);
    fixture.Inject({FocusEvent(true)});
    fixture.RunPlayInputSystem();
    CheckEmpty(fixture.play_input);

    // コマ送りの 1 フレームだけ、入力が入る（FrameAdvance）。
    fixture.Inject({KeyDown('2'), Wheel(+1)});
    fixture.controller.RequestStep();
    fixture.RunPlayInputSystem();
    CHECK(fixture.play_input.IsKeyDown('2'));
    CHECK(fixture.play_input.WasKeyPressed('2'));
    CHECK(fixture.play_input.wheel_steps == 1.0f);

    fixture.RunPlayInputSystem();
    CheckEmpty(fixture.play_input);
}

TEST_CASE("systems run without a play input")
{
    // 入力を渡さない呼び出し（テスト、--null-render）でも、PlayInputSystem は何もせずに動く。
    PlayInputFixture fixture(PlayState::Playing);
    fixture.scheduler.BeginFrame();
    fixture.runner->Run(fixture.scene, fixture.controller.BeginFrame());
    CheckEmpty(fixture.play_input);
}

TEST_CASE("play input text is empty while stopped, paused, or without focus")
{
    for (const auto [state, focus] : {std::pair{PlayState::Stopped, true}, std::pair{PlayState::Paused, true},
                                      std::pair{PlayState::Playing, false}})
    {
        CAPTURE(static_cast<int>(state));
        PlayInputFixture fixture(state);
        fixture.Inject({FocusEvent(focus), Text("あ")});
        fixture.RunPlayInputSystem();
        CHECK(fixture.play_input.text_events.empty());

        // 読めない間の文字は、再生の初めに流れ込まない。
        fixture.controller.SetState(PlayState::Playing);
        fixture.Inject({FocusEvent(true), Text("い")});
        fixture.RunPlayInputSystem();
        REQUIRE(fixture.play_input.text_events.size() == 1);
        CHECK(fixture.play_input.text_events[0].text == "い");
    }
}

TEST_CASE("play input drops text of an old generation")
{
    PlayInputFixture fixture(PlayState::Playing);
    fixture.play_input.text_input_request.generation = 2;
    fixture.Inject({FocusEvent(true), Text("old", 1), Text("key", 0), Text("new", 2)});
    fixture.RunPlayInputSystem();
    REQUIRE(fixture.play_input.text_events.size() == 2);
    CHECK(fixture.play_input.text_events[0].text == "key");
    CHECK(fixture.play_input.text_events[1].text == "new");
    // 頼みは、入力を空にしても残る。
    fixture.play_input.Clear();
    CHECK(fixture.play_input.text_input_request.generation == 2);
}

TEST_CASE("play input text does not allocate on quiet frames")
{
    PlayInputFixture fixture(PlayState::Playing);
    fixture.Inject({FocusEvent(true), Text("a")});
    for (int frame = 0; frame < 4; ++frame)
    {
        fixture.RunPlayInputSystem();
    }
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    fixture.RunPlayInputSystem();
    CHECK(SDEngine::Tests::GetThreadAllocationCount() - before == 0);
    CHECK(fixture.play_input.text_events.empty());
}
