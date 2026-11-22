#include "pch.h"
#include "Scene/PlayController.h"

namespace SDEngine::Scene
{
    void PlayController::SetState(PlayState new_state)
    {
        this->state = new_state;
        // 出していないコマ送りは、Paused のままのときだけ意味がある。
        this->step_requested = false;
    }

    PlayState PlayController::GetState() const
    {
        return this->state;
    }

    void PlayController::RequestStep()
    {
        if (this->state == PlayState::Paused)
        {
            this->step_requested = true;
        }
    }

    FrameAdvance PlayController::BeginFrame()
    {
        switch (this->state)
        {
        case PlayState::Playing:
            return {.run_play_only = true, .is_step = false};
        case PlayState::Paused:
            if (this->step_requested)
            {
                this->step_requested = false;
                return {.run_play_only = true, .is_step = true};
            }
            return {};
        case PlayState::Stopped:
            break;
        }
        return {};
    }
}
