#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string_view>

#include "Core/Input.h"
#include "Core/Result.h"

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

    // 子ウィンドウが受けた入力。ウィンドウを作ったスレッドから呼ばれる。
    struct ChildWindowEvents
    {
        // クリックかキーを受けたとき（true）と、フォーカスを失ったとき（false）。
        std::function<void(bool focused)> on_focus;
        // chord は Ctrl+Z の形。
        std::function<void(std::string_view chord)> on_shortcut;
        // 修飾キーの状態の取り方。空のときは
        // GetKeyState（実際のキーボードの状態）を使う。テストが、実際のキーを押さずに WM_KEYDOWN だけで Ctrl+Z
        // を起こすために、差し替えられる（テスト用の設定のときだけ、呼び側が設定する）。
        std::function<ModifierKeys()> get_modifiers;
        // テスト用の入口。WM_COPYDATA（dwData が
        // TEST_INPUT_COPYDATA_ID）の文字列を渡す。呼び側が、テスト用の設定のときだけ設定する。
        // 実際のカーソルやドラッグを使わずに、別プロセスのテストが入力を起こすため。
        std::function<void(std::string_view payload)> on_test_input;
        // マウスとキーの入力（カメラ操作。FR-SV-03）。座標は子ウィンドウの画素。修飾キーは get_modifiers（無ければ
        // GetKeyState）の値。
        std::function<void(const InputEvent& event)> on_input;
    };

    // ChildWindowEvents::on_test_input に渡す WM_COPYDATA の dwData（"SDTI"）。
    inline constexpr uintptr_t TEST_INPUT_COPYDATA_ID = 0x49544453;

    // Win32 のウィンドウ。W 版の API で作る（D-ENG-43。A 版では WM_CHAR が ANSI になり、日本語の入力が壊れる）。
    // 作ったスレッドで PumpMessages を呼び、壊すのも同じスレッド（DestroyWindow は作ったスレッドでしか使えない）。
    // 最上位のウィンドウはメインスレッドで作る（D-ENG-51）。子ウィンドウは専用のウィンドウスレッドで作る。
    class Window
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<Window>> Create(std::string_view title, uint32_t width,
                                                                    uint32_t height, bool visible = true);

        // 別プロセスにあってよい親の HWND（値で受ける。D-EDT-04 の注記）の子ウィンドウを作る（FR-SV-01）。枠なし。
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

        void SetChildEvents(ChildWindowEvents events);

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
        ChildWindowEvents child_events;
    };
}
