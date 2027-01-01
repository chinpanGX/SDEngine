#include "pch.h"
#include "EditorLink/ParticlePreviewService.h"

#include "Core/Log.h"
#include "EditorLink/Protocol/Messages.h"

namespace SDEngine::EditorLink
{
    namespace
    {
        [[nodiscard]] std::string_view ToText(Scene::ParticlePlayState state)
        {
            switch (state)
            {
            case Scene::ParticlePlayState::Playing:
                return "playing";
            case Scene::ParticlePlayState::Paused:
                return "paused";
            case Scene::ParticlePlayState::Stopped:
                break;
            }
            return "stopped";
        }
    }

    ParticlePreviewService::ParticlePreviewService(SendFunction send_) : send(std::move(send_))
    {
    }

    bool ParticlePreviewService::HandleMessage(const Envelope& envelope)
    {
        if (envelope.type == SetParticlePreviewSpeed::TYPE_NAME)
        {
            if (const auto message = ReadMessage<SetParticlePreviewSpeed>(envelope))
            {
                this->preview.SetSpeed(message->speed);
            }
            else
            {
                LogWarning("[EditorLink] SetParticlePreviewSpeed の本文を読めない");
            }
            return true;
        }
        if (envelope.type != ControlParticlePreview::TYPE_NAME)
        {
            return false;
        }
        const auto message = ReadMessage<ControlParticlePreview>(envelope);
        if (!message)
        {
            LogWarning("[EditorLink] ControlParticlePreview の本文を読めない");
        }
        else if (message->action == "play")
        {
            this->preview.Play();
        }
        else if (message->action == "pause")
        {
            this->preview.Pause();
        }
        else if (message->action == "restart")
        {
            this->preview.Restart();
        }
        else if (message->action == "stop")
        {
            this->preview.Stop();
        }
        else
        {
            LogWarning(std::format("[EditorLink] ControlParticlePreview の action を知らない: {}", message->action));
        }
        return true;
    }

    void ParticlePreviewService::Update(Scene::Scene& scene, std::span<const Guid> selection, bool is_stopped,
                                        Clock::time_point now, std::optional<float> fixed_delta_seconds)
    {
        const float elapsed = this->last_update ? std::chrono::duration<float>(now - *this->last_update).count() : 0.0f;
        this->last_update = now;
        this->preview.Update(scene, selection, is_stopped, fixed_delta_seconds.value_or(std::max(elapsed, 0.0f)));

        const State state{.is_active = this->preview.IsActive(),
                          .play_state = this->preview.GetPlayState(),
                          .speed = this->preview.GetSpeed()};
        const float time = this->preview.GetTime();
        if (state == this->sent_state)
        {
            const bool is_due = !this->last_sent || now - *this->last_sent >= MIN_INTERVAL;
            if (time == this->sent_time || !is_due)
            {
                return;
            }
        }
        this->sent_state = state;
        this->sent_time = time;
        this->last_sent = now;
        this->send(MakeEnvelope(ParticlePreviewState{.is_active = state.is_active,
                                                     .play_state = std::string(ToText(state.play_state)),
                                                     .time = time,
                                                     .speed = state.speed}));
    }
}
