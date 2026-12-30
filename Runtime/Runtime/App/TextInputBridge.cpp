#include "Runtime/App/TextInputBridge.h"

#include <format>

#include "Core/Log.h"
#include "Core/Window.h"

namespace SDEngine::App
{
    HWND__* ChooseTextInputWindow(bool is_player, HWND__* player_window, HWND__* game_view_window) noexcept
    {
        // エディタから起動したときの最上位の窓は、見せない。Game View が無ければ、どの窓にも渡さない。
        return is_player ? player_window : game_view_window;
    }

    void UpdateTextInput(TextInputBridge& bridge, HWND__* window, TextInputRequest request, bool overlay_has_keyboard)
    {
        if (window == nullptr)
        {
            // 次に窓が出来たときに、頼みが同じでも送り直す。
            bridge.window = nullptr;
            return;
        }
        if (overlay_has_keyboard)
        {
            request.ime_enabled = false;
        }
        const bool is_new_window = window != bridge.window;
        if (!is_new_window && request == bridge.request)
        {
            return;
        }
        Window::SetTextInput(window, request);
        bridge.window = window;
        bridge.request = request;
        if (is_new_window)
        {
            LogInfo("[Input] 文字の入力の頼みを新しい窓に渡した");
        }
    }

    void LogTextEvents(std::span<const InputEvent> events)
    {
        for (const InputEvent& event : events)
        {
            if (event.type == InputEventType::Text)
            {
                LogInfo(std::format("[Input] text: {}", std::string_view(event.text)));
            }
        }
    }
} // namespace SDEngine::App
