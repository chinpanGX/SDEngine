#include "pch.h"

#include "EditorLink/ShortcutFilter.h"

namespace SDEngine::EditorLink
{
    namespace
    {
        constexpr int32_t KEY_F2 = 0x71;     // VK_F2
        constexpr int32_t KEY_DELETE = 0x2E; // VK_DELETE

        bool IsCameraKey(int32_t key) noexcept
        {
            return key == 'W' || key == 'A' || key == 'S' || key == 'D' || key == 'Q' || key == 'E';
        }
    }

    std::string_view ShortcutFilter::ChordOf(const InputEvent& event) noexcept
    {
        if (event.type != InputEventType::KeyDown || event.shift || event.alt)
        {
            return {};
        }
        if (event.ctrl)
        {
            switch (event.key)
            {
            case 'D':
                return "Ctrl+D";
            case 'Z':
                return "Ctrl+Z";
            case 'Y':
                return "Ctrl+Y";
            case 'S':
                return "Ctrl+S";
            default:
                return {};
            }
        }
        switch (event.key)
        {
        case 'Q':
            return "Q";
        case 'W':
            return "W";
        case 'E':
            return "E";
        case 'R':
            return "R";
        case 'F':
            return "F";
        case KEY_F2:
            return "F2";
        case KEY_DELETE:
            return "Delete";
        default:
            return {};
        }
    }

    KeyRole ShortcutFilter::Classify(const InputEvent& event) noexcept
    {
        switch (event.type)
        {
        case InputEventType::MouseDown:
            if (event.button == MouseButton::Right)
            {
                this->right_dragging = true;
            }
            return KeyRole::None;
        case InputEventType::MouseUp:
            if (event.button == MouseButton::Right)
            {
                this->right_dragging = false;
            }
            return KeyRole::None;
        case InputEventType::Reset:
            this->right_dragging = false;
            return KeyRole::None;
        case InputEventType::KeyDown:
            break;
        default:
            return KeyRole::None;
        }

        const bool modified = event.ctrl || event.shift || event.alt;
        if (this->right_dragging && !modified && IsCameraKey(event.key))
        {
            return KeyRole::Camera;
        }
        if (ChordOf(event).empty())
        {
            return KeyRole::None;
        }
        // 右ドラッグ中は、修飾キーの無いキーをショートカットにしない（R、F などもカメラの操作の途中の入力）。
        if (this->right_dragging && !event.ctrl)
        {
            return KeyRole::None;
        }
        return KeyRole::Shortcut;
    }
}
