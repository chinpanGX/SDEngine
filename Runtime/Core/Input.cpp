#include "pch.h"

#include "Core/Input.h"

namespace SDEngine
{
    void InputQueue::Push(const InputEvent& event)
    {
        const std::lock_guard lock(this->mutex);
        this->pending.push_back(event);
    }

    void InputQueue::DrainInto(std::vector<InputEvent>& out)
    {
        out.clear();
        const std::lock_guard lock(this->mutex);
        out.swap(this->pending);
    }

    std::vector<InputEvent> InputQueue::Drain()
    {
        std::vector<InputEvent> result;
        this->DrainInto(result);
        return result;
    }
}
