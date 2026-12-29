#include "pch.h"

#include "EditorLink/ViewCameraService.h"

#include "Core/Log.h"

namespace SDEngine::EditorLink
{
    namespace
    {
        Quaternion ToQuaternion(const Float4& value)
        {
            return {value.x, value.y, value.z, value.w};
        }

        GameViewOptions ParseGameViewOptions(const SetViewOptions& message)
        {
            using namespace RenderPipeline;
            GameViewOptions options;
            options.show_stats = message.show_stats;
            for (size_t i = 0; i < GAME_VIEW_ASPECTS.size(); ++i)
            {
                const GameViewAspectInfo& info = GAME_VIEW_ASPECTS[i];
                if (info.num != 0 && message.aspect == std::format("{}:{}", info.num, info.den))
                {
                    options.aspect = static_cast<GameViewAspect>(i);
                }
            }
            for (size_t i = 1; i < GAME_VIEW_RESOLUTIONS.size(); ++i)
            {
                const GameViewResolutionInfo& info = GAME_VIEW_RESOLUTIONS[i];
                if (message.resolution.width == static_cast<int32_t>(info.width) &&
                    message.resolution.height == static_cast<int32_t>(info.height))
                {
                    options.resolution = static_cast<GameViewResolution>(i);
                }
            }
            return options;
        }
    }

    ViewCameraService::ViewCameraService(ViewCameraServiceOptions options, SendFunction send,
                                         SelectionBoundsFunction selection_bounds)
        : options(options), send(std::move(send)), selection_bounds(std::move(selection_bounds)),
          injector({.test_mode = options.test_mode}, this->queue),
          game_injector({.test_mode = options.test_mode}, this->game_queue)
    {
        this->drained.reserve(256);
        this->game_drained.reserve(256);
    }

    void ViewCameraService::Emit(const Envelope& envelope) const
    {
        if (this->send)
        {
            this->send(envelope);
        }
    }

    bool ViewCameraService::HandleMessage(const Envelope& envelope)
    {
        if (envelope.type == InjectInput::TYPE_NAME)
        {
            const auto message = ReadMessage<InjectInput>(envelope);
            if (!message)
            {
                LogWarning("[EditorLink] InjectInput の本文を読めない");
                return true;
            }
            if (message->view_id == GAME_VIEW_ID)
            {
                // Game View の入力は、再生中の入力に行く。Scene View
                // のカメラとショートカットには渡さない。テストモードでなければ、InputInjector が断る。
                this->game_injector.Apply(*message);
            }
            else if (message->view_id == SCENE_VIEW_ID && this->injector.Apply(*message))
            {
                // 続けて届く QueryViewCamera が、この入力を反映した値を返すように、すぐ処理する。
                this->DrainInput();
            }
            return true;
        }
        if (envelope.type == SetViewOptions::TYPE_NAME)
        {
            const auto message = ReadMessage<SetViewOptions>(envelope);
            if (!message)
            {
                LogWarning("[EditorLink] SetViewOptions の本文を読めない");
                return true;
            }
            if (message->view_id == SCENE_VIEW_ID)
            {
                // 本文の値で、そのビューの設定を丸ごと置き換える。
                this->camera.SetSpeed(message->camera_speed);
                this->view_options.Apply(*message, this->debug_view_settings);
            }
            else if (message->view_id == GAME_VIEW_ID)
            {
                this->game_view_options = ParseGameViewOptions(*message);
            }
            return true;
        }
        if (envelope.type == SetViewCamera::TYPE_NAME)
        {
            const auto message = ReadMessage<SetViewCamera>(envelope);
            if (!message)
            {
                LogWarning("[EditorLink] SetViewCamera の本文を読めない");
                return true;
            }
            if (message->view_id == SCENE_VIEW_ID)
            {
                this->camera.SetCamera(
                    {message->position.x, message->position.y, message->position.z},
                    {message->rotation.x, message->rotation.y, message->rotation.z, message->rotation.w},
                    message->distance, message->speed);
            }
            return true;
        }
        if (envelope.type == FocusSelection::TYPE_NAME)
        {
            const auto message = ReadMessage<FocusSelection>(envelope);
            if (message && message->view_id == SCENE_VIEW_ID && this->selection_bounds)
            {
                this->camera.FocusOn(this->selection_bounds());
            }
            return true;
        }
        if (envelope.type == QueryViewCamera::TYPE_NAME)
        {
            this->DrainInput();
            Envelope response = MakeEnvelope(this->AnswerQuery());
            response.corr = envelope.corr;
            response.ok = true;
            this->Emit(response);
            return true;
        }
        return false;
    }

    QueryViewCameraResult ViewCameraService::AnswerQuery() const
    {
        QueryViewCameraResult result;
        result.position = ToVector3(this->camera.GetPosition());
        result.rotation = ToQuaternion(this->camera.GetRotation());
        result.speed = this->camera.GetSpeed();
        result.pivot = ToVector3(this->camera.GetPivot());
        result.distance = this->camera.GetDistance();
        result.yaw = this->camera.GetYawDegrees();
        result.pitch = this->camera.GetPitchDegrees();
        return result;
    }

    std::span<const InputEvent> ViewCameraService::DrainGameInput()
    {
        this->game_queue.DrainInto(this->game_drained);
        return this->game_drained;
    }

    void ViewCameraService::DrainInput()
    {
        this->queue.DrainInto(this->drained);
        for (const InputEvent& event : this->drained)
        {
            // フォーカスの入力は、Game View の入力が使う。Scene View
            // は、フォーカスを失ったことを Reset で受けるので、ここでは捨てる。
            if (event.type == InputEventType::FocusGained || event.type == InputEventType::FocusLost)
            {
                continue;
            }
            // くり返しのキーと文字は、文字を入力する部品のためのもの。Scene View の操作は、1 回目のキーだけを使う。
            if (event.type == InputEventType::KeyRepeat || event.type == InputEventType::Text ||
                event.type == InputEventType::Composition)
            {
                continue;
            }
            if (this->input_observer)
            {
                this->input_observer(event);
            }
            // ショートカットは、カメラに渡さず、Shortcut
            // としてエディタに返す（右ドラッグ中のカメラのキーは返さない）。
            if (this->shortcut_filter.Classify(event) == KeyRole::Shortcut)
            {
                this->Emit(MakeEnvelope(
                    Shortcut{.view_id = SCENE_VIEW_ID, .chord = std::string(ShortcutFilter::ChordOf(event))}));
                continue;
            }
            this->camera.HandleInput(event);
        }
    }

    void ViewCameraService::Update(float delta_seconds, Clock::time_point now)
    {
        this->DrainInput();
        if (!this->options.test_mode)
        {
            this->camera.Update(delta_seconds);
        }
        this->SendViewCameraIfChanged(now);
        this->SendRenderModeIfChanged();
    }

    void ViewCameraService::SendViewCameraIfChanged(Clock::time_point now)
    {
        if (this->camera.GetRevision() == this->sent_revision)
        {
            return;
        }
        if (this->has_sent && now - this->last_sent < SEND_INTERVAL)
        {
            return;
        }
        this->sent_revision = this->camera.GetRevision();
        this->last_sent = now;
        this->has_sent = true;
        this->Emit(MakeEnvelope(ViewCamera{.view_id = SCENE_VIEW_ID,
                                           .pivot = ToVector3(this->camera.GetPivot()),
                                           .rotation = ToQuaternion(this->camera.GetRotation()),
                                           .distance = this->camera.GetDistance(),
                                           .speed = this->camera.GetSpeed()}));
    }

    void ViewCameraService::SendRenderModeIfChanged()
    {
        if (this->debug_view_settings.GetRevision() == this->sent_render_mode_revision)
        {
            return;
        }
        this->sent_render_mode_revision = this->debug_view_settings.GetRevision();
        this->Emit(MakeEnvelope(RenderModeChanged{
            .view_id = SCENE_VIEW_ID,
            .render_mode = {.draw_mode = this->debug_view_settings.GetDrawMode(SCENE_VIEW_ID),
                            .debug_view_mode = this->debug_view_settings.GetDebugViewMode(SCENE_VIEW_ID)}}));
    }
}
