#include "pch.h"
#include "Scene/Animation/AnimatorControl.h"

#include <algorithm>
#include <array>
#include <format>
#include <span>
#include <type_traits>

#include "Core/Hash64.h"
#include "Core/Log.h"
#include "Scene/Animation/AnimatorControllerPlayback.h"
#include "Scene/Animator.h"
#include "Scene/Hierarchy.h"
#include "Scene/Scene.h"

namespace SDEngine::Scene
{
    namespace
    {
        // エンティティが無効のあいだの警告は、呼び方で変わる。
        enum class CallKind
        {
            Parameter,
            Request,
            StateQuery,
        };

        // 使えない相手なら、要る警告を出して nullptr を返す。
        AnimatorControllerPlayback* FindPlayback(Scene& scene, Entity entity, CallKind kind)
        {
            if (!entity.IsValid() || !entity.Has<Animator>())
            {
                LogWarning("Animation", "AnimatorControl: the entity is destroyed or has no Animator");
                return nullptr;
            }
            const Animator& animator = entity.Read<Animator>();
            if (animator.controller == AssetRef{})
            {
                LogWarning("Animation", "AnimatorControl: the Animator has no controller");
                return nullptr;
            }
            const bool has_playback = entity.Has<AnimatorControllerPlayback>();
            if (!IsActiveInHierarchy(scene, entity))
            {
                const bool has_been_active = has_playback && entity.Read<AnimatorControllerPlayback>().has_been_active;
                if (kind == CallKind::Request || (kind == CallKind::Parameter && !has_been_active))
                {
                    LogWarning("Animation", "AnimatorControl: the entity is inactive");
                }
                return nullptr;
            }
            if (!has_playback)
            {
                entity.Add(AnimatorControllerPlayback{});
            }
            AnimatorControllerPlayback& playback = entity.Get<AnimatorControllerPlayback>();
            playback.has_been_active = true;
            if (!BindControllerPlayback(scene, entity, animator, playback))
            {
                LogWarning("Animation", "AnimatorControl: the controller cannot be read or has no state");
                return nullptr;
            }
            return &playback;
        }

        // name が空なら、名前の代わりに番号を出す。毎フレーム呼ばれてもヒープを確保しないように、固定の大きさに書く。
        void WarnName(std::string_view problem, AnimatorId id, std::string_view name)
        {
            std::array<char, 256> buffer;
            const auto size = static_cast<std::ptrdiff_t>(buffer.size());
            const auto result =
                name.empty()
                    ? std::format_to_n(buffer.data(), size, "AnimatorControl: {}: {:#018x}", problem, id.GetValue())
                    : std::format_to_n(buffer.data(), size, "AnimatorControl: {}: {:.100}", problem, name);
            LogWarning("Animation", std::string_view(buffer.data(), result.out));
        }

        // 同じ名前が 2 つあれば、上のもの。
        std::optional<uint32_t> FindIndex(std::span<const uint64_t> ids, AnimatorId id)
        {
            const auto found = std::ranges::find(ids, id.GetValue());
            if (found == ids.end())
            {
                return std::nullopt;
            }
            return static_cast<uint32_t>(found - ids.begin());
        }

        template <typename T> bool CanHold(Asset::AnimatorParameterType type)
        {
            using Type = Asset::AnimatorParameterType;
            if constexpr (std::is_same_v<T, float>)
            {
                return type == Type::Float;
            }
            else if constexpr (std::is_same_v<T, int32_t>)
            {
                return type == Type::Int;
            }
            else
            {
                return type == Type::Bool || type == Type::Trigger;
            }
        }

        template <typename T>
        T* FindParameter(Scene& scene, Entity entity, AnimatorId id, std::string_view name,
                         T AnimatorParameterValue::* member)
        {
            AnimatorControllerPlayback* playback = FindPlayback(scene, entity, CallKind::Parameter);
            if (playback == nullptr)
            {
                return nullptr;
            }
            const std::optional<uint32_t> index = FindIndex(playback->parameter_ids, id);
            if (!index)
            {
                WarnName("the parameter does not exist", id, name);
                return nullptr;
            }
            if (!CanHold<T>(playback->controller->parameters[*index].type))
            {
                WarnName("the parameter has another type", id, name);
                return nullptr;
            }
            return &(playback->machine.GetParameters()[*index].*member);
        }

        template <typename T>
        void WriteParameter(Scene& scene, Entity entity, AnimatorId id, std::string_view name,
                            T AnimatorParameterValue::* member, T value)
        {
            if (T* parameter = FindParameter(scene, entity, id, name, member))
            {
                *parameter = value;
            }
        }

        template <typename T>
        T ReadParameter(Scene& scene, Entity entity, AnimatorId id, std::string_view name,
                        T AnimatorParameterValue::* member)
        {
            const T* parameter = FindParameter(scene, entity, id, name, member);
            return parameter == nullptr ? T{} : *parameter;
        }

        // request は、machine と状態の番号を受ける。
        template <typename Request>
        void RequestState(Scene& scene, Entity entity, AnimatorId id, std::string_view name, Request request)
        {
            AnimatorControllerPlayback* playback = FindPlayback(scene, entity, CallKind::Request);
            if (playback == nullptr)
            {
                return;
            }
            const std::optional<uint32_t> index = FindIndex(playback->state_ids, id);
            if (!index)
            {
                WarnName("the state does not exist", id, name);
                return;
            }
            request(playback->machine, static_cast<int32_t>(*index));
        }

        void RequestPlay(Scene& scene, Entity entity, AnimatorId id, std::string_view name,
                         std::optional<float> progress)
        {
            RequestState(scene, entity, id, name, [progress](AnimatorStateMachine& machine, int32_t state) {
                machine.RequestPlay(state, progress);
            });
        }

        void RequestCrossFade(Scene& scene, Entity entity, AnimatorId id, std::string_view name, float duration,
                              bool is_fixed_duration)
        {
            RequestState(scene, entity, id, name, [=](AnimatorStateMachine& machine, int32_t state) {
                machine.RequestCrossFade(state, duration, is_fixed_duration);
            });
        }

        AnimatorStateInfo MakeStateInfo(const AnimatorControllerPlayback& playback, const AnimatorStatePlayback& state)
        {
            return {.name = AnimatorId(playback.controller->states[static_cast<size_t>(state.state)].name),
                    .progress = state.progress};
        }
    }

    AnimatorId::AnimatorId(std::string_view name) noexcept : value(Hash64(name))
    {
    }

    uint64_t AnimatorId::GetValue() const noexcept
    {
        return this->value;
    }

    AnimatorControl::AnimatorControl(Scene& target_scene, Entity target_entity)
        : scene(target_scene), entity(target_entity)
    {
    }

    void AnimatorControl::SetFloat(AnimatorId parameter, float value)
    {
        WriteParameter(this->scene, this->entity, parameter, {}, &AnimatorParameterValue::float_value, value);
    }

    void AnimatorControl::SetFloat(std::string_view parameter, float value)
    {
        WriteParameter(this->scene, this->entity, AnimatorId(parameter), parameter,
                       &AnimatorParameterValue::float_value, value);
    }

    void AnimatorControl::SetInteger(AnimatorId parameter, int32_t value)
    {
        WriteParameter(this->scene, this->entity, parameter, {}, &AnimatorParameterValue::int_value, value);
    }

    void AnimatorControl::SetInteger(std::string_view parameter, int32_t value)
    {
        WriteParameter(this->scene, this->entity, AnimatorId(parameter), parameter, &AnimatorParameterValue::int_value,
                       value);
    }

    void AnimatorControl::SetBool(AnimatorId parameter, bool value)
    {
        WriteParameter(this->scene, this->entity, parameter, {}, &AnimatorParameterValue::bool_value, value);
    }

    void AnimatorControl::SetBool(std::string_view parameter, bool value)
    {
        WriteParameter(this->scene, this->entity, AnimatorId(parameter), parameter, &AnimatorParameterValue::bool_value,
                       value);
    }

    void AnimatorControl::SetTrigger(AnimatorId parameter)
    {
        WriteParameter(this->scene, this->entity, parameter, {}, &AnimatorParameterValue::bool_value, true);
    }

    void AnimatorControl::SetTrigger(std::string_view parameter)
    {
        WriteParameter(this->scene, this->entity, AnimatorId(parameter), parameter, &AnimatorParameterValue::bool_value,
                       true);
    }

    void AnimatorControl::ResetTrigger(AnimatorId parameter)
    {
        WriteParameter(this->scene, this->entity, parameter, {}, &AnimatorParameterValue::bool_value, false);
    }

    void AnimatorControl::ResetTrigger(std::string_view parameter)
    {
        WriteParameter(this->scene, this->entity, AnimatorId(parameter), parameter, &AnimatorParameterValue::bool_value,
                       false);
    }

    float AnimatorControl::GetFloat(AnimatorId parameter) const
    {
        return ReadParameter(this->scene, this->entity, parameter, {}, &AnimatorParameterValue::float_value);
    }

    float AnimatorControl::GetFloat(std::string_view parameter) const
    {
        return ReadParameter(this->scene, this->entity, AnimatorId(parameter), parameter,
                             &AnimatorParameterValue::float_value);
    }

    int32_t AnimatorControl::GetInteger(AnimatorId parameter) const
    {
        return ReadParameter(this->scene, this->entity, parameter, {}, &AnimatorParameterValue::int_value);
    }

    int32_t AnimatorControl::GetInteger(std::string_view parameter) const
    {
        return ReadParameter(this->scene, this->entity, AnimatorId(parameter), parameter,
                             &AnimatorParameterValue::int_value);
    }

    bool AnimatorControl::GetBool(AnimatorId parameter) const
    {
        return ReadParameter(this->scene, this->entity, parameter, {}, &AnimatorParameterValue::bool_value);
    }

    bool AnimatorControl::GetBool(std::string_view parameter) const
    {
        return ReadParameter(this->scene, this->entity, AnimatorId(parameter), parameter,
                             &AnimatorParameterValue::bool_value);
    }

    void AnimatorControl::Play(AnimatorId state, std::optional<float> progress)
    {
        RequestPlay(this->scene, this->entity, state, {}, progress);
    }

    void AnimatorControl::Play(std::string_view state, std::optional<float> progress)
    {
        RequestPlay(this->scene, this->entity, AnimatorId(state), state, progress);
    }

    void AnimatorControl::CrossFade(AnimatorId state, float duration)
    {
        RequestCrossFade(this->scene, this->entity, state, {}, duration, false);
    }

    void AnimatorControl::CrossFade(std::string_view state, float duration)
    {
        RequestCrossFade(this->scene, this->entity, AnimatorId(state), state, duration, false);
    }

    void AnimatorControl::CrossFadeInFixedTime(AnimatorId state, float duration)
    {
        RequestCrossFade(this->scene, this->entity, state, {}, duration, true);
    }

    void AnimatorControl::CrossFadeInFixedTime(std::string_view state, float duration)
    {
        RequestCrossFade(this->scene, this->entity, AnimatorId(state), state, duration, true);
    }

    std::optional<AnimatorStateInfo> AnimatorControl::GetCurrentState() const
    {
        const AnimatorControllerPlayback* playback = FindPlayback(this->scene, this->entity, CallKind::StateQuery);
        if (playback == nullptr || playback->machine.GetOutput().current.state < 0)
        {
            return std::nullopt;
        }
        return MakeStateInfo(*playback, playback->machine.GetOutput().current);
    }

    std::optional<AnimatorStateInfo> AnimatorControl::GetNextState() const
    {
        const AnimatorControllerPlayback* playback = FindPlayback(this->scene, this->entity, CallKind::StateQuery);
        if (playback == nullptr || !playback->machine.GetOutput().next)
        {
            return std::nullopt;
        }
        return MakeStateInfo(*playback, *playback->machine.GetOutput().next);
    }

    bool AnimatorControl::IsInTransition() const
    {
        const AnimatorControllerPlayback* playback = FindPlayback(this->scene, this->entity, CallKind::StateQuery);
        return playback != nullptr && playback->machine.GetOutput().next.has_value();
    }
}
