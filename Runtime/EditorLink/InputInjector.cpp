#include "pch.h"

#include "EditorLink/InputInjector.h"

#include "Core/Log.h"

namespace SDEngine::EditorLink
{
    namespace
    {
        InputEventType ToType(InputEventKind kind)
        {
            switch (kind)
            {
            case InputEventKind::KeyDown:
                return InputEventType::KeyDown;
            case InputEventKind::KeyUp:
                return InputEventType::KeyUp;
            case InputEventKind::MouseDown:
                return InputEventType::MouseDown;
            case InputEventKind::MouseUp:
                return InputEventType::MouseUp;
            case InputEventKind::MouseMove:
                return InputEventType::MouseMove;
            case InputEventKind::MouseWheel:
                return InputEventType::MouseWheel;
            case InputEventKind::Advance:
                return InputEventType::Advance;
            case InputEventKind::Reset:
                break;
            }
            return InputEventType::Reset;
        }

        MouseButton ToButton(InputMouseButton button)
        {
            switch (button)
            {
            case InputMouseButton::Right:
                return MouseButton::Right;
            case InputMouseButton::Middle:
                return MouseButton::Middle;
            case InputMouseButton::Left:
                break;
            }
            return MouseButton::Left;
        }
    }

    InputEvent InputInjector::ToInputEvent(const InputEventMessage& message)
    {
        return {.type = ToType(message.kind),
                .button = ToButton(message.button),
                .key = message.key,
                .x = message.x,
                .y = message.y,
                .wheel = message.wheel,
                .seconds = message.seconds,
                .ctrl = message.ctrl,
                .shift = message.shift,
                .alt = message.alt};
    }

    bool InputInjector::Apply(const InjectInput& message)
    {
        if (!this->options.test_mode)
        {
            LogWarning("[EditorLink] InjectInput は --test-mode のときだけ受け付ける（拒否した）");
            return false;
        }
        for (const InputEventMessage& event : message.events)
        {
            this->queue.Push(ToInputEvent(event));
        }
        return true;
    }
}
