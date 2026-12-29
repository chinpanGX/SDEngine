#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string_view>

#include "Core/Input.h"
#include "Core/Result.h"
#include "Core/WindowTextInput.h"

struct HWND__;

namespace SDEngine
{
    // 修飾キーを押しているか。
    struct ModifierKeys
    {
        bool ctrl = false;
        bool shift = false;
        bool alt = false;
    };

    // 窓が受けた入力。ウィンドウを作ったスレッドから呼ばれる。
    struct WindowEvents
    {
        // クリックかキーを受けたとき（true）と、フォーカスを失ったとき（false）。
        std::function<void(bool focused)> on_focus;
        // 修飾キーの状態の取り方。空のときは
        // GetKeyState（実際のキーボードの状態）を使う。テストが、実際のキーを押さずに WM_KEYDOWN だけで Ctrl+Z
        // を起こすために、差し替えられる（テスト用の設定のときだけ、呼び側が設定する）。
        std::function<ModifierKeys()> get_modifiers;
        // テスト用の入口。WM_COPYDATA（dwData が
        // TEST_INPUT_COPYDATA_ID）の文字列を渡す。呼び側が、テスト用の設定のときだけ設定する。
        // 実際のカーソルやドラッグを使わずに、別プロセスのテストが入力を起こすため。
        std::function<void(std::string_view payload)> on_test_input;
        // マウスとキーの入力（カメラ操作）。座標は子ウィンドウの画素。修飾キーは get_modifiers（無ければ
        // GetKeyState）の値。
        std::function<void(const InputEvent& event)> on_input;
        // 日本語入力の文字の読み方。空なら IMM32 から読む。テストが、日本語入力を使わずにメッセージを試すため。
        std::function<CompositionSnapshot(uint32_t flags)> read_composition;
    };

    // WindowEvents::on_test_input に渡す WM_COPYDATA の dwData（"SDTI"）。
    inline constexpr uintptr_t TEST_INPUT_COPYDATA_ID = 0x49544453;

    // Win32 のウィンドウ。W 版の API で作る（A 版では WM_CHAR が ANSI になり、日本語の入力が壊れる）。
    // 作ったスレッドで PumpMessages を呼び、壊すのも同じスレッド（DestroyWindow は作ったスレッドでしか使えない）。
    // 最上位のウィンドウはメインスレッドで作る。子ウィンドウは専用のウィンドウスレッドで作る。
    class Window
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<Window>> Create(std::string_view title, uint32_t width,
                                                                    uint32_t height, bool visible = true);

        // 別プロセスにあってよい親の HWND（値で受ける）の子ウィンドウを作る。枠なし。
        [[nodiscard]] static Result<std::unique_ptr<Window>> CreateChild(uint64_t parent_handle, uint32_t width,
                                                                         uint32_t height);

        ~Window();
        Window(const Window&) = delete;
        Window& operator=(const Window&) = delete;

        // ウィンドウが閉じられたら false を返す。
        [[nodiscard]] bool PumpMessages();

        // メッセージが来るか timeout_ms たつまで待ってから処理する。子ウィンドウのスレッドの本体。
        // 閉じられた、または親ごと消えたときは false。
        [[nodiscard]] bool WaitAndPump(uint32_t timeout_ms);

        // 子ウィンドウの大きさを変える。別のスレッドからも呼べる（待たずに投げる）。ウィンドウが消えていても害は無いよう、
        // オブジェクトではなく HWND を受ける。
        static void SetChildClientSize(HWND__* handle, uint32_t width, uint32_t height);

        // 日本語入力を有効にするかと、候補の窓の位置を頼む。別のスレッドからも呼べる（待たずに投げる）。
        // 窓を作った直後は、無効。
        static void SetTextInput(HWND__* handle, const TextInputRequest& request);

        void SetEvents(WindowEvents new_events);

        [[nodiscard]] HWND__* GetHandle() const noexcept;
        [[nodiscard]] uint64_t GetHandleValue() const noexcept;
        [[nodiscard]] uint32_t GetWidth() const noexcept;
        [[nodiscard]] uint32_t GetHeight() const noexcept;

      private:
        Window(uint32_t width, uint32_t height);

        static intptr_t __stdcall WindowProcedure(HWND__* handle, uint32_t message, uintptr_t wparam, intptr_t lparam);

        HWND__* handle = nullptr;
        uint32_t width = 0;
        uint32_t height = 0;
        bool closed = false;
        bool is_child = false;
        WindowEvents events;
        WindowTextInput text_input;
    };
}
