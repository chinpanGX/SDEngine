#include "pch.h"
#include "EditorLink/AnimatorStateService.h"

#include "Asset/AnimatorControllerFile.h"
#include "Asset/AssetGuid.h"
#include "Core/Guid.h"
#include "Scene/Animation/AnimatorControl.h"
#include "Scene/Animation/AnimatorControllerPlayback.h"
#include "Scene/PlayController.h"
#include "Scene/Scene.h"
#include "Scene/SceneHolder.h"

namespace SDEngine::EditorLink
{
    namespace
    {
        using Asset::AnimatorControllerDesc;
        using Asset::AnimatorParameterType;

        // 番号の並びが Controller と合わないとき（コードで組んだ Controller など）は 0。
        int64_t IdAt(const std::vector<int64_t>& ids, size_t count, size_t index)
        {
            return ids.size() == count && index < count ? ids[index] : 0;
        }

        int64_t StateId(const AnimatorControllerDesc& controller, int32_t state)
        {
            return state < 0 ? 0 : IdAt(controller.ids.states, controller.states.size(), static_cast<size_t>(state));
        }

        // 割り込んだ遷移は、今の状態の遷移とは限らない。そのため、全部の並びから探す。
        int64_t TransitionId(const AnimatorControllerDesc& controller, const Asset::AnimatorTransitionDesc* transition)
        {
            if (transition == nullptr)
            {
                return 0;
            }
            const auto find = [transition](const std::vector<Asset::AnimatorTransitionDesc>& transitions,
                                           const std::vector<int64_t>& ids) -> std::optional<int64_t> {
                for (size_t i = 0; i < transitions.size(); ++i)
                {
                    if (&transitions[i] == transition)
                    {
                        return IdAt(ids, transitions.size(), i);
                    }
                }
                return std::nullopt;
            };
            if (const auto id = find(controller.any_state_transitions, controller.ids.any_state_transitions))
            {
                return *id;
            }
            if (controller.ids.state_transitions.size() != controller.states.size())
            {
                return 0;
            }
            for (size_t state = 0; state < controller.states.size(); ++state)
            {
                if (const auto id = find(controller.states[state].transitions, controller.ids.state_transitions[state]))
                {
                    return *id;
                }
            }
            return 0;
        }

        nlohmann::json ToJson(AnimatorParameterType type, const Scene::AnimatorParameterValue& value)
        {
            switch (type)
            {
            case AnimatorParameterType::Float:
                // NaN は自分と等しくないので、そのまま入れると、毎回「前と違う」になる。
                return std::isfinite(value.float_value) ? nlohmann::json(value.float_value) : nlohmann::json(nullptr);
            case AnimatorParameterType::Int:
                return nlohmann::json(value.int_value);
            default:
                return nlohmann::json(value.bool_value);
            }
        }

        void Fill(AnimatorStateChanged& message, const Scene::AnimatorControllerPlayback& playback)
        {
            const AnimatorControllerDesc& controller = *playback.controller;
            const Scene::AnimatorStateMachineOutput& output = playback.machine.GetOutput();
            message.controller = Asset::AssetGuid(playback.controller_ref.guid).ToString();
            message.current_state = StateId(controller, output.current.state);
            message.current_progress = static_cast<float>(output.current.progress);
            if (output.next)
            {
                message.next_state = StateId(controller, output.next->state);
                message.next_progress = static_cast<float>(output.next->progress);
            }
            message.transition = TransitionId(controller, playback.machine.GetActiveTransition());
            message.weight = output.weight;
            const auto values = playback.machine.GetParameters();
            const size_t count = std::min(values.size(), controller.parameters.size());
            message.parameters.reserve(count);
            for (size_t i = 0; i < count; ++i)
            {
                message.parameters.push_back({.name = controller.parameters[i].name,
                                              .value = ToJson(controller.parameters[i].type, values[i])});
            }
        }

        std::optional<float> ReadFloat(const nlohmann::json& value)
        {
            if (!value.is_number())
            {
                return std::nullopt;
            }
            const double number = value.get<double>();
            if (!std::isfinite(number) || std::abs(number) > static_cast<double>(std::numeric_limits<float>::max()))
            {
                return std::nullopt;
            }
            return static_cast<float>(number);
        }

        // 小数の形（2.0 も）は受けない。エディタが整数に直してから送る決まりのため。
        std::optional<int32_t> ReadInt(const nlohmann::json& value)
        {
            if (!value.is_number_integer())
            {
                return std::nullopt;
            }
            if (value.is_number_unsigned())
            {
                const uint64_t number = value.get<uint64_t>();
                return number <= static_cast<uint64_t>(std::numeric_limits<int32_t>::max())
                           ? std::optional<int32_t>(static_cast<int32_t>(number))
                           : std::nullopt;
            }
            const int64_t number = value.get<int64_t>();
            return number >= std::numeric_limits<int32_t>::min() && number <= std::numeric_limits<int32_t>::max()
                       ? std::optional<int32_t>(static_cast<int32_t>(number))
                       : std::nullopt;
        }
    }

    AnimatorStateService::AnimatorStateService(SendFunction send_, Scene::SceneHolder& scene_holder_,
                                               const Scene::PlayController& play_controller_)
        : send(std::move(send_)), scene_holder(&scene_holder_), play_controller(&play_controller_)
    {
    }

    bool AnimatorStateService::HandleMessage(const Envelope& envelope)
    {
        if (envelope.type == SubscribeAnimatorState::TYPE_NAME)
        {
            if (auto message = ReadMessage<SubscribeAnimatorState>(envelope))
            {
                this->subscribed = std::move(message->entity);
                // 同じエンティティでも忘れる。エディタは、対象を替えると受けた値を捨てる。一時停止中は値が
                // 変わらないので、忘れないと、パネルが空のまま残る。
                this->last_sent.reset();
                this->last_sent_time.reset();
            }
            return true;
        }
        if (envelope.type == SetAnimatorParameter::TYPE_NAME)
        {
            if (const auto message = ReadMessage<SetAnimatorParameter>(envelope))
            {
                this->WriteParameter(*message);
            }
            return true;
        }
        return false;
    }

    void AnimatorStateService::Update(Clock::time_point now)
    {
        if (this->subscribed.empty())
        {
            return;
        }
        if (this->play_controller->GetState() == Scene::PlayState::Stopped)
        {
            // 次の再生の初めの値を、前と同じでも送るため。
            this->last_sent.reset();
            this->last_sent_time.reset();
            return;
        }
        if (this->last_sent_time && now - *this->last_sent_time < MIN_INTERVAL)
        {
            return;
        }
        AnimatorStateChanged message{.entity = this->subscribed};
        if (const Scene::AnimatorControllerPlayback* playback = this->FindPlayback(this->subscribed))
        {
            Fill(message, *playback);
        }
        if (this->last_sent && *this->last_sent == message)
        {
            return;
        }
        this->send(MakeEnvelope(message));
        this->last_sent = std::move(message);
        this->last_sent_time = now;
    }

    Scene::AnimatorControllerPlayback* AnimatorStateService::FindPlayback(std::string_view entity_text) const
    {
        const auto guid = Guid::Parse(entity_text);
        if (!guid)
        {
            return nullptr;
        }
        auto entity = this->scene_holder->Get().FindEntity(*guid);
        if (!entity || !entity->Has<Scene::AnimatorControllerPlayback>())
        {
            return nullptr;
        }
        // Controller を読めなくなったあとの machine は、前の Controller の状態とパラメータのまま残る。
        // 数が合わないので、Controller が無いか、状態が無いときは、machine を読ませない。
        Scene::AnimatorControllerPlayback& playback = entity->Get<Scene::AnimatorControllerPlayback>();
        if (playback.controller == nullptr || playback.controller->states.empty())
        {
            return nullptr;
        }
        return &playback;
    }

    void AnimatorStateService::WriteParameter(const SetAnimatorParameter& message) const
    {
        if (this->play_controller->GetState() == Scene::PlayState::Stopped)
        {
            return;
        }
        const Scene::AnimatorControllerPlayback* playback = this->FindPlayback(message.entity);
        if (playback == nullptr)
        {
            return;
        }
        const auto& parameters = playback->controller->parameters;
        const auto found = std::ranges::find(parameters, message.name, &Asset::AnimatorParameterDesc::name);
        if (found == parameters.end())
        {
            return;
        }
        // スクリプトと同じ道で書く。
        Scene::Scene& scene = this->scene_holder->Get();
        Scene::AnimatorControl control(scene, *scene.FindEntity(*Guid::Parse(message.entity)));
        switch (found->type)
        {
        case AnimatorParameterType::Float:
            if (const auto value = ReadFloat(message.value))
            {
                control.SetFloat(message.name, *value);
            }
            break;
        case AnimatorParameterType::Int:
            if (const auto value = ReadInt(message.value))
            {
                control.SetInteger(message.name, *value);
            }
            break;
        case AnimatorParameterType::Bool:
            if (message.value.is_boolean())
            {
                control.SetBool(message.name, message.value.get<bool>());
            }
            break;
        case AnimatorParameterType::Trigger:
            if (message.value.is_boolean())
            {
                if (message.value.get<bool>())
                {
                    control.SetTrigger(message.name);
                }
                else
                {
                    control.ResetTrigger(message.name);
                }
            }
            break;
        }
    }
}
