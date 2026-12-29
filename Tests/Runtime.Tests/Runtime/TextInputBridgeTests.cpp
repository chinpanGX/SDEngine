#include <memory>
#include <vector>

#include <windows.h>

#include <imm.h>

#include <doctest/doctest.h>

#include "Core/Window.h"
#include "Runtime/App/TextInputBridge.h"

// 文字を入力する部品の頼みが、ゲームを見せている窓に、変わったときだけ届くこと。
// 見えない窓を使う。利用者のフォーカスを奪うので、SetFocus と、ボタンを押すメッセージは使わない。
namespace
{
    using SDEngine::InputEvent;
    using SDEngine::InputEventType;
    using SDEngine::TextInputRequest;
    using SDEngine::App::TextInputBridge;
    using SDEngine::App::UpdateTextInput;

    constexpr TextInputRequest ENABLED = {.ime_enabled = true, .caret_x = 10, .caret_y = 20, .caret_height = 16};
    constexpr TextInputRequest DISABLED = {.ime_enabled = false, .caret_x = 10, .caret_y = 20, .caret_height = 16};

    struct BridgeWindow
    {
        BridgeWindow()
        {
            auto created = SDEngine::Window::Create("bridge", 320, 180, false);
            REQUIRE(created.has_value());
            this->window = std::move(*created);
            this->window->SetEvents({
                .on_input = [this](const InputEvent& event) { this->events.push_back(event); },
                .read_composition = [](uint32_t) { return SDEngine::CompositionSnapshot{.composition = L"に"}; },
            });
        }

        [[nodiscard]] HWND Handle() const
        {
            return this->window->GetHandle();
        }

        // 投げられた頼みを反映してから、日本語入力がこの窓で有効かを返す。
        [[nodiscard]] bool PumpAndHasImeContext() const
        {
            CHECK(this->window->PumpMessages());
            const HIMC context = ImmGetContext(this->Handle());
            if (context != nullptr)
            {
                ImmReleaseContext(this->Handle(), context);
            }
            return context != nullptr;
        }

        std::vector<InputEvent> events;
        std::unique_ptr<SDEngine::Window> window;
    };
}

TEST_CASE("text input bridge sends only changes")
{
    BridgeWindow a;
    TextInputBridge bridge;
    UpdateTextInput(bridge, a.Handle(), ENABLED, false);
    CHECK(a.PumpAndHasImeContext());

    // 窓の状態だけを変える。同じ頼みは投げ直さないので、無効のまま残る。
    SDEngine::Window::SetTextInput(a.Handle(), DISABLED);
    CHECK_FALSE(a.PumpAndHasImeContext());
    UpdateTextInput(bridge, a.Handle(), ENABLED, false);
    CHECK_FALSE(a.PumpAndHasImeContext());

    TextInputRequest moved = ENABLED;
    moved.caret_x = 11;
    UpdateTextInput(bridge, a.Handle(), moved, false);
    CHECK(a.PumpAndHasImeContext());
}

TEST_CASE("text input bridge sends again to a new window")
{
    BridgeWindow a;
    BridgeWindow b;
    TextInputBridge bridge;
    UpdateTextInput(bridge, a.Handle(), ENABLED, false);
    CHECK(a.PumpAndHasImeContext());
    UpdateTextInput(bridge, b.Handle(), ENABLED, false);
    CHECK(b.PumpAndHasImeContext());

    UpdateTextInput(bridge, nullptr, ENABLED, false);
    CHECK(a.PumpAndHasImeContext());
    CHECK(b.PumpAndHasImeContext());

    SDEngine::Window::SetTextInput(a.Handle(), DISABLED);
    CHECK_FALSE(a.PumpAndHasImeContext());
    UpdateTextInput(bridge, a.Handle(), ENABLED, false);
    CHECK(a.PumpAndHasImeContext());
}

TEST_CASE("text input bridge turns ime off while the overlay has the keyboard")
{
    BridgeWindow a;
    TextInputBridge bridge;
    UpdateTextInput(bridge, a.Handle(), ENABLED, false);
    CHECK(a.PumpAndHasImeContext());

    SendMessageW(a.Handle(), WM_IME_STARTCOMPOSITION, 0, 0);
    SendMessageW(a.Handle(), WM_IME_COMPOSITION, 0, GCS_COMPSTR);
    REQUIRE(a.events.size() == 1);
    CHECK(a.events.back().text == "に");

    UpdateTextInput(bridge, a.Handle(), ENABLED, true);
    CHECK_FALSE(a.PumpAndHasImeContext());
    REQUIRE(a.events.size() == 2);
    CHECK(a.events.back().type == InputEventType::Composition);
    CHECK(a.events.back().text.empty());

    UpdateTextInput(bridge, a.Handle(), ENABLED, false);
    CHECK(a.PumpAndHasImeContext());
}

TEST_CASE("text input goes to the window that shows the game")
{
    BridgeWindow player;
    BridgeWindow game_view;
    using SDEngine::App::ChooseTextInputWindow;
    CHECK(ChooseTextInputWindow(true, player.Handle(), game_view.Handle()) == player.Handle());
    CHECK(ChooseTextInputWindow(false, player.Handle(), game_view.Handle()) == game_view.Handle());
    CHECK(ChooseTextInputWindow(false, player.Handle(), nullptr) == nullptr);
}

// 自分で足した分。日本語入力を使わない入力（英字）の頼みも、番号と一緒に窓へ届く。
TEST_CASE("text input bridge passes the generation to the window")
{
    BridgeWindow a;
    TextInputBridge bridge;
    TextInputRequest request = ENABLED;
    request.generation = 7;
    UpdateTextInput(bridge, a.Handle(), request, false);
    CHECK(a.PumpAndHasImeContext());
    SendMessageW(a.Handle(), WM_IME_STARTCOMPOSITION, 0, 0);
    SendMessageW(a.Handle(), WM_IME_COMPOSITION, 0, GCS_COMPSTR);
    REQUIRE(a.events.size() == 1);
    CHECK(a.events.back().generation == 7);
}
