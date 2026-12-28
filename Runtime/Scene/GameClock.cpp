#include "pch.h"
#include "Scene/GameClock.h"

namespace SDEngine::Scene
{
    FrameTime GameClock::Advance(float raw_delta_seconds)
    {
        return FrameTime{raw_delta_seconds * this->time_scale, this->frame_index++, raw_delta_seconds};
    }

    void GameClock::SetTimeScale(float new_time_scale)
    {
        this->time_scale = new_time_scale;
    }

    float GameClock::GetTimeScale() const
    {
        return this->time_scale;
    }
}
