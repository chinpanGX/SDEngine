#pragma once

#include <cstdint>
#include <memory>
#include <string_view>

#include "Core/Result.h"

struct HWND__;

namespace SDEngine
{
    // Win32 のウィンドウ。W 版の API で作る（D-ENG-43。A 版では WM_CHAR が ANSI になり、日本語の入力が壊れる）。
    // メインスレッドで作り、同じスレッドで PumpMessages を呼ぶ（D-ENG-51）。
    // 大きさは作ったときのまま変えない（スワップチェーンの作り直しは、まだ作らないため）。
    class Window
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<Window>> Create(std::string_view title, uint32_t width,
                                                                    uint32_t height);

        ~Window();
        Window(const Window&) = delete;
        Window& operator=(const Window&) = delete;

        // ウィンドウが閉じられたら false を返す。
        [[nodiscard]] bool PumpMessages();

        [[nodiscard]] HWND__* GetHandle() const noexcept;
        [[nodiscard]] uint32_t GetWidth() const noexcept;
        [[nodiscard]] uint32_t GetHeight() const noexcept;

      private:
        Window(uint32_t width, uint32_t height);

        static intptr_t __stdcall WindowProcedure(HWND__* handle, uint32_t message, uintptr_t wparam, intptr_t lparam);

        HWND__* handle = nullptr;
        uint32_t width = 0;
        uint32_t height = 0;
        bool closed = false;
    };
}
