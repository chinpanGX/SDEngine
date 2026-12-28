#include "pch.h"
#include "Scene/PlayController.h"

namespace SDEngine::Scene
{
    void PlayController::SetState(PlayState new_state)
    {
        this->state = new_state;
        // 出していないコマ送りは、Paused のままのときだけ意味がある。
        this->step_requested = false;
        if (new_state == PlayState::Stopped)
        {
            this->restart_pending = true;
        }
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
        FrameAdvance advance;
        advance.restarts_play = this->restart_pending;
        this->restart_pending = false;
        switch (this->state)
        {
        case PlayState::Playing:
            advance.run_play_only = true;
            break;
        case PlayState::Paused:
            if (this->step_requested)
            {
                this->step_requested = false;
                advance.run_play_only = true;
                advance.is_step = true;
            }
            break;
        case PlayState::Stopped:
            break;
        }
        return advance;
    }
}
