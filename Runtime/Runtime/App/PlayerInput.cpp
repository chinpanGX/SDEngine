#include "Runtime/App/PlayerInput.h"

#include <span>

#include <windows.h>

namespace SDEngine::App
{
    void ConnectPlayerInput(Window& window, InputCollector& collector)
    {
        // 窓のメッセージの処理と、入力を使うシステムは、同じスレッドで順に動く。そのため、キューを通さずに直に渡す。
        const auto collect = [&collector](const InputEvent& event) {
            collector.Collect(std::span<const InputEvent>(&event, 1));
        };
        window.SetEvents({.on_focus =
                              [collect](bool focused) {
                                  collect({.type = focused ? InputEventType::FocusGained : InputEventType::FocusLost});
                              },
                          .on_input = collect});
        // 窓を出したときのフォーカスの知らせは、つなぐ前に済んでいる。ここで渡さないと、利用者が窓をクリックするまで
        // 入力が読めない。
        if (GetFocus() == window.GetHandle())
        {
            collect({.type = InputEventType::FocusGained});
        }
    }
} // namespace SDEngine::App
