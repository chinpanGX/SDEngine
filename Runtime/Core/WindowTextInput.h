#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "Core/Input.h"

struct HWND__;

namespace SDEngine
{
    // 日本語入力の、変換中と確定の文字。WM_IME_COMPOSITION の lparam にある項目だけが入る。
    struct CompositionSnapshot
    {
        // 確定した文字。
        std::wstring result;
        // 変換中の文字。
        std::wstring composition;
        // 変換中の文字の属性。UTF-16 の 1 単位に 1 つ。
        std::vector<uint8_t> attributes;
        // カーソルの位置。UTF-16 の位置。
        int32_t cursor = 0;
    };

    // 窓が受けた文字と、日本語入力のメッセージを、InputEvent（Text、Composition）にする。
    // 窓 1 つが 1 つ持ち、窓のスレッドだけが使う。
    class WindowTextInput
    {
      public:
        using Emit = std::function<void(const InputEvent& event)>;
        using ReadComposition = std::function<CompositionSnapshot(uint32_t flags)>;

        // 日本語入力を無効にする。窓を作った直後に、窓のスレッドで呼ぶ。
        // 文字を入力する部品が無い間に、キーが日本語入力に取られないようにするため。
        static void DisableIme(HWND__* handle);

        // 頼みを、窓のスレッドに投げる。別のスレッドから呼べる。待たない。ヒープは使わない。
        static void PostRequest(HWND__* handle, const TextInputRequest& request);

        // 文字か日本語入力のメッセージなら真を返し、result に窓の手続きの戻り値を入れる。
        // 偽のときは、呼び側が続きの処理をする。read が空なら、IMM32 から読む。
        [[nodiscard]] bool HandleMessage(HWND__* handle, uint32_t message, uintptr_t wparam, intptr_t lparam,
                                         const Emit& emit, const ReadComposition& read, intptr_t& result);

      private:
        void HandleCharacter(wchar_t unit, const Emit& emit);
        void HandleComposition(HWND__* handle, uint32_t flags, const Emit& emit, const ReadComposition& read);
        void EndComposition(const Emit& emit);
        void Apply(HWND__* handle, const TextInputRequest& request, const Emit& emit);
        void PlaceImeWindows(HWND__* handle) const;

        // 最後に反映した頼み。
        TextInputRequest request;
        // 下位サロゲートを待っている上位サロゲート。無ければ 0。
        wchar_t high_surrogate = 0;
        // WM_IME_STARTCOMPOSITION を受けて、WM_IME_ENDCOMPOSITION をまだ受けていない間は真。
        bool composing = false;
    };
}
