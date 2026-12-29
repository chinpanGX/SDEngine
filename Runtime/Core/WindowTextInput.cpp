#include "pch.h"

#include "Core/WindowTextInput.h"

#include <imm.h>

#include "Core/StringConversion.h"

#pragma comment(lib, "imm32.lib")

namespace SDEngine
{
    namespace
    {
        // 頼みを運ぶメッセージ。WPARAM に番号（下位 32 ビット）、高さ（16 ビット）、有効か（1 ビット）を詰める。
        // LPARAM に位置を詰める（下位 32 ビットが x、上位が y）。
        constexpr UINT TEXT_INPUT_REQUEST_MESSAGE = WM_APP + 1;
        constexpr uint32_t HEIGHT_SHIFT = 32;
        constexpr uint32_t ENABLED_SHIFT = 48;
        constexpr uint32_t Y_SHIFT = 32;

        [[nodiscard]] bool IsHighSurrogate(wchar_t unit) noexcept
        {
            return unit >= 0xD800 && unit <= 0xDBFF;
        }

        [[nodiscard]] bool IsLowSurrogate(wchar_t unit) noexcept
        {
            return unit >= 0xDC00 && unit <= 0xDFFF;
        }

        [[nodiscard]] bool IsTargetClause(uint8_t attribute) noexcept
        {
            return attribute == ATTR_TARGET_CONVERTED || attribute == ATTR_TARGET_NOTCONVERTED;
        }

        // UTF-16 の位置を、UTF-8 に直した文字のバイトの位置にする。
        [[nodiscard]] uint32_t ToByteOffset(std::wstring_view text, size_t utf16_offset)
        {
            return static_cast<uint32_t>(ToUtf8(text.substr(0, std::min(utf16_offset, text.size()))).size());
        }

        template <typename Container> void ReadImmString(HIMC context, DWORD kind, Container& out)
        {
            const LONG bytes = ImmGetCompositionStringW(context, kind, nullptr, 0);
            if (bytes <= 0)
            {
                return;
            }
            out.resize(static_cast<size_t>(bytes) / sizeof(typename Container::value_type));
            ImmGetCompositionStringW(context, kind, out.data(), static_cast<DWORD>(bytes));
        }

        [[nodiscard]] CompositionSnapshot ReadFromImm(HWND handle, uint32_t flags)
        {
            CompositionSnapshot snapshot;
            const HIMC context = ImmGetContext(handle);
            if (context == nullptr)
            {
                return snapshot;
            }
            if ((flags & GCS_RESULTSTR) != 0)
            {
                ReadImmString(context, GCS_RESULTSTR, snapshot.result);
            }
            if ((flags & GCS_COMPSTR) != 0)
            {
                ReadImmString(context, GCS_COMPSTR, snapshot.composition);
                ReadImmString(context, GCS_COMPATTR, snapshot.attributes);
                // 位置の読み取りは、下位 16 ビットに値が入る。失敗は負の値。
                const LONG cursor = ImmGetCompositionStringW(context, GCS_CURSORPOS, nullptr, 0);
                snapshot.cursor = cursor < 0 ? 0 : static_cast<int32_t>(cursor & 0xFFFF);
            }
            ImmReleaseContext(handle, context);
            return snapshot;
        }

        void EmitIfConnected(const WindowTextInput::Emit& emit, const InputEvent& event)
        {
            if (emit)
            {
                emit(event);
            }
        }
    }

    void WindowTextInput::DisableIme(HWND__* handle)
    {
        ImmAssociateContextEx(handle, nullptr, 0);
    }

    void WindowTextInput::PostRequest(HWND__* handle, const TextInputRequest& request)
    {
        const uint64_t height = static_cast<uint64_t>(std::clamp(request.caret_height, 0, 0xFFFF));
        const WPARAM wparam = static_cast<WPARAM>(request.generation) | (height << HEIGHT_SHIFT) |
                              (static_cast<uint64_t>(request.ime_enabled ? 1 : 0) << ENABLED_SHIFT);
        const LPARAM lparam =
            static_cast<LPARAM>(static_cast<uint64_t>(static_cast<uint32_t>(request.caret_x)) |
                                (static_cast<uint64_t>(static_cast<uint32_t>(request.caret_y)) << Y_SHIFT));
        PostMessageW(handle, TEXT_INPUT_REQUEST_MESSAGE, wparam, lparam);
    }

    bool WindowTextInput::HandleMessage(HWND__* handle, uint32_t message, uintptr_t wparam, intptr_t lparam,
                                        const Emit& emit, const ReadComposition& read, intptr_t& result)
    {
        result = 0;
        switch (message)
        {
        case WM_CHAR:
            this->HandleCharacter(static_cast<wchar_t>(wparam), emit);
            return true;
        case WM_IME_SETCONTEXT:
            // 変換中の文字は、文字を入力する部品が自分で描く。既定の変換の窓は出さない。
            result =
                DefWindowProcW(handle, message, wparam, lparam & ~static_cast<intptr_t>(ISC_SHOWUICOMPOSITIONWINDOW));
            return true;
        case WM_IME_STARTCOMPOSITION:
            this->composing = true;
            this->PlaceImeWindows(handle);
            return true;
        case WM_IME_COMPOSITION:
            // 既定の処理に渡さない。渡すと、確定した文字が WM_CHAR でもう一度届く。
            this->HandleComposition(handle, static_cast<uint32_t>(lparam), emit, read);
            return true;
        case WM_IME_ENDCOMPOSITION:
            this->EndComposition(emit);
            return true;
        case WM_IME_CHAR:
            // 確定した文字は、WM_IME_COMPOSITION でもう受けた。
            return true;
        case WM_KILLFOCUS:
            this->high_surrogate = 0;
            return false;
        case TEXT_INPUT_REQUEST_MESSAGE:
            this->Apply(
                handle,
                {.ime_enabled = ((static_cast<uint64_t>(wparam) >> ENABLED_SHIFT) & 1) != 0,
                 .caret_x = static_cast<int32_t>(static_cast<uint32_t>(lparam)),
                 .caret_y = static_cast<int32_t>(static_cast<uint32_t>(static_cast<uint64_t>(lparam) >> Y_SHIFT)),
                 .caret_height = static_cast<int32_t>((static_cast<uint64_t>(wparam) >> HEIGHT_SHIFT) & 0xFFFF),
                 .generation = static_cast<uint32_t>(wparam)},
                emit);
            return true;
        default:
            return false;
        }
    }

    void WindowTextInput::HandleCharacter(wchar_t unit, const Emit& emit)
    {
        if (IsHighSurrogate(unit))
        {
            this->high_surrogate = unit;
            return;
        }
        const wchar_t high = std::exchange(this->high_surrogate, wchar_t{0});
        if (IsLowSurrogate(unit))
        {
            if (high != 0)
            {
                const wchar_t pair[] = {high, unit};
                EmitIfConnected(emit, {.type = InputEventType::Text, .text = ToUtf8(std::wstring_view(pair, 2))});
            }
            return;
        }
        // 制御文字（Backspace、Tab、Enter、Escape、Ctrl+英字）は、キーとして扱う。文字にしない。
        if (unit < 0x20 || unit == 0x7F)
        {
            return;
        }
        EmitIfConnected(emit, {.type = InputEventType::Text, .text = ToUtf8(std::wstring_view(&unit, 1))});
    }

    void WindowTextInput::HandleComposition(HWND__* handle, uint32_t flags, const Emit& emit,
                                            const ReadComposition& read)
    {
        // 変換を取り消すと、項目の無いメッセージが届く。
        if (flags == 0)
        {
            EmitIfConnected(emit, {.type = InputEventType::Composition, .generation = this->request.generation});
            return;
        }
        const CompositionSnapshot snapshot = read ? read(flags) : ReadFromImm(handle, flags);
        // 確定を先に積む。1 つのメッセージに、確定と次の変換中の文字の両方が入ることがある。
        if ((flags & GCS_RESULTSTR) != 0 && !snapshot.result.empty())
        {
            EmitIfConnected(emit, {.type = InputEventType::Text,
                                   .text = ToUtf8(snapshot.result),
                                   .generation = this->request.generation});
        }
        if ((flags & GCS_COMPSTR) == 0)
        {
            return;
        }
        const std::wstring_view composition = snapshot.composition;
        const auto attribute_count = static_cast<uint32_t>(snapshot.attributes.size());
        uint32_t target_begin = 0;
        while (target_begin < attribute_count && !IsTargetClause(snapshot.attributes[target_begin]))
        {
            ++target_begin;
        }
        uint32_t target_end = target_begin;
        while (target_end < attribute_count && IsTargetClause(snapshot.attributes[target_end]))
        {
            ++target_end;
        }
        if (target_begin == target_end)
        {
            target_begin = 0;
            target_end = 0;
        }
        EmitIfConnected(
            emit, {.type = InputEventType::Composition,
                   .text = ToUtf8(composition),
                   .composition_cursor = ToByteOffset(composition, static_cast<size_t>(std::max(snapshot.cursor, 0))),
                   .composition_target_begin = ToByteOffset(composition, target_begin),
                   .composition_target_end = ToByteOffset(composition, target_end),
                   .generation = this->request.generation});
    }

    void WindowTextInput::EndComposition(const Emit& emit)
    {
        this->composing = false;
        EmitIfConnected(emit, {.type = InputEventType::Composition, .generation = this->request.generation});
    }

    void WindowTextInput::Apply(HWND__* handle, const TextInputRequest& new_request, const Emit& emit)
    {
        // 番号が変わったら、変換中の文字を捨てる。有効から無効に変わっただけなら、今の形で確定させる。
        const bool cancel = new_request.generation != this->request.generation;
        const bool complete = !cancel && this->request.ime_enabled && !new_request.ime_enabled && this->composing;
        if (cancel || complete)
        {
            // ここで出るメッセージは、この関数の中で届く。そのため、古い番号が付く。
            if (const HIMC context = ImmGetContext(handle); context != nullptr)
            {
                ImmNotifyIME(context, NI_COMPOSITIONSTR, cancel ? CPS_CANCEL : CPS_COMPLETE, 0);
                ImmReleaseContext(handle, context);
            }
            // 日本語入力が終わりを知らせないときも、受け手に変換中の文字を残さない。
            if (this->composing)
            {
                this->EndComposition(emit);
            }
        }
        this->request = new_request;
        ImmAssociateContextEx(handle, nullptr, new_request.ime_enabled ? IACE_DEFAULT : 0);
        if (new_request.ime_enabled)
        {
            this->PlaceImeWindows(handle);
        }
    }

    void WindowTextInput::PlaceImeWindows(HWND__* handle) const
    {
        const HIMC context = ImmGetContext(handle);
        if (context == nullptr)
        {
            return;
        }
        const POINT caret = {this->request.caret_x, this->request.caret_y};
        COMPOSITIONFORM composition = {.dwStyle = CFS_POINT, .ptCurrentPos = caret};
        ImmSetCompositionWindow(context, &composition);
        // 候補の窓が、カーソルの行に重ならないようにする。
        CANDIDATEFORM candidate = {
            .dwIndex = 0,
            .dwStyle = CFS_EXCLUDE,
            .ptCurrentPos = caret,
            .rcArea = {caret.x, caret.y, caret.x + 1, caret.y + std::max(this->request.caret_height, 1)}};
        ImmSetCandidateWindow(context, &candidate);
        ImmReleaseContext(handle, context);
    }
}
