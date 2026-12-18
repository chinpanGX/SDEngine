#include "pch.h"
#include "Core/InputCollector.h"

#include <cmath>

namespace SDEngine
{
    void InputCollector::Collect(std::span<const InputEvent> events) noexcept
    {
        for (const InputEvent& event : events)
        {
            switch (event.type)
            {
            case InputEventType::KeyDown:
                this->Press(event.key);
                break;
            case InputEventType::KeyUp:
                this->Release(event.key);
                break;
            case InputEventType::MouseDown:
                if (event.button == MouseButton::Right)
                {
                    this->frame.right_button = true;
                }
                this->Press(MouseButtonKey(event.button));
                break;
            case InputEventType::MouseUp:
                if (event.button == MouseButton::Right)
                {
                    this->frame.right_button = false;
                }
                this->Release(MouseButtonKey(event.button));
                break;
            case InputEventType::MouseMove:
                if (this->has_position)
                {
                    this->frame.mouse_delta.x += static_cast<int32_t>(std::lround(event.x - this->last_position.x));
                    this->frame.mouse_delta.y += static_cast<int32_t>(std::lround(event.y - this->last_position.y));
                }
                this->last_position = {event.x, event.y};
                this->frame.mouse_position = this->last_position;
                this->has_position = true;
                break;
            case InputEventType::MouseWheel:
                this->frame.wheel_steps += event.wheel;
                break;
            case InputEventType::FocusGained:
                this->frame.has_focus = true;
                break;
            case InputEventType::FocusLost:
                this->frame.has_focus = false;
                this->ReleaseAll();
                break;
            case InputEventType::Reset:
                this->ReleaseAll();
                break;
            case InputEventType::Advance:
                // カメラの時間を進めるテスト用の入力。再生中の入力には関係しない。
                break;
            }
        }
    }

    InputFrame InputCollector::TakeFrame() noexcept
    {
        const InputFrame result = this->frame;
        this->frame.pressed.Clear();
        this->frame.released.Clear();
        this->frame.mouse_delta = {};
        this->frame.wheel_steps = 0.0f;
        return result;
    }

    void InputCollector::Press(int32_t key) noexcept
    {
        // 押したままのくり返し（オートリピート）は、押した瞬間に数えない。
        if (!this->frame.down.Test(key))
        {
            this->frame.pressed.Set(key, true);
        }
        this->frame.down.Set(key, true);
    }

    void InputCollector::Release(int32_t key) noexcept
    {
        if (this->frame.down.Test(key))
        {
            this->frame.released.Set(key, true);
        }
        this->frame.down.Set(key, false);
    }

    void InputCollector::ReleaseAll() noexcept
    {
        this->frame.down.Clear();
        this->frame.right_button = false;
        this->has_position = false;
    }
}
