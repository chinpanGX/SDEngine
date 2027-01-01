#include "pch.h"

#include "Scene/Animation/AnimatorStateMachine.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "Core/Assert.h"
#include "Scene/Animation/ClipSampler.h"

namespace SDEngine::Scene
{
    namespace
    {
        // 更新の秒を足し合わせた値は、丸めの誤差で遷移の長さに届かないことがある。その分の余裕。
        constexpr double DURATION_TOLERANCE = 1e-6;

        float ToUsableLength(float length)
        {
            return std::isfinite(length) && length > 0.0f ? length : 1.0f;
        }

        double ToUsableStep(double value)
        {
            return std::isfinite(value) ? std::max(value, 0.0) : 0.0;
        }

        // (from, to] で過ぎた Exit Time の点を、過ぎた量で返す。1 以下の点は、周ごとにある。
        std::optional<double> FindOvershoot(float exit_time, double from, double to)
        {
            if (!(to > from))
                return std::nullopt;
            double point = exit_time;
            // 点を 1 つずつ進めると、長い更新で終わらなくなるため、式で求める。
            if (exit_time <= 1.0f)
                point += std::max(0.0, std::floor(from - point) + 1.0);
            if (from < point && point <= to)
                return to - point;
            return std::nullopt;
        }
    }

    bool EvaluateCondition(const Asset::AnimatorConditionDesc& condition,
                           std::span<const Asset::AnimatorParameterDesc> descs,
                           std::span<const AnimatorParameterValue> values)
    {
        if (condition.parameter < 0 ||
            static_cast<size_t>(condition.parameter) >= std::min(descs.size(), values.size()))
            return false;
        const AnimatorParameterValue& value = values[static_cast<size_t>(condition.parameter)];
        const bool is_int = descs[static_cast<size_t>(condition.parameter)].type == Asset::AnimatorParameterType::Int;
        // 2^24 を超える Int が隣の値と等しくなるのも Unity と同じ動きなので、double では比べない。
        const float number = is_int ? static_cast<float>(value.int_value) : value.float_value;
        switch (condition.mode)
        {
        case Asset::AnimatorConditionMode::If:
            return value.bool_value;
        case Asset::AnimatorConditionMode::IfNot:
            return !value.bool_value;
        case Asset::AnimatorConditionMode::Greater:
            return number > condition.threshold;
        case Asset::AnimatorConditionMode::Less:
            return number < condition.threshold;
        case Asset::AnimatorConditionMode::Equals:
            return number == condition.threshold;
        case Asset::AnimatorConditionMode::NotEqual:
            return !(number == condition.threshold);
        }
        return false;
    }

    void AnimatorStateMachine::Reset(std::shared_ptr<const Asset::AnimatorControllerDesc> new_controller,
                                     std::span<const float> motion_lengths, size_t new_layer)
    {
        Check(new_controller != nullptr, "Animator Controller が無い");
        Check(motion_lengths.size() == Asset::GetLayer(*new_controller, new_layer).states.size(),
              "Motion の長さの数が、状態の数と違う");
        this->controller = std::move(new_controller);
        this->layer = new_layer;

        this->cycle_lengths.assign(motion_lengths.begin(), motion_lengths.end());
        for (float& length : this->cycle_lengths)
        {
            length = ToUsableLength(length);
        }

        this->initial_parameters.clear();
        this->initial_parameters.reserve(this->controller->parameters.size());
        for (const Asset::AnimatorParameterDesc& desc : this->controller->parameters)
        {
            this->initial_parameters.push_back(
                {.float_value = desc.default_float, .int_value = desc.default_int, .bool_value = desc.default_bool});
        }
        this->parameters = this->initial_parameters;
        this->Restart();
    }

    void AnimatorStateMachine::SetCycleLength(int32_t state, float length)
    {
        this->cycle_lengths[static_cast<size_t>(state)] = ToUsableLength(length);
    }

    void AnimatorStateMachine::Restart()
    {
        std::ranges::copy(this->initial_parameters, this->parameters.begin());
        this->output = {};
        this->active_transition.reset();
        this->transition_elapsed = 0.0;
        this->request = {};
    }

    void AnimatorStateMachine::RequestPlay(int32_t state, std::optional<double> progress)
    {
        if (progress && !std::isfinite(*progress))
            progress = 0.0;
        this->request = PlayRequest{.state = state, .progress = progress};
    }

    void AnimatorStateMachine::RequestCrossFade(int32_t state, float duration, bool is_fixed_duration)
    {
        this->request = CrossFadeRequest{.state = state,
                                         .duration = std::isfinite(duration) ? duration : 0.0f,
                                         .is_fixed_duration = is_fixed_duration};
    }

    const AnimatorStateMachineOutput& AnimatorStateMachine::Update(double delta_seconds, float playback_speed)
    {
        this->output.should_hold_pose = false;
        this->output.has_finished_transition = false;
        if (!this->controller || this->GetStates().states.empty())
            return this->output;

        const double seconds = ToUsableStep(ToUsableStep(delta_seconds) * ToUsableStep(playback_speed));
        AnimatorStatePlayback& current = this->output.current;
        if (current.state < 0)
        {
            const Asset::AnimatorEntryTransitionDesc* entry = this->FindEntry(this->initial_parameters);
            current.state = entry ? entry->destination : this->GetStates().default_state;
        }

        const auto taken = std::exchange(this->request, {});
        if (const auto* play = std::get_if<PlayRequest>(&taken))
        {
            this->ApplyPlay(*play);
            return this->output;
        }
        // 遷移の途中でないとき、今と同じ状態への CrossFade は、何もしない。
        if (const auto* cross_fade = std::get_if<CrossFadeRequest>(&taken);
            cross_fade && (this->active_transition || cross_fade->state != current.state))
        {
            this->ApplyCrossFade(*cross_fade, seconds);
            return this->output;
        }

        ProgressRange current_range{.from = current.progress, .to = current.progress};
        if (!this->output.blends_from_held_pose)
            current_range.to += this->GetProgressDelta(current.state, seconds);
        current.progress = current_range.to;

        if (!this->active_transition)
        {
            std::optional<TransitionCandidate> found =
                this->FindTransition(this->GetStates().any_state_transitions, current_range, true);
            if (!found)
            {
                const auto& transitions = this->GetStates().states[static_cast<size_t>(current.state)].transitions;
                found = this->FindTransition(transitions, current_range, false);
            }
            if (found)
                this->StartTransition(*found);
            return this->output;
        }

        AnimatorStatePlayback& next = *this->output.next;
        const double next_delta = this->GetProgressDelta(next.state, seconds);
        // 次の状態の Exit Time は、点を過ぎた次の更新で割り込む。そのため、この更新で進める前の位置から、
        // この更新で進む量だけさかのぼった間を見る。
        const ProgressRange next_range{.from = next.progress - next_delta, .to = next.progress};
        next.progress += next_delta;

        if (const std::optional<TransitionCandidate> found = this->FindInterruption(current_range, next_range))
        {
            this->StartTransition(*found);
            return this->output;
        }

        this->transition_elapsed += this->active_transition->has_fixed_duration
                                        ? seconds
                                        : std::abs(this->GetProgressDelta(current.state, seconds));
        this->UpdateTransitionWeight();
        return this->output;
    }

    const AnimatorStateMachineOutput& AnimatorStateMachine::GetOutput() const noexcept
    {
        return this->output;
    }

    std::span<const AnimatorParameterValue> AnimatorStateMachine::GetParameters() const noexcept
    {
        return this->parameters;
    }

    std::span<AnimatorParameterValue> AnimatorStateMachine::GetParameters() noexcept
    {
        return this->parameters;
    }

    const Asset::AnimatorTransitionDesc* AnimatorStateMachine::GetActiveTransition() const noexcept
    {
        return this->active_transition ? this->active_transition->source : nullptr;
    }

    double AnimatorStateMachine::GetClipTime(const AnimatorStatePlayback& playback) const
    {
        if (playback.state < 0)
            return 0.0;
        const Asset::AnimatorStateDesc& state = this->GetStates().states[static_cast<size_t>(playback.state)];
        const float length = this->cycle_lengths[static_cast<size_t>(playback.state)];
        const double time = WrapClipTime(playback.progress * length, length, state.loop);
        // 読む向きは状態の Speed だけで決める。パラメータの符号も見ると、途中で変わったときに姿勢が飛ぶため。
        return state.speed < 0.0f ? length - time : time;
    }

    double AnimatorStateMachine::GetCyclePosition(const AnimatorStatePlayback& playback) const
    {
        if (playback.state < 0)
            return 0.0;
        const Asset::AnimatorStateDesc& state = this->GetStates().states[static_cast<size_t>(playback.state)];
        const double position = WrapClipTime(playback.progress, 1.0f, state.loop);
        return state.speed < 0.0f ? 1.0 - position : position;
    }

    Asset::AnimatorLayerView AnimatorStateMachine::GetStates() const
    {
        return Asset::GetLayer(*this->controller, this->layer);
    }

    double AnimatorStateMachine::GetCycleLength(int32_t state) const
    {
        return this->cycle_lengths[static_cast<size_t>(state)];
    }

    // 1 秒に進む秒。パラメータが負なら負。有限でなければ、数でない値を広げないために 0。
    double AnimatorStateMachine::GetProgressSpeed(int32_t state) const
    {
        const Asset::AnimatorStateDesc& desc = this->GetStates().states[static_cast<size_t>(state)];
        double speed = std::abs(static_cast<double>(desc.speed));
        if (desc.speed_parameter >= 0)
            speed *= this->parameters[static_cast<size_t>(desc.speed_parameter)].float_value;
        return std::isfinite(speed) ? speed : 0.0;
    }

    double AnimatorStateMachine::GetProgressDelta(int32_t state, double seconds) const
    {
        return seconds * this->GetProgressSpeed(state) / this->GetCycleLength(state);
    }

    bool AnimatorStateMachine::AreConditionsMet(std::span<const Asset::AnimatorConditionDesc> conditions,
                                                std::span<const AnimatorParameterValue> values) const
    {
        return std::ranges::all_of(conditions, [this, values](const Asset::AnimatorConditionDesc& condition) {
            return EvaluateCondition(condition, this->controller->parameters, values);
        });
    }

    const Asset::AnimatorEntryTransitionDesc* AnimatorStateMachine::FindEntry(
        std::span<const AnimatorParameterValue> values) const
    {
        for (const Asset::AnimatorEntryTransitionDesc& entry : this->GetStates().entry_transitions)
        {
            if (this->AreConditionsMet(entry.conditions, values))
                return &entry;
        }
        return nullptr;
    }

    std::optional<AnimatorStateMachine::TransitionCandidate> AnimatorStateMachine::FindTransition(
        std::span<const Asset::AnimatorTransitionDesc> transitions, const ProgressRange& range, bool is_any_state) const
    {
        for (const Asset::AnimatorTransitionDesc& transition : transitions)
        {
            if (this->active_transition && &transition == this->active_transition->source &&
                transition.ordered_interruption)
                return TransitionCandidate{};
            if (transition.conditions.empty() && !transition.has_exit_time)
                continue;
            // Any State から Exit への遷移は、Unity では始まらない。Trigger も残る。
            if (is_any_state && transition.destination == Asset::AnimatorTransitionDesc::EXIT)
                continue;
            // 割り込みでは、今の状態へも、今の遷移の行き先へも始められる。
            if (is_any_state && !this->active_transition && !transition.can_transition_to_self &&
                transition.destination == this->output.current.state)
                continue;
            if (!this->AreConditionsMet(transition.conditions, this->parameters))
                continue;
            if (!transition.has_exit_time)
                return TransitionCandidate{.transition = &transition};
            if (const std::optional<double> overshoot = FindOvershoot(transition.exit_time, range.from, range.to))
                return TransitionCandidate{.transition = &transition, .overshoot = *overshoot};
        }
        return std::nullopt;
    }

    std::optional<AnimatorStateMachine::TransitionCandidate> AnimatorStateMachine::FindInterruption(
        const ProgressRange& current_range, const ProgressRange& next_range) const
    {
        using Source = Asset::TransitionInterruptionSource;
        const Source source = this->active_transition->interruption_source;
        if (source == Source::None)
            return std::nullopt;

        const auto states = this->GetStates().states;
        const auto find_in_current = [&] {
            return this->FindTransition(states[static_cast<size_t>(this->output.current.state)].transitions,
                                        current_range, false);
        };
        const auto find_in_next = [&] {
            return this->FindTransition(states[static_cast<size_t>(this->output.next->state)].transitions, next_range,
                                        false);
        };

        std::optional<TransitionCandidate> found =
            this->FindTransition(this->GetStates().any_state_transitions, current_range, true);
        if (!found && source != Source::NextState && source != Source::NextStateThenCurrentState)
            found = find_in_current();
        if (!found && source != Source::CurrentState)
            found = find_in_next();
        if (!found && source == Source::NextStateThenCurrentState)
            found = find_in_current();
        return found && found->transition ? found : std::nullopt;
    }

    void AnimatorStateMachine::StartTransition(const TransitionCandidate& candidate)
    {
        const Asset::AnimatorTransitionDesc& transition = *candidate.transition;
        const bool interrupts = this->active_transition.has_value();

        int32_t destination = transition.destination;
        // Exit への遷移と Entry が同じ Trigger を使えるように、下げる前に行き先を決める。
        if (destination == Asset::AnimatorTransitionDesc::EXIT)
        {
            const Asset::AnimatorEntryTransitionDesc* entry = this->FindEntry(this->parameters);
            destination = entry ? entry->destination : this->GetStates().default_state;
            if (entry)
                this->ConsumeTriggers(entry->conditions);
        }
        this->ConsumeTriggers(transition.conditions);

        // 次の状態の点で割り込むときも、過ぎた量は元の状態の長さと速さで秒に直す。
        const double source_speed = std::abs(this->GetProgressSpeed(this->output.current.state));
        const double source_seconds = candidate.overshoot * this->GetCycleLength(this->output.current.state);
        const double seconds = source_speed > 0.0 ? source_seconds / source_speed : 0.0;

        this->output.next = AnimatorStatePlayback{
            .state = destination, .progress = transition.offset + this->GetProgressDelta(destination, seconds)};
        this->output.blends_from_held_pose = interrupts;
        this->output.should_hold_pose = interrupts;
        this->active_transition = ActiveTransition{.source = &transition,
                                                   .duration = transition.duration,
                                                   .has_fixed_duration = transition.has_fixed_duration,
                                                   .interruption_source = transition.interruption_source};
        // 割り込みの始まりの経過は、Fixed Duration がオフでも秒の値になる。
        if (!interrupts && !transition.has_fixed_duration)
            this->transition_elapsed = candidate.overshoot;
        else
            this->transition_elapsed = source_speed > 0.0 ? seconds : source_seconds;
        this->UpdateTransitionWeight();
    }

    void AnimatorStateMachine::ConsumeTriggers(std::span<const Asset::AnimatorConditionDesc> conditions)
    {
        // 満たした条件だけを渡すので、parameter は範囲の中にある。
        for (const Asset::AnimatorConditionDesc& condition : conditions)
        {
            const auto index = static_cast<size_t>(condition.parameter);
            if (this->controller->parameters[index].type == Asset::AnimatorParameterType::Trigger)
                this->parameters[index].bool_value = false;
        }
    }

    // 遷移の経過から割合を出す。長さに達していれば、遷移を終える。
    void AnimatorStateMachine::UpdateTransitionWeight()
    {
        const double duration = this->active_transition->duration;
        // 長さ 0 で割らないように、達したかを先に見る。
        if (this->transition_elapsed < duration - DURATION_TOLERANCE)
        {
            this->output.weight = static_cast<float>(this->transition_elapsed / duration);
            return;
        }
        this->FinishTransition(*this->output.next);
    }

    void AnimatorStateMachine::FinishTransition(const AnimatorStatePlayback& destination)
    {
        this->output = {.current = destination, .has_finished_transition = true};
        this->active_transition.reset();
        this->transition_elapsed = 0.0;
    }

    // 時間は進めない。
    void AnimatorStateMachine::ApplyPlay(const PlayRequest& play)
    {
        const AnimatorStatePlayback& current = this->output.current;
        const double continued = play.state == current.state ? current.progress : 0.0;
        this->output = {.current = {.state = play.state, .progress = play.progress.value_or(continued)}};
        this->active_transition.reset();
        this->transition_elapsed = 0.0;
    }

    // 次の状態の進みは、次の更新から増やす。割合は、この更新の時間だけ増やす。
    void AnimatorStateMachine::ApplyCrossFade(const CrossFadeRequest& cross_fade, double seconds)
    {
        const AnimatorStatePlayback destination{.state = cross_fade.state};
        if (cross_fade.duration <= 0.0f)
        {
            this->FinishTransition(destination);
            return;
        }
        const bool interrupts = this->active_transition.has_value();
        AnimatorStatePlayback& current = this->output.current;
        const double current_delta = this->GetProgressDelta(current.state, seconds);
        if (!this->output.blends_from_held_pose)
            current.progress += current_delta;
        this->output.next = destination;
        this->output.blends_from_held_pose = interrupts;
        this->output.should_hold_pose = interrupts;
        this->active_transition =
            ActiveTransition{.duration = cross_fade.duration, .has_fixed_duration = cross_fade.is_fixed_duration};
        this->transition_elapsed = cross_fade.is_fixed_duration ? seconds : std::abs(current_delta);
        this->UpdateTransitionWeight();
    }
}
