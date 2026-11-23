#include "pch.h"
#include "EditorLink/PlayValuesSender.h"

#include "EditorLink/Protocol/Messages.h"

namespace SDEngine::EditorLink
{
    PlayValuesSender::PlayValuesSender(SendFunction send_function) : send(std::move(send_function))
    {
    }

    bool PlayValuesSender::Update(Clock::time_point now, const Guid& entity, float time)
    {
        if (this->last_value && *this->last_value == time)
        {
            return false;
        }
        if (this->last_sent && now - *this->last_sent < MIN_INTERVAL)
        {
            return false;
        }
        this->last_sent = now;
        this->last_value = time;
        this->send(MakeEnvelope(PlayValues{.values = {{.entity = entity.ToString(),
                                                       .component = "TimeOfDay",
                                                       .field = "time",
                                                       .value = nlohmann::json(time)}}}));
        return true;
    }

    void PlayValuesSender::Reset()
    {
        this->last_sent.reset();
        this->last_value.reset();
    }
}
