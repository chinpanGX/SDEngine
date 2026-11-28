#include "pch.h"

#include "EditorLink/GizmoInput.h"

#include <imgui.h>

namespace SDEngine::EditorLink
{
    namespace
    {
        // Windows の仮想キーコードの Esc。
        constexpr int32_t KEY_ESCAPE = 0x1B;
        constexpr size_t MAX_PENDING_INPUT = 4096;
    }

    void GizmoInput::HandleInput(const InputEvent& event)
    {
        switch (event.type)
        {
        case InputEventType::MouseMove:
        case InputEventType::MouseDown:
        case InputEventType::MouseUp:
        case InputEventType::KeyDown:
        case InputEventType::KeyUp:
        case InputEventType::Reset:
            break;
        default:
            return;
        }
        if (this->pending_input.size() >= MAX_PENDING_INPUT)
        {
            // ImGui のフレームが来ない（描かない）あいだにたまり続けないように、古いものを捨てる。
            this->pending_input.clear();
        }
        this->pending_input.push_back(event);
    }

    void GizmoInput::BeforeFrame(bool dragging, bool& ctrl_down)
    {
        ImGuiIO& io = ImGui::GetIO();
        if (this->force_release)
        {
            // 取りやめたドラッグを、ImGuizmo の側でも終える。
            io.AddMouseButtonEvent(0, false);
            this->left_down_fed = false;
            this->force_release = false;
        }
        for (const InputEvent& event : this->pending_input)
        {
            // Ctrl の状態は、その入力の時点のもの（Reset は、押している状態をすべて捨てる）。
            ctrl_down = event.type != InputEventType::Reset && event.ctrl;
            switch (event.type)
            {
            case InputEventType::MouseMove:
                io.AddMousePosEvent(event.x, event.y);
                break;
            case InputEventType::MouseDown:
                if (event.button == MouseButton::Left && !event.alt)
                {
                    io.AddMousePosEvent(event.x, event.y);
                    io.AddMouseButtonEvent(0, true);
                    this->left_down_fed = true;
                }
                break;
            case InputEventType::MouseUp:
                if (event.button == MouseButton::Left && this->left_down_fed)
                {
                    io.AddMousePosEvent(event.x, event.y);
                    io.AddMouseButtonEvent(0, false);
                    this->left_down_fed = false;
                }
                break;
            case InputEventType::KeyDown:
                if (event.key == KEY_ESCAPE && dragging)
                {
                    this->cancel_requested = true;
                }
                break;
            case InputEventType::Reset:
                // フォーカスを失った。押したままのボタンを離し、ドラッグ中なら取りやめる。
                if (this->left_down_fed)
                {
                    io.AddMouseButtonEvent(0, false);
                    this->left_down_fed = false;
                }
                if (dragging)
                {
                    this->cancel_requested = true;
                }
                break;
            default:
                break;
            }
        }
        this->pending_input.clear();
    }
}
