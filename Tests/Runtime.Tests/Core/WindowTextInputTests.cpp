#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <windows.h>

#include <imm.h>

#include <doctest/doctest.h>

#include "Core/Thread.h"
#include "Core/Window.h"

// 窓の日本語入力の状態を、テストが直に読むため。
#pragma comment(lib, "imm32.lib")

// 窓が受けた文字と、日本語入力のメッセージが、InputEvent になること。メッセージは、見えない窓に直に送る。
// 利用者のフォーカスを奪うので、SetFocus と、ボタンを押すメッセージは使わない。
namespace
{
    using SDEngine::CompositionSnapshot;
    using SDEngine::InputEvent;
    using SDEngine::InputEventType;
    using SDEngine::TextInputRequest;

    // 押したままのくり返しの印（WM_KEYDOWN の lparam の 30 ビット目）。
    constexpr LPARAM REPEAT_FLAG = LPARAM{1} << 30;

    struct TextWindow
    {
        TextWindow()
        {
            auto created = SDEngine::Window::Create("text", 320, 180, false);
            REQUIRE(created.has_value());
            this->window = std::move(*created);
            this->window->SetEvents({
                // 実際のキーボードの状態を、テストに混ぜない。
                .get_modifiers = [] { return SDEngine::ModifierKeys{}; },
                .on_input = [this](const InputEvent& event) { this->events.push_back(event); },
                .read_composition = [this](uint32_t) { return this->snapshot; },
            });
        }

        void Send(UINT message, WPARAM wparam = 0, LPARAM lparam = 0) const
        {
            SendMessageW(this->window->GetHandle(), message, wparam, lparam);
        }

        // 変換中の文字が変わった。
        void Update(std::wstring composition)
        {
            this->snapshot = {.composition = std::move(composition)};
            this->Send(WM_IME_COMPOSITION, 0, GCS_COMPSTR | GCS_COMPATTR | GCS_CURSORPOS);
        }

        void Request(const TextInputRequest& request)
        {
            SDEngine::Window::SetTextInput(this->window->GetHandle(), request);
            CHECK(this->window->PumpMessages());
        }

        // 日本語入力が、この窓で有効か。
        [[nodiscard]] bool HasImeContext() const
        {
            const HIMC context = ImmGetContext(this->window->GetHandle());
            if (context != nullptr)
            {
                ImmReleaseContext(this->window->GetHandle(), context);
            }
            return context != nullptr;
        }

        [[nodiscard]] size_t Count(InputEventType type) const
        {
            size_t count = 0;
            for (const InputEvent& event : this->events)
            {
                count += event.type == type ? 1 : 0;
            }
            return count;
        }

        std::vector<InputEvent> events;
        CompositionSnapshot snapshot;
        std::unique_ptr<SDEngine::Window> window;
    };
}

TEST_CASE("window text: characters arrive once as utf-8")
{
    TextWindow window;
    window.Send(WM_CHAR, L'a');
    window.Send(WM_CHAR, L'あ');
    window.Send(WM_CHAR, 0xD842);
    window.Send(WM_CHAR, 0xDFB7);
    REQUIRE(window.events.size() == 3);
    CHECK(window.Count(InputEventType::Text) == 3);
    CHECK(window.events[0].text == "\x61");
    CHECK(window.events[1].text == "\xE3\x81\x82");
    CHECK(window.events[2].text == "\xF0\xA0\xAE\xB7");
}

TEST_CASE("window text: control characters are dropped")
{
    TextWindow window;
    for (const WPARAM unit : {0x08, 0x09, 0x0D, 0x1B, 0x01, 0x7F})
    {
        window.Send(WM_CHAR, unit);
    }
    CHECK(window.events.empty());
}

TEST_CASE("window text: lone surrogates are dropped")
{
    TextWindow window;
    window.Send(WM_CHAR, 0xD842);
    window.Send(WM_CHAR, L'a');
    window.Send(WM_CHAR, 0xDFB7);
    REQUIRE(window.events.size() == 1);
    CHECK(window.events[0].text == "a");
}

TEST_CASE("window text: composition start update commit")
{
    TextWindow window;
    window.Send(WM_IME_STARTCOMPOSITION);
    window.Update(L"に");
    window.Update(L"にほん");
    window.snapshot = {.result = L"日本"};
    window.Send(WM_IME_COMPOSITION, 0, GCS_RESULTSTR);
    window.Send(WM_IME_ENDCOMPOSITION);

    REQUIRE(window.events.size() == 4);
    CHECK(window.events[0].type == InputEventType::Composition);
    CHECK(window.events[0].text == "に");
    CHECK(window.events[1].type == InputEventType::Composition);
    CHECK(window.events[1].text == "にほん");
    CHECK(window.events[2].type == InputEventType::Text);
    CHECK(window.events[2].text == "日本");
    CHECK(window.events[3].type == InputEventType::Composition);
    CHECK(window.events[3].text.empty());
    CHECK(window.Count(InputEventType::Text) == 1);
}

TEST_CASE("window text: commit and next composition in one message")
{
    TextWindow window;
    window.Send(WM_IME_STARTCOMPOSITION);
    window.snapshot = {.result = L"日", .composition = L"ほ"};
    window.Send(WM_IME_COMPOSITION, 0, GCS_RESULTSTR | GCS_COMPSTR);
    REQUIRE(window.events.size() == 2);
    CHECK(window.events[0].type == InputEventType::Text);
    CHECK(window.events[0].text == "日");
    CHECK(window.events[1].type == InputEventType::Composition);
    CHECK(window.events[1].text == "ほ");
}

TEST_CASE("window text: cancel clears the composition")
{
    TextWindow window;
    window.Send(WM_IME_STARTCOMPOSITION);
    window.Update(L"に");
    window.Send(WM_IME_COMPOSITION, 0, 0);
    window.Send(WM_IME_ENDCOMPOSITION);
    REQUIRE_FALSE(window.events.empty());
    CHECK(window.events.back().type == InputEventType::Composition);
    CHECK(window.events.back().text.empty());
    CHECK(window.Count(InputEventType::Text) == 0);
}

TEST_CASE("window text: ime char is not text")
{
    TextWindow window;
    window.Send(WM_IME_CHAR, L'日');
    CHECK(window.events.empty());
}

TEST_CASE("window text: clause and cursor are byte offsets")
{
    TextWindow window;
    window.Send(WM_IME_STARTCOMPOSITION);
    // 「𠮷」は UTF-16 で 2 単位、UTF-8 で 4 バイト。
    window.snapshot = {.composition = L"𠮷日本",
                       .attributes = {ATTR_INPUT, ATTR_INPUT, ATTR_TARGET_CONVERTED, ATTR_TARGET_CONVERTED},
                       .cursor = 4};
    window.Send(WM_IME_COMPOSITION, 0, GCS_COMPSTR | GCS_COMPATTR | GCS_CURSORPOS);
    REQUIRE(window.events.size() == 1);
    CHECK(window.events[0].composition_cursor == 10);
    CHECK(window.events[0].composition_target_begin == 4);
    CHECK(window.events[0].composition_target_end == 10);
}

TEST_CASE("window text: process key is not a key")
{
    TextWindow window;
    window.Send(WM_KEYDOWN, VK_PROCESSKEY);
    window.Send(WM_KEYUP, VK_RETURN);
    CHECK(window.Count(InputEventType::KeyDown) == 0);
}

TEST_CASE("window text: held key repeats")
{
    TextWindow window;
    window.Send(WM_KEYDOWN, VK_BACK, REPEAT_FLAG);
    REQUIRE(window.events.size() == 1);
    CHECK(window.events[0].type == InputEventType::KeyRepeat);
    CHECK(window.events[0].key == VK_BACK);
}

TEST_CASE("window text: ime follows the request")
{
    TextWindow window;
    CHECK_FALSE(window.HasImeContext());
    window.Request({.ime_enabled = true});
    CHECK(window.HasImeContext());
    window.Request({.ime_enabled = false});
    CHECK_FALSE(window.HasImeContext());
}

TEST_CASE("window text: disabling while composing ends the composition")
{
    TextWindow window;
    window.Request({.ime_enabled = true, .generation = 2});
    window.Send(WM_IME_STARTCOMPOSITION);
    window.Update(L"に");
    const size_t before = window.events.size();

    window.Request({.ime_enabled = false, .generation = 2});
    REQUIRE(window.events.size() == before + 1);
    CHECK(window.events.back().type == InputEventType::Composition);
    CHECK(window.events.back().text.empty());
    CHECK(window.events.back().generation == 2);

    window.Request({.ime_enabled = true, .generation = 2});
    CHECK(window.events.size() == before + 1);
}

TEST_CASE("window text: events carry the last generation")
{
    TextWindow window;
    window.Request({.ime_enabled = true, .generation = 5});
    window.Send(WM_IME_STARTCOMPOSITION);
    window.Update(L"に");
    window.Send(WM_CHAR, L'a');
    REQUIRE(window.events.size() == 2);
    CHECK(window.events[0].generation == 5);
    CHECK(window.events[1].generation == 0);
}

TEST_CASE("window text: a child window gets an ime window on a thread without a top-level window")
{
    // 既定の IME の窓が無いスレッドでは、日本語入力が動かない。別プロセスの親の子ウィンドウだけを作るスレッドには、
    // 既定の IME の窓が出来ない。別プロセスの親には、画面に出ない、メッセージ専用の窓の根を使う。
    const HWND message_window =
        CreateWindowExW(0, L"Static", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr);
    REQUIRE(message_window != nullptr);
    const HWND message_root = GetAncestor(message_window, GA_PARENT);
    DWORD root_process = 0;
    GetWindowThreadProcessId(message_root, &root_process);
    REQUIRE(root_process != GetCurrentProcessId());

    bool created = false;
    bool has_ime_window = false;
    {
        const std::jthread child_thread = SDEngine::StartThread("TestChild", [&](const std::stop_token&) {
            auto child =
                SDEngine::Window::CreateChild(static_cast<uint64_t>(reinterpret_cast<uintptr_t>(message_root)), 64, 64);
            created = child.has_value();
            if (created)
            {
                has_ime_window = ImmGetDefaultIMEWnd((*child)->GetHandle()) != nullptr;
            }
        });
    }
    DestroyWindow(message_window);
    CHECK(created);
    CHECK(has_ime_window);
}
