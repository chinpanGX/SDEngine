#include <array>
#include <memory>
#include <optional>

#include <windows.h>
#include <Xinput.h>

#include <doctest/doctest.h>

#include "Core/TaskScheduler.h"
#include "Core/Window.h"
#include "Runtime/App/PlayerInput.h"
#include "Scene/Input.h"
#include "Scene/KeyCode.h"
#include "Scene/PlayController.h"
#include "Scene/PlayInput.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"

// プレイヤーの窓（最上位の窓）の入力が、再生中の入力に届くこと。メッセージは窓に直に送る。
// 利用者のフォーカスを奪うので、SetFocus と、ボタンを押すメッセージは使わない。
namespace
{
    using SDEngine::Scene::Input;
    using SDEngine::Scene::KeyCode;

    constexpr float FRAME_SECONDS = 0.125f;

    struct PlayerInputFixture
    {
        explicit PlayerInputFixture(bool connected)
        {
            const auto desc = SDEngine::Scene::SystemRegistry::Get().Find("PlayInputSystem");
            REQUIRE(desc.has_value());
            const std::array<SDEngine::Scene::SystemDesc, 1> table = {desc->get()};
            const auto schedule = SDEngine::Scene::BuildSchedule(table);
            REQUIRE(schedule.has_value());
            this->runner.emplace(*schedule);
            this->controller.SetState(SDEngine::Scene::PlayState::Playing);
            auto created = SDEngine::Window::Create("player", 320, 180, false);
            REQUIRE(created.has_value());
            this->window = std::move(*created);
            if (connected)
            {
                SDEngine::App::ConnectPlayerInput(*this->window, this->play_input.collector);
            }
        }

        void Send(UINT message, WPARAM wparam = 0, LPARAM lparam = 0) const
        {
            SendMessageW(this->window->GetHandle(), message, wparam, lparam);
        }

        void RunFrame()
        {
            this->scheduler.BeginFrame();
            this->play_input.play_state = this->controller.GetState();
            this->runner->Run(this->scene, this->controller.BeginFrame(), FRAME_SECONDS, &this->play_input);
        }

        [[nodiscard]] Input GetInput() const
        {
            return Input(&this->play_input);
        }

        SDEngine::TaskScheduler scheduler;
        std::optional<SDEngine::Scene::SystemRunner> runner;
        SDEngine::Scene::Scene scene;
        SDEngine::Scene::PlayController controller;
        // 窓が入力を渡す先なので、窓より先に宣言して、後に壊す。
        SDEngine::Scene::PlayInput play_input;
        std::unique_ptr<SDEngine::Window> window;
    };
}

TEST_CASE("最上位の窓のキーが、再生中の入力に届く")
{
    PlayerInputFixture fixture(true);
    fixture.Send(WM_SETFOCUS);
    fixture.Send(WM_KEYDOWN, 'A');
    fixture.RunFrame();
    CHECK(fixture.GetInput().GetKeyDown(KeyCode::A));
    CHECK(fixture.GetInput().GetKey(KeyCode::A));

    fixture.RunFrame();
    CHECK_FALSE(fixture.GetInput().GetKeyDown(KeyCode::A));
    CHECK(fixture.GetInput().GetKey(KeyCode::A));
    CHECK_FALSE(fixture.GetInput().GetKeyUp(KeyCode::A));

    fixture.Send(WM_KEYUP, 'A');
    fixture.RunFrame();
    CHECK_FALSE(fixture.GetInput().GetKeyDown(KeyCode::A));
    CHECK_FALSE(fixture.GetInput().GetKey(KeyCode::A));
    CHECK(fixture.GetInput().GetKeyUp(KeyCode::A));
}

TEST_CASE("最上位の窓のマウスが、再生中の入力に届く")
{
    PlayerInputFixture fixture(true);
    fixture.Send(WM_SETFOCUS);
    fixture.Send(WM_MOUSEMOVE, 0, MAKELPARAM(10, 20));
    fixture.Send(WM_MOUSEMOVE, 0, MAKELPARAM(15, 18));
    fixture.Send(WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA));
    fixture.RunFrame();
    CHECK(fixture.GetInput().GetMouseDelta().x == 5);
    CHECK(fixture.GetInput().GetMouseDelta().y == -2);
    CHECK(fixture.GetInput().GetMousePosition().x == 15.0f);
    CHECK(fixture.GetInput().GetMousePosition().y == 18.0f);
    CHECK(fixture.GetInput().GetMouseScrollDelta() == 1.0f);
}

TEST_CASE("フォーカスを得ると、ゲームパッドを読める")
{
    PlayerInputFixture fixture(true);
    fixture.play_input.gamepads[0].buttons = XINPUT_GAMEPAD_A;
    fixture.RunFrame();
    CHECK_FALSE(fixture.GetInput().GetKey(KeyCode::JoystickButton12));

    fixture.Send(WM_SETFOCUS);
    fixture.RunFrame();
    CHECK(fixture.GetInput().GetKey(KeyCode::JoystickButton12));
}

TEST_CASE("フォーカスを失うと、押したままのキーが残らない")
{
    PlayerInputFixture fixture(true);
    fixture.Send(WM_SETFOCUS);
    fixture.Send(WM_KEYDOWN, 'A');
    fixture.RunFrame();
    CHECK(fixture.GetInput().GetKey(KeyCode::A));

    fixture.Send(WM_KILLFOCUS);
    fixture.RunFrame();
    CHECK_FALSE(fixture.GetInput().GetKey(KeyCode::A));

    fixture.Send(WM_SETFOCUS);
    fixture.RunFrame();
    CHECK_FALSE(fixture.GetInput().GetKey(KeyCode::A));
}

TEST_CASE("つないでいない最上位の窓は、入力を渡さない")
{
    PlayerInputFixture fixture(false);
    fixture.Send(WM_SETFOCUS);
    fixture.Send(WM_KEYDOWN, 'A');
    CHECK_FALSE(fixture.play_input.collector.TakeFrame().has_focus);
}

TEST_CASE("最上位の窓の文字が、再生中の入力に届く")
{
    PlayerInputFixture fixture(true);
    fixture.Send(WM_SETFOCUS);
    fixture.Send(WM_CHAR, L'あ');
    fixture.RunFrame();
    REQUIRE(fixture.play_input.text_events.size() == 1);
    CHECK(fixture.play_input.text_events[0].type == SDEngine::InputEventType::Text);
    CHECK(fixture.play_input.text_events[0].text == "あ");

    fixture.RunFrame();
    CHECK(fixture.play_input.text_events.empty());
}
