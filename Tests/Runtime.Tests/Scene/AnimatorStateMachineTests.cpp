#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Scene/Animation/AnimatorStateMachine.h"

namespace
{
    using namespace SDEngine::Scene;
    using SDEngine::Asset::AnimatorConditionDesc;
    using SDEngine::Asset::AnimatorConditionMode;
    using SDEngine::Asset::AnimatorControllerDesc;
    using SDEngine::Asset::AnimatorParameterDesc;
    using SDEngine::Asset::AnimatorParameterType;
    using SDEngine::Asset::AnimatorTransitionDesc;
    using SDEngine::Asset::TransitionInterruptionSource;

    constexpr double TOLERANCE = 0.001;
    constexpr int32_t A = 0;
    constexpr int32_t B = 1;
    constexpr int32_t C = 2;
    // 割り込みの始まりの経過を、割合から読み取るための長さ（秒）。
    constexpr float LONG_DURATION = 20.0f;
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    constexpr float INFINITE_VALUE = std::numeric_limits<float>::infinity();

    constexpr std::array INTERRUPTING_SOURCES = {TransitionInterruptionSource::CurrentState,
                                                 TransitionInterruptionSource::NextState,
                                                 TransitionInterruptionSource::CurrentStateThenNextState,
                                                 TransitionInterruptionSource::NextStateThenCurrentState};

    // Go と Other は Bool、Jump と Hit と Kick は Trigger、Rate は Float（初めの値 1）、Count は Int。
    enum Parameter : int32_t
    {
        GO,
        OTHER,
        JUMP,
        HIT,
        KICK,
        RATE,
        COUNT
    };

    AnimatorTransitionDesc Transition(int32_t destination, std::vector<AnimatorConditionDesc> conditions,
                                      float duration = 0.5f)
    {
        return {.destination = destination,
                .conditions = std::move(conditions),
                .has_exit_time = false,
                .duration = duration};
    }

    AnimatorTransitionDesc AtExitTime(int32_t destination, float exit_time, float duration)
    {
        return {.destination = destination, .exit_time = exit_time, .duration = duration};
    }

    AnimatorTransitionDesc With(AnimatorTransitionDesc transition, TransitionInterruptionSource source,
                                bool ordered = true)
    {
        transition.interruption_source = source;
        transition.ordered_interruption = ordered;
        return transition;
    }

    AnimatorTransitionDesc Relative(AnimatorTransitionDesc transition, bool is_relative = true)
    {
        transition.has_fixed_duration = !is_relative;
        return transition;
    }

    AnimatorTransitionDesc WithOffset(AnimatorTransitionDesc transition, float offset)
    {
        transition.offset = offset;
        return transition;
    }

    AnimatorTransitionDesc WithoutSelf(AnimatorTransitionDesc transition)
    {
        transition.can_transition_to_self = false;
        return transition;
    }

    AnimatorConditionDesc If(Parameter parameter)
    {
        return {.parameter = parameter, .mode = AnimatorConditionMode::If};
    }

    bool IsNear(double value, double expected)
    {
        return std::abs(value - expected) <= TOLERANCE;
    }

    // A、B、C の 3 つの状態。長さは、指定が無ければどれも 1 秒。既定は A。
    struct Machine
    {
        AnimatorControllerDesc desc;
        std::vector<float> lengths{1.0f, 1.0f, 1.0f};
        AnimatorStateMachine machine;

        Machine()
        {
            this->desc.parameters = {{.name = "Go", .type = AnimatorParameterType::Bool},
                                     {.name = "Other", .type = AnimatorParameterType::Bool},
                                     {.name = "Jump", .type = AnimatorParameterType::Trigger},
                                     {.name = "Hit", .type = AnimatorParameterType::Trigger},
                                     {.name = "Kick", .type = AnimatorParameterType::Trigger},
                                     {.name = "Rate", .type = AnimatorParameterType::Float, .default_float = 1.0f},
                                     {.name = "Count", .type = AnimatorParameterType::Int}};
            this->desc.states = {{.name = "A"}, {.name = "B"}, {.name = "C"}};
            this->desc.default_state = A;
        }

        void Start()
        {
            this->machine.Reset(std::make_shared<const AnimatorControllerDesc>(this->desc), this->lengths);
        }

        void Set(Parameter parameter, bool value)
        {
            this->machine.GetParameters()[static_cast<size_t>(parameter)].bool_value = value;
        }

        void SetRate(float value)
        {
            this->machine.GetParameters()[RATE].float_value = value;
        }

        [[nodiscard]] bool Get(Parameter parameter) const
        {
            return this->machine.GetParameters()[static_cast<size_t>(parameter)].bool_value;
        }

        [[nodiscard]] const AnimatorStateMachineOutput& Output() const
        {
            return this->machine.GetOutput();
        }

        [[nodiscard]] int32_t NextState() const
        {
            return this->Output().next ? this->Output().next->state : -1;
        }

        void Step(int32_t count, double delta, float playback_speed = 1.0f)
        {
            for (int32_t i = 0; i < count; ++i)
            {
                const AnimatorStateMachineOutput& output = this->machine.Update(delta, playback_speed);
                CHECK(std::isfinite(output.current.progress));
                CHECK(std::isfinite(output.weight));
                CHECK(std::isfinite(output.next.value_or(AnimatorStatePlayback{}).progress));
            }
        }

        void Check(int32_t state, double progress) const
        {
            const AnimatorStateMachineOutput& output = this->Output();
            CAPTURE(output.current.progress);
            CHECK(output.current.state == state);
            CHECK(IsNear(output.current.progress, progress));
            CHECK_FALSE(output.next.has_value());
            CHECK(output.weight == 0.0f);
            CHECK_FALSE(output.blends_from_held_pose);
            CHECK_FALSE(output.should_hold_pose);
        }

        void CheckNext(int32_t next, double next_progress, double weight) const
        {
            const AnimatorStateMachineOutput& output = this->Output();
            REQUIRE(output.next.has_value());
            CAPTURE(output.next->progress);
            CAPTURE(output.weight);
            CHECK(output.next->state == next);
            CHECK(IsNear(output.next->progress, next_progress));
            CHECK(IsNear(output.weight, weight));
        }

        void Check(int32_t state, double progress, int32_t next, double next_progress, double weight) const
        {
            CAPTURE(this->Output().current.progress);
            CHECK(this->Output().current.state == state);
            CHECK(IsNear(this->Output().current.progress, progress));
            this->CheckNext(next, next_progress, weight);
        }

        // 長さ LONG_DURATION の C への遷移が、割り込みで始まったこと。
        void CheckLongTransitionToC(double next_progress, double elapsed) const
        {
            REQUIRE(this->Output().next.has_value());
            CAPTURE(this->Output().next->progress);
            CHECK(this->Output().current.state == A);
            CHECK(this->Output().next->state == C);
            CHECK(IsNear(this->Output().next->progress, next_progress));
            CHECK(IsNear(static_cast<double>(this->Output().weight) * LONG_DURATION, elapsed));
        }

        void CheckFlags(bool finished, bool hold, bool blends) const
        {
            CHECK(this->Output().has_finished_transition == finished);
            CHECK(this->Output().should_hold_pose == hold);
            CHECK(this->Output().blends_from_held_pose == blends);
        }
    };

    bool HasStarted(const AnimatorStateMachineOutput& before, const AnimatorStateMachineOutput& after)
    {
        if (!before.next)
            return after.next.has_value() || after.current.state != before.current.state;
        return after.next && after.next->state != before.next->state;
    }

    struct StartCounts
    {
        int32_t condition = 0;
        int32_t interruption = 0;
        int32_t exit = 0;
        int32_t exit_time = 0;
        int32_t any_state = 0;
    };

    // どの種類の遷移も、くり返し始まる Controller。
    void SetUpRepeatedInput(Machine& m)
    {
        m.desc.entry_transitions = {{.destination = B, .conditions = {If(OTHER)}}};
        m.desc.any_state_transitions = {Transition(A, {If(HIT)}, 0.4f)};
        m.desc.states[A].transitions = {
            Transition(C, {If(KICK)}, 0.4f),
            With(Transition(B, {If(JUMP)}, 0.4f), TransitionInterruptionSource::CurrentStateThenNextState, false)};
        m.desc.states[B].transitions = {Relative(AtExitTime(C, 0.75f, 0.4f))};
        m.desc.states[C].transitions = {Transition(AnimatorTransitionDesc::EXIT, {If(GO)}, 0.4f)};
        m.Start();
    }

    // 確保の数を調べるテストから呼ぶので、確保するもの（CHECK など）を使わない。
    void StepRepeatedInput(Machine& m, int32_t n, StartCounts& counts)
    {
        const int32_t phase = n % 40;
        if (phase == 0 || phase == 18)
            m.Set(JUMP, true);
        if (phase == 2)
            m.Set(KICK, true);
        if (phase == 32)
            m.Set(HIT, true);
        if (phase == 10)
            m.Set(GO, true);
        if (phase == 11)
            m.Set(GO, false);

        const bool had_next = m.Output().next.has_value();
        const bool had_jump = m.Get(JUMP);
        const bool had_hit = m.Get(HIT);
        const AnimatorStateMachineOutput& output = m.machine.Update(0.05 * (1 + n % 3));

        const bool used_hit = had_hit && !m.Get(HIT);
        const bool has_begun = !had_next && output.next.has_value();
        counts.condition += had_jump && !m.Get(JUMP) ? 1 : 0;
        counts.interruption += output.should_hold_pose ? 1 : 0;
        counts.exit += has_begun && output.current.state == C && output.next->state == A && !used_hit ? 1 : 0;
        counts.exit_time += has_begun && output.current.state == B && output.next->state == C ? 1 : 0;
        counts.any_state += used_hit ? 1 : 0;
    }

    void CheckCounts(const StartCounts& counts, int32_t condition, int32_t others)
    {
        CHECK(counts.condition == condition);
        CHECK(counts.interruption == others);
        CHECK(counts.exit == others);
        CHECK(counts.exit_time == others);
        CHECK(counts.any_state == others);
    }
}

TEST_CASE("animator state machine: entry conditions choose the first state")
{
    Machine m;
    m.desc.entry_transitions = {{.destination = C, .conditions = {If(GO)}},
                                {.destination = B, .conditions = {If(OTHER)}}};
    int32_t expected = A;
    SUBCASE("no condition is true")
    {
    }
    SUBCASE("the first condition is true")
    {
        m.desc.parameters[GO].default_bool = true;
        expected = C;
    }
    SUBCASE("only the second condition is true")
    {
        m.desc.parameters[OTHER].default_bool = true;
        expected = B;
    }
    SUBCASE("both conditions are true")
    {
        m.desc.parameters[GO].default_bool = true;
        m.desc.parameters[OTHER].default_bool = true;
        expected = C;
    }
    m.Start();
    SUBCASE("a value set before the first update is ignored")
    {
        m.Set(GO, true);
    }
    m.Step(1, 0.1);
    m.Check(expected, 0.1);
    m.Set(GO, true);
    m.Step(1, 0.1);
    m.Check(expected, 0.2);
}

TEST_CASE("animator state machine: the start keeps the entry trigger")
{
    Machine m;
    m.desc.entry_transitions = {{.destination = C, .conditions = {If(JUMP)}}};
    SUBCASE("the trigger stays")
    {
        m.desc.parameters[JUMP].default_bool = true;
        m.Start();
        m.Step(1, 0.1);
        m.Check(C, 0.1);
        CHECK(m.Get(JUMP));
    }
    SUBCASE("a transition of the first state uses the trigger")
    {
        m.desc.parameters[JUMP].default_bool = true;
        m.desc.states[C].transitions = {Transition(B, {If(JUMP)})};
        m.Start();
        m.Step(1, 0.1);
        m.Check(C, 0.1, B, 0.0, 0.0);
        CHECK_FALSE(m.Get(JUMP));
    }
    SUBCASE("a trigger set before the first update is ignored")
    {
        m.Start();
        m.Set(JUMP, true);
        m.Step(1, 0.1);
        m.Check(A, 0.1);
        CHECK(m.Get(JUMP));
    }
}

TEST_CASE("animator state machine: restarting returns to the initial values")
{
    Machine m;
    m.desc.states[A].transitions = {Transition(B, {If(GO)})};
    m.Start();
    m.Set(GO, true);
    m.SetRate(3.0f);
    m.Step(3, 0.1);
    m.machine.Restart();
    CHECK(m.Output() == AnimatorStateMachineOutput{});
    CHECK_FALSE(m.Get(GO));
    CHECK(m.machine.GetParameters()[RATE].float_value == 1.0f);
    m.Step(1, 0.1);
    m.Check(A, 0.1);
}

TEST_CASE("animator state machine: a controller without states does nothing")
{
    Machine m;
    m.desc = {};
    m.lengths.clear();
    m.Start();
    m.Step(2, 0.1);
    CHECK(m.Output() == AnimatorStateMachineOutput{});
}

TEST_CASE("animator state machine: a condition starts at weight zero")
{
    Machine m;
    m.desc.states[A].transitions = {Transition(B, {If(GO)})};
    m.Start();
    m.Step(1, 0.1);
    m.Set(GO, true);
    for (int32_t i = 0; i < 5; ++i)
    {
        m.Step(1, 0.1);
        m.Check(A, 0.2 + 0.1 * i, B, 0.1 * i, 0.2 * i);
    }
    m.Step(1, 0.1);
    m.Check(B, 0.5);
}

TEST_CASE("animator state machine: accumulated time finishes on the expected update")
{
    Machine m;
    m.desc.states[A].transitions = {Transition(B, {If(GO)}, 1.0f)};
    m.Start();
    m.Set(GO, true);
    m.Step(1, 1.0 / 60.0);
    m.Step(59, 1.0 / 60.0);
    CHECK(m.NextState() == B);
    m.Step(1, 1.0 / 60.0);
    m.Check(B, 1.0);
}

TEST_CASE("animator state machine: all conditions are required")
{
    Machine m;
    m.desc.states[A].transitions = {Transition(B, {If(GO), If(OTHER)})};
    m.Start();
    m.Step(1, 0.1);
    m.Set(GO, true);
    m.Step(1, 0.1);
    m.Check(A, 0.2);
    m.Set(OTHER, true);
    m.Step(1, 0.1);
    m.Check(A, 0.3, B, 0.0, 0.0);
}

TEST_CASE("animator state machine: any state comes before the state")
{
    Machine m;
    SUBCASE("any state is first")
    {
        m.desc.any_state_transitions = {Transition(C, {If(GO)})};
        m.desc.states[A].transitions = {Transition(B, {If(GO)})};
    }
    SUBCASE("the upper transition is first")
    {
        m.desc.states[A].transitions = {Transition(C, {If(GO)}), Transition(B, {If(GO)})};
    }
    m.Start();
    m.Step(1, 0.1);
    m.Set(GO, true);
    m.Step(1, 0.1);
    m.Check(A, 0.2, C, 0.0, 0.0);
}

TEST_CASE("animator state machine: one transition starts per update")
{
    Machine m;
    m.desc.states[A].transitions = {Transition(B, {If(GO)}, 0.0f)};
    m.desc.states[B].transitions = {Transition(C, {If(GO)}, 0.0f)};
    m.Start();
    m.Set(GO, true);
    m.Step(1, 0.1);
    m.Check(B, 0.0);
    m.CheckFlags(true, false, false);
    m.Step(1, 0.1);
    m.Check(C, 0.0);
    m.CheckFlags(true, false, false);
    m.Step(1, 0.1);
    m.Check(C, 0.1);
    m.CheckFlags(false, false, false);
}

TEST_CASE("animator state machine: a finished transition starts nothing in the same update")
{
    Machine m;
    m.desc.states[A].transitions = {Transition(B, {If(GO)}, 0.2f)};
    m.desc.states[B].transitions = {Transition(C, {If(GO)}, 0.2f)};
    m.Start();
    m.Set(GO, true);
    m.Step(3, 0.1);
    m.Check(B, 0.2);
    m.CheckFlags(true, false, false);
    m.Step(1, 0.1);
    m.Check(B, 0.3, C, 0.0, 0.0);
    m.CheckFlags(false, false, false);
}

TEST_CASE("animator state machine: passing the exit time carries the rest over")
{
    Machine m;
    m.desc.states[A].transitions = {AtExitTime(B, 0.5f, 0.4f)};
    m.Start();
    SUBCASE("the transition continues")
    {
        m.Step(1, 0.7);
        m.Check(A, 0.7, B, 0.2, 0.5);
    }
    SUBCASE("the transition finishes at once")
    {
        m.Step(1, 1.2);
        m.Check(B, 0.7);
        m.CheckFlags(true, false, false);
    }
}

TEST_CASE("animator state machine: an exit time below one is checked every cycle")
{
    Machine m;
    m.desc.states[A].transitions = {AtExitTime(B, 0.75f, 0.25f)};
    m.desc.states[A].transitions[0].conditions = {If(GO)};
    m.Start();
    m.Step(1, 0.8);
    m.Set(GO, true);
    m.Step(9, 0.1);
    m.Check(A, 1.7);
    m.Step(1, 0.1);
    m.Check(A, 1.8, B, 0.05, 0.2);
}

TEST_CASE("animator state machine: an exit time of one or less repeats")
{
    for (const float exit_time : {0.0f, 1.0f})
    {
        for (const bool loop : {true, false})
        {
            CAPTURE(exit_time);
            CAPTURE(loop);
            Machine m;
            m.desc.states[A].loop = loop;
            m.desc.states[A].transitions = {AtExitTime(B, exit_time, 0.25f)};
            m.Start();
            m.Step(2, 0.4);
            m.Check(A, 0.8);
            m.Step(1, 0.4);
            m.Check(A, 1.2, B, 0.2, 0.8);
        }
    }

    Machine m;
    m.desc.states[A].transitions = {AtExitTime(B, 1.0f, 0.25f)};
    m.desc.states[A].transitions[0].conditions = {If(GO)};
    m.Start();
    m.Step(1, 1.45);
    m.Set(GO, true);
    m.Step(2, 0.25);
    m.Check(A, 1.95);
    m.Step(1, 0.25);
    m.Check(A, 2.2, B, 0.2, 0.8);
}

TEST_CASE("animator state machine: an exit time above one is checked once")
{
    Machine m;
    m.desc.states[A].transitions = {AtExitTime(B, 1.5f, 0.25f)};
    SUBCASE("the point starts the transition")
    {
        m.Start();
        m.Step(1, 1.4);
        m.Check(A, 1.4);
        m.Step(1, 0.2);
        m.Check(A, 1.6, B, 0.1, 0.4);
    }
    SUBCASE("the point is not repeated")
    {
        m.desc.states[A].transitions[0].conditions = {If(GO)};
        m.Start();
        m.Step(1, 1.6);
        m.Set(GO, true);
        m.Step(3, 1.0);
        m.Check(A, 4.6);
    }
    SUBCASE("a whole number is not repeated")
    {
        m.desc.states[A].transitions[0].exit_time = 2.0f;
        m.desc.states[A].transitions[0].conditions = {If(GO)};
        m.Start();
        m.Step(1, 2.45);
        m.Set(GO, true);
        m.Step(1, 5.0);
        m.Check(A, 7.45);
    }
}

TEST_CASE("animator state machine: an exit time passed during a transition waits for the next cycle")
{
    Machine m;
    m.desc.states[A].transitions = {Transition(B, {If(GO)}, 0.4f)};
    m.desc.states[B].transitions = {AtExitTime(C, 0.2f, 0.4f)};
    m.Start();
    m.Set(GO, true);
    m.Step(5, 0.1);
    m.Check(B, 0.4);
    m.Step(1, 0.3);
    m.Check(B, 0.7);
    m.Step(1, 0.35);
    m.Check(B, 1.05);
    m.Step(1, 0.2);
    m.Check(B, 1.25, C, 0.05, 0.125);
}

TEST_CASE("animator state machine: an exit time passed in the finishing update waits too")
{
    Machine m;
    m.desc.states[A].transitions = {Transition(B, {If(GO)}, 0.1f)};
    m.desc.states[B].transitions = {AtExitTime(C, 0.2f, 0.4f)};
    m.Start();
    m.Set(GO, true);
    m.Step(1, 0.1);
    SUBCASE("the finishing update passes the point")
    {
        m.Step(1, 0.3);
        m.Check(B, 0.3);
        m.Step(1, 0.85);
        m.Check(B, 1.15);
        m.Step(1, 0.1);
        m.Check(B, 1.25, C, 0.05, 0.125);
    }
    SUBCASE("the update after the finish passes the point")
    {
        m.Step(1, 0.15);
        m.Check(B, 0.15);
        m.Step(1, 0.1);
        m.Check(B, 0.25, C, 0.05, 0.125);
    }
}

TEST_CASE("animator state machine: an exit time is ignored while the progress falls")
{
    Machine m;
    m.desc.states[A].speed_parameter = RATE;
    SUBCASE("a negative parameter moves back")
    {
        m.desc.states[A].transitions = {AtExitTime(B, 0.75f, 0.25f)};
        m.Start();
        m.SetRate(-1.0f);
        for (int32_t i = 1; i <= 3; ++i)
        {
            m.Step(1, 0.2);
            m.Check(A, -0.2 * i);
        }
    }
    SUBCASE("a negative speed moves forward")
    {
        m.desc.states[A].speed = -1.0f;
        m.desc.states[A].transitions = {AtExitTime(B, 0.5f, 0.4f)};
        m.Start();
        m.Step(1, 0.7);
        m.Check(A, 0.7, B, 0.2, 0.5);
    }
}

TEST_CASE("animator state machine: unusable transitions never start")
{
    Machine m;
    SUBCASE("the parameter is missing")
    {
        m.desc.states[A].transitions = {
            Transition(B, {{.parameter = -1, .mode = AnimatorConditionMode::If}}),
            Transition(B, {{.parameter = -1, .mode = AnimatorConditionMode::IfNot}}),
            Transition(B, {{.parameter = 100, .mode = AnimatorConditionMode::NotEqual, .threshold = 1.0f}})};
    }
    SUBCASE("there is neither a condition nor an exit time")
    {
        m.desc.states[A].transitions = {Transition(B, {})};
        m.desc.any_state_transitions = {Transition(C, {})};
    }
    m.Start();
    m.Step(10, 1.0);
    m.Check(A, 10.0);
}

TEST_CASE("animator state machine: a duration can be relative to the source")
{
    Machine m;
    m.lengths[A] = 2.0f;
    m.desc.states[A].transitions = {Relative(Transition(B, {If(GO)}))};
    m.Start();
    m.Step(1, 0.1);
    m.Set(GO, true);
    m.Step(2, 0.1);
    m.CheckNext(B, 0.1, 0.1);
}

TEST_CASE("animator state machine: a relative duration follows the source speed")
{
    for (const auto& [speed, weight] : {std::pair{0.0f, 0.0}, {0.5f, 0.1}, {2.0f, 0.4}, {-1.0f, 0.2}})
    {
        for (const bool uses_parameter : {false, true})
        {
            CAPTURE(speed);
            CAPTURE(uses_parameter);
            Machine m;
            m.desc.states[A].transitions = {Relative(Transition(B, {If(GO)}))};
            m.desc.states[A].speed_parameter = RATE;
            m.desc.states[A].speed = uses_parameter ? 1.0f : speed;
            m.Start();
            m.SetRate(uses_parameter ? speed : 1.0f);
            m.Step(1, 0.1);
            m.Set(GO, true);
            m.Step(2, 0.1);
            m.CheckNext(B, 0.1, weight);
        }
    }
}

TEST_CASE("animator state machine: a relative duration follows a changing parameter")
{
    Machine m;
    m.desc.states[A].speed_parameter = RATE;
    m.desc.states[A].transitions = {Relative(Transition(B, {If(GO)}, 0.8f))};
    m.Start();
    m.Set(GO, true);
    m.Step(1, 0.1);
    double next_progress = 0.0;
    for (const auto& [rate, weight] : {std::pair{1.0f, 0.125}, {2.0f, 0.375}, {0.0f, 0.375}, {1.0f, 0.5}})
    {
        m.SetRate(rate);
        m.Step(1, 0.1);
        next_progress += 0.1;
        m.CheckNext(B, next_progress, weight);
    }
}

TEST_CASE("animator state machine: a relative duration carries the exit time over")
{
    Machine m;
    m.desc.states[A].transitions = {Relative(AtExitTime(B, 0.5f, 0.4f))};
    SUBCASE("a slow source")
    {
        m.desc.states[A].speed = 0.5f;
        m.Start();
        m.Step(1, 1.2);
        m.Check(A, 0.6, B, 0.2, 0.25);
    }
    SUBCASE("a fast source")
    {
        m.desc.states[A].speed = 2.0f;
        m.Start();
        m.Step(1, 0.3);
        m.Check(A, 0.6, B, 0.05, 0.25);
    }
}

TEST_CASE("animator state machine: a relative duration keeps running after an interruption")
{
    Machine m;
    m.desc.states[A].speed = 2.0f;
    m.desc.states[A].transitions = {Relative(Transition(C, {If(HIT)})),
                                    With(Transition(B, {If(JUMP)}), TransitionInterruptionSource::CurrentState)};
    m.Start();
    m.Set(JUMP, true);
    m.Step(2, 0.1);
    m.Check(A, 0.4, B, 0.1, 0.2);
    m.Set(HIT, true);
    for (int32_t i = 0; i < 3; ++i)
    {
        m.Step(1, 0.1);
        m.Check(A, 0.6, C, 0.1 * i, 0.4 * i);
    }
}

TEST_CASE("animator state machine: the playback speed changes a relative duration")
{
    for (const auto& [speed, weight, progress] : {std::array{0.5, 0.1, 0.05}, {2.0, 0.4, 0.2}})
    {
        Machine m;
        m.desc.states[A].transitions = {Relative(Transition(B, {If(GO)}))};
        m.Start();
        m.Set(GO, true);
        m.Step(2, 0.1, static_cast<float>(speed));
        m.CheckNext(B, progress, weight);
    }
}

TEST_CASE("animator state machine: an offset moves the next state")
{
    Machine m;
    m.lengths[B] = 2.0f;
    m.desc.states[A].transitions = {WithOffset(Transition(B, {If(GO)}), 0.25f)};
    m.Start();
    m.Step(1, 0.1);
    m.Set(GO, true);
    m.Step(1, 0.1);
    m.CheckNext(B, 0.25, 0.0);
    m.Step(1, 0.1);
    m.CheckNext(B, 0.3, 0.2);
}

TEST_CASE("animator state machine: a state speed does not change a fixed duration")
{
    SUBCASE("an exit time")
    {
        Machine m;
        m.desc.states[A].speed = 2.0f;
        m.desc.states[A].transitions = {AtExitTime(B, 0.5f, 0.4f)};
        m.Start();
        m.Step(1, 0.35);
        m.Check(A, 0.7, B, 0.1, 0.25);
    }
    SUBCASE("a condition")
    {
        for (const float speed : {0.0f, 0.5f, 2.0f})
        {
            CAPTURE(speed);
            Machine m;
            m.desc.states[A].speed = speed;
            m.desc.states[A].transitions = {Transition(B, {If(GO)})};
            m.Start();
            m.Step(1, 0.1);
            m.Set(GO, true);
            m.Step(2, 0.1);
            m.CheckNext(B, 0.1, 0.2);
        }
    }
}

TEST_CASE("animator state machine: the playback speed changes both")
{
    Machine m;
    m.desc.states[A].transitions = {AtExitTime(B, 0.5f, 0.4f)};
    m.Start();
    SUBCASE("a fast playback")
    {
        m.Step(1, 0.35, 2.0f);
        m.Check(A, 0.7, B, 0.2, 0.5);
    }
    SUBCASE("unusable speeds stop the playback")
    {
        for (const float speed : {-1.0f, NOT_A_NUMBER, INFINITE_VALUE})
        {
            m.Step(1, 0.35, speed);
            m.Check(A, 0.0);
        }
    }
}

TEST_CASE("animator state machine: a speed parameter multiplies the speed")
{
    Machine m;
    m.desc.states[A].speed = 2.0f;
    m.desc.states[A].speed_parameter = RATE;
    m.Start();
    m.SetRate(0.5f);
    m.Step(1, 0.3);
    m.Check(A, 0.3);
}

TEST_CASE("animator state machine: a negative speed plays backwards")
{
    Machine m;
    m.desc.states[A].speed = -1.0f;
    m.Start();
    m.Step(1, 0.25);
    m.Check(A, 0.25);
    CHECK(IsNear(m.machine.GetClipTime(m.Output().current), 0.75));
    m.Step(1, 1.0);
    m.Check(A, 1.25);
    CHECK(IsNear(m.machine.GetClipTime(m.Output().current), 0.75));
}

TEST_CASE("animator state machine: a negative parameter moves the progress back")
{
    struct Row
    {
        float speed;
        bool loop;
        double first_time;
        double second_time;
    };
    for (const Row& row : {Row{1.0f, true, 0.8, 0.6}, Row{1.0f, false, 0.0, 0.0}, Row{-1.0f, true, 0.2, 0.4},
                           Row{-1.0f, false, 1.0, 1.0}})
    {
        CAPTURE(row.speed);
        CAPTURE(row.loop);
        Machine m;
        m.desc.states[A].speed = row.speed;
        m.desc.states[A].speed_parameter = RATE;
        m.desc.states[A].loop = row.loop;
        m.Start();
        m.SetRate(-1.0f);
        m.Step(1, 0.2);
        m.Check(A, -0.2);
        CHECK(IsNear(m.machine.GetClipTime(m.Output().current), row.first_time));
        m.Step(1, 0.2);
        m.Check(A, -0.4);
        CHECK(IsNear(m.machine.GetClipTime(m.Output().current), row.second_time));
    }
}

TEST_CASE("animator state machine: changing the sign keeps the pose continuous")
{
    Machine m;
    m.desc.states[A].speed_parameter = RATE;
    m.Start();
    m.Step(1, 0.3);
    m.Check(A, 0.3);
    CHECK(IsNear(m.machine.GetClipTime(m.Output().current), 0.3));
    m.SetRate(-1.0f);
    for (const double expected : {0.2, 0.1})
    {
        m.Step(1, 0.1);
        m.Check(A, expected);
        CHECK(IsNear(m.machine.GetClipTime(m.Output().current), expected));
    }
}

TEST_CASE("animator state machine: without loop the last pose stays")
{
    Machine m;
    m.desc.states[A].loop = false;
    m.Start();
    m.Step(2, 0.8);
    m.Check(A, 1.6);
    CHECK(IsNear(m.machine.GetClipTime(m.Output().current), 1.0));
}

TEST_CASE("animator state machine: the clip time uses the motion length")
{
    Machine m;
    m.lengths[A] = 2.0f;
    m.Start();
    m.Step(1, 2.5);
    m.Check(A, 1.25);
    CHECK(IsNear(m.machine.GetClipTime(m.Output().current), 0.5));
}

TEST_CASE("animator state machine: a trigger is used once")
{
    Machine m;
    m.desc.states[A].transitions = {Transition(B, {If(JUMP)})};
    m.desc.states[B].transitions = {Transition(C, {If(JUMP)})};
    m.Start();
    m.Set(JUMP, true);
    m.Step(1, 0.25);
    m.CheckNext(B, 0.0, 0.0);
    CHECK_FALSE(m.Get(JUMP));
    m.Step(1, 0.25);
    SUBCASE("it does not start the next transition")
    {
        m.Step(2, 0.25);
        m.Check(B, 0.75);
    }
    SUBCASE("a trigger set during the transition waits")
    {
        m.Set(JUMP, true);
        m.Step(1, 0.25);
        m.Check(B, 0.5);
        CHECK(m.Get(JUMP));
        m.Step(1, 0.25);
        m.Check(B, 0.75, C, 0.0, 0.0);
        CHECK_FALSE(m.Get(JUMP));
    }
}

TEST_CASE("animator state machine: a trigger waits for the other conditions")
{
    Machine m;
    m.desc.states[A].transitions = {Transition(B, {If(JUMP), If(GO)})};
    m.Start();
    m.Set(JUMP, true);
    for (int32_t i = 1; i <= 3; ++i)
    {
        m.Step(1, 0.1);
        m.Check(A, 0.1 * i);
        CHECK(m.Get(JUMP));
    }
    m.Set(GO, true);
    m.Step(1, 0.1);
    m.Check(A, 0.4, B, 0.0, 0.0);
    CHECK_FALSE(m.Get(JUMP));
}

TEST_CASE("animator state machine: an interruption blends from the held pose")
{
    Machine m;
    m.desc.states[A].transitions = {Transition(C, {If(HIT)}, 0.4f), Transition(B, {If(JUMP)})};
    m.desc.states[A].transitions[1].interruption_source = TransitionInterruptionSource::CurrentState;
    m.Start();
    m.Set(JUMP, true);
    m.Step(3, 0.125);
    m.Check(A, 0.375, B, 0.25, 0.5);
    m.Set(HIT, true);
    m.Step(1, 0.125);
    CHECK(m.machine.GetOutput().should_hold_pose);
    CHECK(m.machine.GetOutput().blends_from_held_pose);
    m.Check(A, 0.5, C, 0.0, 0.0);
    m.Step(1, 0.1);
    CHECK_FALSE(m.machine.GetOutput().should_hold_pose);
    CHECK(m.machine.GetOutput().blends_from_held_pose);
    // 止めた姿勢は A と B が 0.5 ずつなので、重みは 0.375、0.375、0.25 になる。
    m.Check(A, 0.5, C, 0.1, 0.25);
    m.Step(3, 0.1);
    m.Check(C, 0.4);
    m.CheckFlags(true, false, false);
}

TEST_CASE("animator state machine: interruption source decides who interrupts")
{
    using Source = TransitionInterruptionSource;
    struct Row
    {
        Source source;
        bool ordered;
        bool current_interrupts;
        bool next_interrupts;
    };
    constexpr std::array ROWS = {Row{Source::None, true, false, false}, Row{Source::CurrentState, true, true, false},
                                 Row{Source::NextState, true, false, true},
                                 Row{Source::CurrentStateThenNextState, false, true, true},
                                 Row{Source::NextStateThenCurrentState, true, true, true}};

    const auto start = [](Machine& m, const Row& row, Parameter current_condition) {
        m.desc.states[A].transitions = {Transition(C, {If(current_condition)}, 0.4f),
                                        With(Transition(B, {If(JUMP)}), row.source, row.ordered)};
        m.desc.states[B].transitions = {Transition(C, {If(HIT)}, 0.4f)};
        m.Start();
        m.Set(JUMP, true);
        m.Step(3, 0.1);
        m.Check(A, 0.3, B, 0.2, 0.4);
    };

    for (const Row& row : ROWS)
    {
        CAPTURE(static_cast<int32_t>(row.source));
        for (const Parameter condition : {OTHER, HIT})
        {
            CAPTURE(static_cast<int32_t>(condition));
            Machine m;
            start(m, row, OTHER);
            m.Set(condition, true);
            m.Step(1, 0.1);
            if (condition == OTHER ? row.current_interrupts : row.next_interrupts)
                m.Check(A, 0.4, C, 0.0, 0.0);
            else
                m.Check(A, 0.4, B, 0.3, 0.6);
        }
        if (row.current_interrupts && row.next_interrupts)
        {
            Machine m;
            start(m, row, KICK);
            m.Set(KICK, true);
            m.Set(HIT, true);
            m.Step(1, 0.1);
            m.Check(A, 0.4, C, 0.0, 0.0);
            const bool uses_current = row.source == Source::CurrentStateThenNextState;
            CHECK(m.Get(KICK) == !uses_current);
            CHECK(m.Get(HIT) == uses_current);
        }
    }
}

TEST_CASE("animator state machine: any state interrupts unless the source is none")
{
    using Source = TransitionInterruptionSource;
    for (const Source source : {Source::None, Source::CurrentState, Source::NextState,
                                Source::CurrentStateThenNextState, Source::NextStateThenCurrentState})
    {
        for (const bool ordered : {true, false})
        {
            for (const bool has_kick : {false, true})
            {
                CAPTURE(static_cast<int32_t>(source));
                CAPTURE(ordered);
                CAPTURE(has_kick);
                Machine m;
                m.desc.any_state_transitions = {Transition(C, {If(GO)}, 0.4f)};
                m.desc.states[A].transitions = {With(Transition(B, {If(JUMP)}), source, ordered)};
                if (has_kick)
                {
                    m.desc.states[A].transitions.insert(m.desc.states[A].transitions.begin(),
                                                        Transition(C, {If(KICK)}));
                }
                m.Start();
                m.Set(JUMP, true);
                m.Step(3, 0.1);
                m.Set(GO, true);
                m.Set(KICK, has_kick);
                m.Step(1, 0.1);
                if (source == Source::None)
                    m.Check(A, 0.4, B, 0.3, 0.6);
                else
                    m.Check(A, 0.4, C, 0.0, 0.0);
                CHECK(m.Get(KICK) == has_kick);
            }
        }
    }
}

TEST_CASE("animator state machine: an any state transition is interrupted by the ones above it")
{
    using Source = TransitionInterruptionSource;
    enum class Place : uint8_t
    {
        AboveAnyState,
        BelowAnyState,
        SourceState,
        NextState
    };
    for (const Source source : INTERRUPTING_SOURCES)
    {
        for (const bool ordered : {true, false})
        {
            for (const Place place : {Place::AboveAnyState, Place::BelowAnyState, Place::SourceState, Place::NextState})
            {
                CAPTURE(static_cast<int32_t>(source));
                CAPTURE(ordered);
                CAPTURE(static_cast<int32_t>(place));
                Machine m;
                const AnimatorTransitionDesc to_c = Transition(C, {If(HIT)}, 0.4f);
                auto& any_state = m.desc.any_state_transitions;
                any_state = {With(Transition(B, {If(JUMP)}), source, ordered)};
                bool expected = !ordered;
                switch (place)
                {
                case Place::AboveAnyState:
                    any_state.insert(any_state.begin(), to_c);
                    expected = true;
                    break;
                case Place::BelowAnyState:
                    any_state.push_back(to_c);
                    break;
                case Place::SourceState:
                    m.desc.states[A].transitions = {to_c};
                    expected = expected && source != Source::NextState;
                    break;
                case Place::NextState:
                    m.desc.states[B].transitions = {to_c};
                    expected = expected && source != Source::CurrentState;
                    break;
                }
                m.Start();
                m.Set(JUMP, true);
                m.Step(3, 0.1);
                m.Set(HIT, true);
                m.Step(1, 0.1);
                if (expected)
                    m.Check(A, 0.4, C, 0.0, 0.0);
                else
                    m.Check(A, 0.4, B, 0.3, 0.6);
            }
        }
    }
}

TEST_CASE("animator state machine: an exit time interrupts from the source or the next state")
{
    struct Row
    {
        bool from_next;
        float speed_a;
        float speed_b;
        int32_t update;
        double progress;
        double elapsed;
        double fixed_elapsed;
        double relative_elapsed;
    };
    constexpr std::array ROWS = {
        Row{true, 1.0f, 1.0f, 5, 0.05, 0.05, 0.15, 0.15},  Row{true, 1.0f, 2.0f, 4, 0.15, 0.15, 0.25, 0.25},
        Row{true, 1.0f, 0.5f, 7, 0.0, 0.0, 0.1, 0.1},      Row{true, 2.0f, 1.0f, 5, 0.025, 0.025, 0.125, 0.225},
        Row{true, 0.5f, 1.0f, 5, 0.1, 0.1, 0.2, 0.15},     Row{true, 0.0f, 1.0f, 5, 0.0, 0.05, 0.15, 0.05},
        Row{false, 1.0f, 1.0f, 8, 0.05, 0.05, 0.15, 0.15}, Row{false, 2.0f, 1.0f, 4, 0.025, 0.025, 0.125, 0.225},
        Row{false, 0.5f, 1.0f, 15, 0.0, 0.0, 0.1, 0.05}};
    for (const Row& row : ROWS)
    {
        for (const bool relative : {false, true})
        {
            CAPTURE(row.from_next);
            CAPTURE(row.speed_a);
            CAPTURE(row.speed_b);
            CAPTURE(relative);
            Machine m;
            m.desc.states[A].speed = row.speed_a;
            m.desc.states[B].speed = row.speed_b;
            const AnimatorTransitionDesc to_b = Transition(B, {If(GO)}, LONG_DURATION);
            if (row.from_next)
            {
                m.desc.states[A].transitions = {With(to_b, TransitionInterruptionSource::NextState)};
                m.desc.states[B].transitions = {Relative(AtExitTime(C, 0.25f, LONG_DURATION), relative)};
            }
            else
            {
                m.desc.states[A].transitions = {Relative(AtExitTime(C, 0.75f, LONG_DURATION), relative),
                                                With(to_b, TransitionInterruptionSource::CurrentState)};
            }
            m.Start();
            m.Set(GO, true);
            m.Step(row.update - 1, 0.1);
            CHECK(m.NextState() == B);
            m.Step(1, 0.1);
            m.CheckLongTransitionToC(row.progress, row.elapsed);
            m.CheckFlags(false, true, true);
            m.Step(1, 0.1);
            m.CheckLongTransitionToC(row.progress + 0.1, relative ? row.relative_elapsed : row.fixed_elapsed);
        }
    }
}

namespace
{
    // C への Exit Time の遷移を置く一覧。
    enum class ExitTimePlace : uint8_t
    {
        SourceState,
        AnyState,
        NextState
    };

    // A → B（Go、LONG_DURATION）の途中に、C への Exit Time 0.75 の遷移が割り込む形にする。
    void SetUpExitTimeInterruption(Machine& m, ExitTimePlace place, bool relative)
    {
        const AnimatorTransitionDesc to_c = Relative(AtExitTime(C, 0.75f, LONG_DURATION), relative);
        const AnimatorTransitionDesc to_b =
            With(Transition(B, {If(GO)}, LONG_DURATION), place == ExitTimePlace::NextState
                                                             ? TransitionInterruptionSource::NextState
                                                             : TransitionInterruptionSource::CurrentState);
        m.desc.states[A].transitions = {to_b};
        if (place == ExitTimePlace::SourceState)
            m.desc.states[A].transitions = {to_c, to_b};
        if (place == ExitTimePlace::AnyState)
            m.desc.any_state_transitions = {to_c};
        if (place == ExitTimePlace::NextState)
            m.desc.states[B].transitions = {to_c};
        m.Start();
        m.Set(GO, true);
    }

    // 最後の更新の前まで進め、まだ B への遷移の途中であることを見てから、最後の更新をする。
    void StepToLast(Machine& m, const std::vector<double>& deltas)
    {
        for (size_t i = 0; i + 1 < deltas.size(); ++i)
            m.Step(1, deltas[i]);
        CHECK(m.NextState() == B);
        m.Step(1, deltas.back());
    }
}

TEST_CASE("animator state machine: an interrupting exit time counts the cycle lengths")
{
    struct Row
    {
        bool from_next;
        std::vector<float> lengths;
        float speed_a;
        float speed_b;
        std::vector<double> deltas;
        double progress;
        double elapsed;
    };
    const std::vector<Row> rows = {
        {false, {1, 1, 1}, 1, 1, {0.73, 0.1}, 0.08, 0.08},      {false, {2, 1, 1}, 1, 1, {1.43, 0.1}, 0.03, 0.03},
        {false, {1, 1, 2}, 1, 1, {0.73, 0.1}, 0.04, 0.08},      {false, {1, 1, 1}, -2, 1, {0.33, 0.1}, 0.055, 0.055},
        {true, {2, 1, 1}, 1, 1, {0.1, 0.8, 0.1}, 0.1, 0.1},     {true, {2, 1, 1}, 2, 1, {0.1, 0.8, 0.1}, 0.05, 0.05},
        {true, {1, 2, 1}, 1, 2, {0.1, 0.8, 0.1}, 0.05, 0.05},   {true, {1, 1, 2}, 1, 1, {0.1, 0.8, 0.1}, 0.025, 0.05},
        {true, {1, 1, 1}, -2, 1, {0.1, 0.8, 0.1}, 0.025, 0.025}};
    for (const ExitTimePlace place : {ExitTimePlace::SourceState, ExitTimePlace::AnyState, ExitTimePlace::NextState})
    {
        for (const bool relative : {false, true})
        {
            CAPTURE(static_cast<int32_t>(place));
            CAPTURE(relative);
            for (const Row& row : rows)
            {
                if (row.from_next != (place == ExitTimePlace::NextState))
                    continue;
                CAPTURE(row.speed_a);
                CAPTURE(row.progress);
                Machine m;
                m.lengths = row.lengths;
                m.desc.states[A].speed = row.speed_a;
                m.desc.states[B].speed = row.speed_b;
                SetUpExitTimeInterruption(m, place, relative);
                StepToLast(m, row.deltas);
                m.CheckLongTransitionToC(row.progress, row.elapsed);
            }

            // 元の状態の進みが減るあいだ、元の状態と Any State の点は過ぎない。次の状態の点は過ぎる。
            Machine m;
            m.desc.states[A].speed_parameter = RATE;
            SetUpExitTimeInterruption(m, place, relative);
            m.SetRate(-2.0f);
            StepToLast(m, {0.1, 0.8, 0.1});
            if (place == ExitTimePlace::NextState)
                m.CheckLongTransitionToC(0.025, 0.025);
            else
                CHECK(m.NextState() == B);
        }
    }
}

TEST_CASE("animator state machine: the destination speed moves the starting progress")
{
    SUBCASE("an ordinary start")
    {
        struct Row
        {
            float value;
            double speed_progress;
            double parameter_progress;
        };
        for (const Row& row :
             {Row{2.0f, 0.16, 0.16}, Row{0.5f, 0.04, 0.04}, Row{0.0f, 0.0, 0.0}, Row{-2.0f, 0.16, -0.16}})
        {
            for (const bool uses_parameter : {false, true})
            {
                for (const float offset : {0.0f, 0.3f})
                {
                    CAPTURE(row.value);
                    CAPTURE(uses_parameter);
                    CAPTURE(offset);
                    Machine m;
                    m.desc.states[C].speed = uses_parameter ? 1.0f : row.value;
                    m.desc.states[C].speed_parameter = uses_parameter ? RATE : -1;
                    m.desc.states[A].transitions = {WithOffset(AtExitTime(C, 0.75f, LONG_DURATION), offset)};
                    m.desc.states[A].transitions[0].conditions = {If(HIT)};
                    m.Start();
                    if (uses_parameter)
                        m.SetRate(row.value);
                    m.Step(1, 0.23);
                    m.Step(1, 0.1);
                    m.Set(HIT, true);
                    m.Step(4, 0.1);
                    m.Check(A, 0.73);
                    m.Step(1, 0.1);
                    m.CheckLongTransitionToC(static_cast<double>(offset) +
                                                 (uses_parameter ? row.parameter_progress : row.speed_progress),
                                             0.08);
                }
            }
        }
    }
    SUBCASE("an interruption")
    {
        for (const ExitTimePlace place :
             {ExitTimePlace::SourceState, ExitTimePlace::AnyState, ExitTimePlace::NextState})
        {
            CAPTURE(static_cast<int32_t>(place));
            Machine m;
            m.desc.states[C].speed = 2.0f;
            SetUpExitTimeInterruption(m, place, false);
            if (place == ExitTimePlace::NextState)
            {
                StepToLast(m, {0.1, 0.8, 0.1});
                m.CheckLongTransitionToC(0.1, 0.05);
            }
            else
            {
                StepToLast(m, {0.73, 0.1});
                m.CheckLongTransitionToC(0.16, 0.08);
            }
        }
    }
}

TEST_CASE("animator state machine: the next state exit time looks back by this update")
{
    SUBCASE("the next state starts past the offset")
    {
        struct Row
        {
            float offset;
            float exit_time;
            std::vector<double> deltas;
            bool interrupts;
        };
        const std::vector<Row> rows = {{0.0f, 0.05f, {0.01, 0.01, 0.1}, true},
                                       {0.3f, 0.35f, {0.01, 0.01, 0.1}, true},
                                       {0.3f, 0.45f, {0.01, 0.01, 0.1, 0.1}, true},
                                       {0.3f, 0.05f, {0.01, 0.01, 0.1, 0.1}, false}};
        for (const Row& row : rows)
        {
            for (const bool relative : {false, true})
            {
                for (const bool starts_by_interruption : {false, true})
                {
                    CAPTURE(row.offset);
                    CAPTURE(row.exit_time);
                    CAPTURE(relative);
                    CAPTURE(starts_by_interruption);
                    Machine m;
                    m.desc.states[A].transitions = {WithOffset(
                        With(AtExitTime(B, 0.5f, LONG_DURATION), TransitionInterruptionSource::NextState), row.offset)};
                    m.desc.states[B].transitions = {Relative(AtExitTime(C, row.exit_time, LONG_DURATION), relative)};
                    if (starts_by_interruption)
                    {
                        m.desc.states[A].transitions.push_back(
                            With(Transition(C, {If(GO)}, LONG_DURATION), TransitionInterruptionSource::CurrentState));
                    }
                    m.Start();
                    m.Set(GO, true);
                    if (starts_by_interruption)
                    {
                        m.Step(1, 0.1);
                        CHECK(m.NextState() == C);
                        m.Step(1, 0.5);
                    }
                    else
                    {
                        m.Step(1, 0.6);
                    }
                    m.CheckNext(B, static_cast<double>(row.offset) + 0.1, 0.1 / LONG_DURATION);
                    StepToLast(m, row.deltas);
                    if (row.interrupts)
                        m.CheckLongTransitionToC(0.07, 0.07);
                    else
                        CHECK(m.NextState() == B);
                }
            }
        }
    }
    SUBCASE("the next state starts at the offset")
    {
        struct Row
        {
            float offset;
            float exit_time;
            double delta;
            int32_t update;
            double progress;
        };
        // Exit Time 1 だけ 0.125 秒にする。0.1 を 10 回足した double は 1 に届かず、1 回遅れるため。
        for (const Row& row : {Row{0.0f, 0.0f, 0.1, 1, 0.0}, Row{0.0f, 0.95f, 0.1, 11, 0.05},
                               Row{0.0f, 1.0f, 0.125, 9, 0.0}, Row{0.02f, 0.01f, 0.1, 1, 0.01}})
        {
            for (const bool relative : {false, true})
            {
                CAPTURE(row.offset);
                CAPTURE(row.exit_time);
                CAPTURE(relative);
                Machine m;
                m.desc.states[A].transitions = {WithOffset(
                    With(Transition(B, {If(GO)}, LONG_DURATION), TransitionInterruptionSource::NextState), row.offset)};
                m.desc.states[B].transitions = {Relative(AtExitTime(C, row.exit_time, LONG_DURATION), relative)};
                m.Start();
                m.Set(GO, true);
                m.Step(row.update, row.delta);
                CHECK(m.NextState() == B);
                m.Step(1, row.delta);
                m.CheckLongTransitionToC(row.progress, row.progress);
            }
        }
    }
}

TEST_CASE("animator state machine: a zero length condition interrupts and finishes at once")
{
    for (const bool relative : {false, true})
    {
        CAPTURE(relative);
        Machine m;
        m.desc.states[A].transitions = {Relative(Transition(C, {If(HIT)}, 0.0f), relative),
                                        With(Transition(B, {If(JUMP)}), TransitionInterruptionSource::CurrentState)};
        m.Start();
        m.Set(JUMP, true);
        m.Step(3, 0.1);
        m.Check(A, 0.3, B, 0.2, 0.4);
        m.Set(HIT, true);
        m.Step(1, 0.1);
        m.Check(C, 0.0);
        m.CheckFlags(true, false, false);
        m.Step(1, 0.1);
        m.Check(C, 0.1);
        m.CheckFlags(false, false, false);
    }
}

TEST_CASE("animator state machine: a zero length exit time interrupts and finishes at once")
{
    struct Row
    {
        bool from_next;
        float speed_a;
        double delta;
        int32_t update;
        double progress;
    };
    for (const Row& row : {Row{false, 1.0f, 0.1, 8, 0.05}, Row{false, 1.0f, 0.125, 6, 0.0},
                           Row{true, 1.0f, 0.1, 5, 0.05}, Row{true, 0.0f, 0.1, 5, 0.0}})
    {
        for (const bool relative : {false, true})
        {
            CAPTURE(row.from_next);
            CAPTURE(row.speed_a);
            CAPTURE(row.delta);
            CAPTURE(relative);
            Machine m;
            m.desc.states[A].speed = row.speed_a;
            const AnimatorTransitionDesc to_b = Transition(B, {If(GO)}, LONG_DURATION);
            if (row.from_next)
            {
                m.desc.states[A].transitions = {With(to_b, TransitionInterruptionSource::NextState)};
                m.desc.states[B].transitions = {Relative(AtExitTime(C, 0.25f, 0.0f), relative)};
            }
            else
            {
                m.desc.states[A].transitions = {Relative(AtExitTime(C, 0.75f, 0.0f), relative),
                                                With(to_b, TransitionInterruptionSource::CurrentState)};
            }
            m.Start();
            m.Set(GO, true);
            m.Step(row.update - 1, row.delta);
            CHECK(m.NextState() == B);
            m.Step(1, row.delta);
            m.Check(C, row.progress);
            m.CheckFlags(true, false, false);
            m.Step(1, row.delta);
            m.Check(C, row.progress + row.delta);
            m.CheckFlags(false, false, false);
        }
    }
}

TEST_CASE("animator state machine: the source state stays after an interruption")
{
    Machine m;
    m.desc.states[A].transitions = {With(Transition(B, {If(JUMP)}), TransitionInterruptionSource::NextState),
                                    Transition(B, {If(OTHER)})};
    m.desc.states[B].transitions = {With(Transition(C, {If(HIT)}, 0.4f), TransitionInterruptionSource::CurrentState)};
    m.Start();
    m.Set(JUMP, true);
    m.Step(2, 0.1);
    m.Set(HIT, true);
    m.Step(1, 0.1);
    m.Check(A, 0.3, C, 0.0, 0.0);
    m.Step(1, 0.1);
    m.Check(A, 0.3, C, 0.1, 0.25);
    m.Set(OTHER, true);
    m.Step(1, 0.1);
    m.Check(A, 0.3, B, 0.0, 0.0);
    m.CheckFlags(false, true, true);
}

TEST_CASE("animator state machine: ordered interruption stops at the current transition")
{
    for (const bool ordered : {true, false})
    {
        CAPTURE(ordered);
        Machine m;
        m.desc.states[A].transitions = {
            With(Transition(B, {If(JUMP)}), TransitionInterruptionSource::CurrentState, ordered),
            Transition(C, {If(OTHER)})};
        m.Start();
        m.Set(JUMP, true);
        m.Step(2, 0.1);
        m.Set(OTHER, true);
        m.Step(1, 0.1);
        if (ordered)
            m.Check(A, 0.3, B, 0.2, 0.4);
        else
            m.Check(A, 0.3, C, 0.0, 0.0);
    }
}

TEST_CASE("animator state machine: ordered interruption also hides the next state")
{
    Machine m;
    m.desc.states[A].transitions = {
        With(Transition(B, {If(JUMP)}), TransitionInterruptionSource::CurrentStateThenNextState),
        Transition(C, {If(OTHER)})};
    m.desc.states[B].transitions = {Transition(C, {If(HIT)})};
    m.Start();
    m.Set(JUMP, true);
    m.Step(2, 0.1);
    CHECK_FALSE(m.Get(JUMP));
    m.Set(HIT, true);
    m.Step(1, 0.1);
    m.Check(A, 0.3, B, 0.2, 0.4);
    CHECK(m.Get(HIT));
}

TEST_CASE("animator state machine: without ordering a true condition restarts itself")
{
    Machine m;
    m.desc.states[A].transitions = {With(Transition(B, {If(GO)}), TransitionInterruptionSource::CurrentState, false)};
    m.Start();
    m.Set(GO, true);
    for (const double progress : {0.1, 0.2, 0.2})
    {
        m.Step(1, 0.1);
        m.Check(A, progress, B, 0.0, 0.0);
    }
}

TEST_CASE("animator state machine: none blocks any state until the end")
{
    Machine m;
    m.desc.any_state_transitions = {Transition(C, {If(GO)})};
    m.desc.states[A].transitions = {Transition(B, {If(JUMP)})};
    m.Start();
    m.Set(JUMP, true);
    m.Step(2, 0.1);
    m.Set(GO, true);
    m.Step(3, 0.1);
    m.Check(A, 0.5, B, 0.4, 0.8);
    m.Step(1, 0.1);
    m.Check(B, 0.5);
    m.Step(1, 0.1);
    m.Check(B, 0.6, C, 0.0, 0.0);
}

TEST_CASE("animator state machine: a transition to the same state restarts")
{
    Machine m;
    SUBCASE("a transition of the state")
    {
        m.desc.states[A].transitions = {Transition(A, {If(JUMP)}, 0.4f)};
        m.Start();
        m.Set(JUMP, true);
        m.Step(2, 0.1);
        m.Check(A, 0.2, A, 0.1, 0.25);
    }
    SUBCASE("any state with the self setting off")
    {
        m.desc.any_state_transitions = {WithoutSelf(Transition(A, {If(GO)}))};
        m.Start();
        m.Set(GO, true);
        m.Step(2, 0.1);
        m.Check(A, 0.2);
    }
}

TEST_CASE("animator state machine: a blocked self transition keeps its trigger")
{
    Machine m;
    m.desc.any_state_transitions = {WithoutSelf(Transition(A, {If(JUMP)}))};
    m.Start();
    m.Set(JUMP, true);
    m.Step(2, 0.1);
    m.Check(A, 0.2);
    CHECK(m.Get(JUMP));
}

TEST_CASE("animator state machine: an interruption ignores the self setting")
{
    for (const TransitionInterruptionSource source : INTERRUPTING_SOURCES)
    {
        for (const bool ordered : {true, false})
        {
            for (const int32_t destination : {A, B})
            {
                CAPTURE(static_cast<int32_t>(source));
                CAPTURE(ordered);
                CAPTURE(destination);
                Machine m;
                m.desc.any_state_transitions = {WithoutSelf(Transition(destination, {If(KICK)}))};
                m.desc.states[A].transitions = {With(Transition(B, {If(JUMP)}, 0.4f), source, ordered)};
                m.Start();
                m.Set(JUMP, true);
                m.Step(2, 0.1);
                m.Check(A, 0.2, B, 0.1, 0.25);
                m.Set(KICK, true);
                m.Step(1, 0.1);
                m.Check(A, 0.3, destination, 0.0, 0.0);
                m.Step(1, 0.1);
                m.Check(A, 0.3, destination, 0.1, 0.2);
            }
        }
    }
}

TEST_CASE("animator state machine: a self setting does not stop a restart")
{
    for (const bool ordered : {false, true})
    {
        CAPTURE(ordered);
        Machine m;
        m.desc.any_state_transitions = {
            WithoutSelf(With(Transition(B, {If(GO)}), TransitionInterruptionSource::CurrentState, ordered))};
        m.Start();
        m.Set(GO, true);
        for (int32_t i = 0; i < 3; ++i)
        {
            m.Step(1, 0.1);
            m.CheckNext(B, ordered ? 0.1 * i : 0.0, ordered ? 0.2 * i : 0.0);
        }
    }
}

TEST_CASE("animator state machine: exit uses the entry conditions")
{
    for (const bool other : {true, false})
    {
        CAPTURE(other);
        Machine m;
        m.desc.entry_transitions = {{.destination = C, .conditions = {If(OTHER)}}};
        m.desc.states[A].transitions = {Transition(AnimatorTransitionDesc::EXIT, {If(GO)})};
        m.Start();
        m.Step(1, 0.1);
        m.Set(OTHER, other);
        m.Set(GO, true);
        m.Step(1, 0.1);
        m.Check(A, 0.2, other ? C : A, 0.0, 0.0);
        m.Step(1, 0.1);
        m.Check(A, 0.3, other ? C : A, 0.1, 0.2);
    }
}

TEST_CASE("animator state machine: exit uses up the entry trigger")
{
    Machine m;
    m.desc.entry_transitions = {{.destination = C, .conditions = {If(JUMP)}}};
    m.desc.states[A].transitions = {Transition(AnimatorTransitionDesc::EXIT, {If(GO)})};
    m.Start();
    m.Step(1, 0.1);
    m.Set(JUMP, true);
    m.Set(GO, true);
    m.Step(1, 0.1);
    m.Check(A, 0.2, C, 0.0, 0.0);
    CHECK_FALSE(m.Get(JUMP));
}

TEST_CASE("animator state machine: exit and entry share one trigger")
{
    Machine m;
    m.desc.entry_transitions = {{.destination = C, .conditions = {If(JUMP)}}};
    m.desc.states[A].transitions = {Transition(AnimatorTransitionDesc::EXIT, {If(JUMP)})};
    m.Start();
    m.Step(1, 0.1);
    m.Set(JUMP, true);
    m.Step(1, 0.1);
    m.Check(A, 0.2, C, 0.0, 0.0);
    CHECK_FALSE(m.Get(JUMP));
}

TEST_CASE("animator state machine: any state never goes to exit")
{
    for (const bool can_transition_to_self : {true, false})
    {
        for (const int32_t state : {A, C})
        {
            CAPTURE(can_transition_to_self);
            CAPTURE(state);
            Machine m;
            m.desc.default_state = state;
            AnimatorTransitionDesc to_exit = Transition(AnimatorTransitionDesc::EXIT, {If(JUMP)});
            to_exit.can_transition_to_self = can_transition_to_self;
            m.desc.any_state_transitions = {to_exit};
            m.Start();
            m.Set(JUMP, true);
            m.Step(2, 0.1);
            m.Check(state, 0.2);
            CHECK(m.Get(JUMP));
        }
    }
}

TEST_CASE("animator state machine: an empty motion runs one second per cycle")
{
    for (const float length : {0.0f, -1.0f, NOT_A_NUMBER, INFINITE_VALUE})
    {
        CAPTURE(length);
        Machine m;
        m.lengths[A] = length;
        m.desc.states[A].transitions = {AtExitTime(B, 0.5f, 0.4f)};
        m.Start();
        m.Step(1, 0.7);
        m.Check(A, 0.7, B, 0.2, 0.5);
    }
}

TEST_CASE("animator state machine: every condition mode at its boundary")
{
    using Mode = AnimatorConditionMode;
    using Type = AnimatorParameterType;
    const auto evaluate = [](Type type, Mode mode, float threshold, const AnimatorParameterValue& value) {
        const std::array descs = {AnimatorParameterDesc{.name = "Value", .type = type}};
        const std::array values = {value};
        return EvaluateCondition({.parameter = 0, .mode = mode, .threshold = threshold}, descs, values);
    };

    SUBCASE("float")
    {
        const auto check = [&evaluate](Mode mode, const std::vector<float>& values, bool expected) {
            for (const float value : values)
            {
                CAPTURE(value);
                CHECK(evaluate(Type::Float, mode, 1.0f, {.float_value = value}) == expected);
            }
        };
        check(Mode::Greater, {0.0f, 0.5f, 1.0f, NOT_A_NUMBER, -INFINITE_VALUE}, false);
        check(Mode::Greater, {1.5f, 2.0f, INFINITE_VALUE}, true);
        check(Mode::Less, {1.0f, 1.5f, 2.0f, NOT_A_NUMBER, INFINITE_VALUE}, false);
        check(Mode::Less, {0.0f, 0.5f, -INFINITE_VALUE}, true);
    }
    SUBCASE("int")
    {
        struct Row
        {
            float threshold;
            int32_t value;
            bool greater;
            bool less;
            bool equals;
        };
        constexpr int32_t LOWEST = std::numeric_limits<int32_t>::min();
        constexpr int32_t HIGHEST = std::numeric_limits<int32_t>::max();
        constexpr std::array ROWS = {Row{1.0f, 0, false, true, false},
                                     Row{1.0f, 1, false, false, true},
                                     Row{1.0f, 2, true, false, false},
                                     Row{1.5f, 1, false, true, false},
                                     Row{1.5f, 2, true, false, false},
                                     Row{-1.5f, -1, true, false, false},
                                     Row{-1.5f, -2, false, true, false},
                                     Row{16777216.0f, 16777216, false, false, true},
                                     Row{16777216.0f, 16777217, false, false, true},
                                     Row{16777216.0f, 16777218, true, false, false},
                                     Row{3e9f, LOWEST, false, true, false},
                                     Row{3e9f, 0, false, true, false},
                                     Row{3e9f, HIGHEST, false, true, false},
                                     Row{-3e9f, LOWEST, true, false, false},
                                     Row{-3e9f, 0, true, false, false},
                                     Row{-3e9f, HIGHEST, true, false, false}};
        for (const Row& row : ROWS)
        {
            CAPTURE(row.threshold);
            CAPTURE(row.value);
            const AnimatorParameterValue value{.int_value = row.value};
            CHECK(evaluate(Type::Int, Mode::Greater, row.threshold, value) == row.greater);
            CHECK(evaluate(Type::Int, Mode::Less, row.threshold, value) == row.less);
            CHECK(evaluate(Type::Int, Mode::Equals, row.threshold, value) == row.equals);
            CHECK(evaluate(Type::Int, Mode::NotEqual, row.threshold, value) == !row.equals);
        }
    }
    SUBCASE("bool and trigger")
    {
        for (const bool value : {false, true})
        {
            CHECK(evaluate(Type::Bool, Mode::If, 0.0f, {.bool_value = value}) == value);
            CHECK(evaluate(Type::Bool, Mode::IfNot, 0.0f, {.bool_value = value}) == !value);
            CHECK(evaluate(Type::Trigger, Mode::If, 0.0f, {.bool_value = value}) == value);
        }
    }
}

TEST_CASE("animator state machine: the number of transitions does not depend on the step")
{
    for (const int32_t rate : {30, 144})
    {
        CAPTURE(rate);
        Machine m;
        m.desc.states[A].transitions = {AtExitTime(B, 0.75f, 0.25f)};
        m.desc.states[B].transitions = {AtExitTime(A, 0.75f, 0.25f)};
        m.Start();
        int32_t starts = 0;
        for (int32_t i = 0; i < rate * 10; ++i)
        {
            const AnimatorStateMachineOutput before = m.Output();
            m.Step(1, 1.0 / rate);
            // 初めの更新で A に入るのは、遷移ではない。
            starts += before.current.state >= 0 && HasStarted(before, m.Output()) ? 1 : 0;
        }
        CHECK(starts == 13);
        m.Check(B, 0.25);
    }
}

TEST_CASE("animator state machine: extreme steps finish with finite values")
{
    Machine m;
    m.desc.states[A].transitions = {AtExitTime(B, 0.0f, 0.0f)};
    m.desc.states[B].transitions = {AtExitTime(A, 0.0f, 0.0f)};
    m.Start();
    // 1 回の更新で 2 つ始まると、行き先が元に戻る。
    for (const auto& [delta, state] : {std::pair{0.0, A}, {10.0, B}, {0.0, B}, {1e9, A}, {1.0 / 60.0, A}})
    {
        CAPTURE(delta);
        m.Step(1, delta);
        CHECK(m.Output().current.state == state);
        CHECK_FALSE(m.Output().next.has_value());
    }
}

TEST_CASE("animator state machine: invalid numbers never spread")
{
    SUBCASE("the elapsed time")
    {
        Machine m;
        m.Start();
        m.Step(1, 0.1);
        for (const double delta :
             {-1.0, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()})
        {
            m.Step(1, delta);
            m.Check(A, 0.1);
        }
    }
    SUBCASE("the speed parameter")
    {
        for (const float rate : {NOT_A_NUMBER, INFINITE_VALUE})
        {
            CAPTURE(rate);
            {
                Machine m;
                m.desc.states[A].speed_parameter = RATE;
                m.Start();
                m.SetRate(rate);
                m.Step(2, 0.1);
                m.Check(A, 0.0);
            }
            {
                Machine m;
                m.desc.states[B].speed_parameter = RATE;
                m.desc.states[A].transitions = {AtExitTime(B, 0.5f, 0.4f)};
                m.Start();
                m.SetRate(rate);
                m.Step(1, 0.7);
                m.CheckNext(B, 0.0, 0.5);
                m.Step(1, 0.1);
                m.CheckNext(B, 0.0, 0.75);
            }
            {
                Machine m;
                m.desc.states[A].speed_parameter = RATE;
                m.desc.states[A].transitions = {Relative(Transition(B, {If(GO)}))};
                m.Start();
                m.SetRate(rate);
                m.Set(GO, true);
                m.Step(1, 0.1);
                m.Check(A, 0.0, B, 0.0, 0.0);
                m.Step(1, 0.1);
                m.Check(A, 0.0, B, 0.1, 0.0);
            }
            for (const bool relative : {false, true})
            {
                Machine m;
                m.desc.states[A].speed_parameter = RATE;
                m.desc.states[A].transitions = {
                    With(Transition(B, {If(GO)}, LONG_DURATION), TransitionInterruptionSource::NextState)};
                m.desc.states[B].transitions = {Relative(AtExitTime(C, 0.25f, LONG_DURATION), relative)};
                m.Start();
                m.SetRate(rate);
                m.Set(GO, true);
                m.Step(4, 0.1);
                CHECK(m.NextState() == B);
                m.Step(1, 0.1);
                m.CheckLongTransitionToC(0.0, 0.05);
                CHECK(m.Output().current.progress == 0.0);
            }
        }
    }
}

TEST_CASE("animator state machine: the same inputs give the same outputs")
{
    Machine first;
    Machine second;
    SetUpRepeatedInput(first);
    SetUpRepeatedInput(second);
    StartCounts first_counts;
    StartCounts second_counts;
    for (int32_t n = 0; n < 600; ++n)
    {
        CAPTURE(n);
        StepRepeatedInput(first, n, first_counts);
        StepRepeatedInput(second, n, second_counts);
        CHECK(first.Output() == second.Output());
        CHECK(std::ranges::equal(first.machine.GetParameters(), second.machine.GetParameters()));
    }
    CheckCounts(first_counts, 30, 15);
}

TEST_CASE("animator state machine: updating does not allocate")
{
    Machine m;
    SetUpRepeatedInput(m);
    StartCounts counts;
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    for (int32_t n = 0; n < 1000; ++n)
        StepRepeatedInput(m, n, counts);
    const uint64_t after = SDEngine::Tests::GetThreadAllocationCount();
    CHECK(after == before);
    CheckCounts(counts, 50, 25);
}

TEST_CASE("animator state machine: a changed cycle length keeps the progress")
{
    Machine m;
    m.Start();
    m.Step(1, 0.5);
    m.machine.SetCycleLength(A, 2.0f);
    m.Check(A, 0.5);
    m.Step(1, 0.1);
    m.Check(A, 0.55);
}

TEST_CASE("animator state machine: an invalid cycle length is one second")
{
    Machine m;
    m.lengths = {2.0f, 2.0f, 2.0f};
    m.Start();
    for (const float length : {0.0f, -1.0f, NOT_A_NUMBER, INFINITE_VALUE, -INFINITE_VALUE})
    {
        CAPTURE(length);
        // 前の回の 1 秒が残っていても、通さない。
        m.machine.SetCycleLength(A, 2.0f);
        m.machine.SetCycleLength(A, length);
        m.machine.Restart();
        m.Step(1, 0.25);
        m.Check(A, 0.25);
    }
}

TEST_CASE("animator state machine: the cycle position wraps and follows the speed sign")
{
    struct Case
    {
        bool loop = true;
        float speed = 1.0f;
        std::array<double, 3> positions;
    };
    constexpr std::array<double, 3> PROGRESS = {-0.25, 0.25, 1.25};
    const std::array<Case, 4> cases = {{{true, 1.0f, {0.75, 0.25, 0.25}},
                                        {true, -1.0f, {0.25, 0.75, 0.75}},
                                        {false, 1.0f, {0.0, 0.25, 1.0}},
                                        {false, -1.0f, {1.0, 0.75, 0.0}}}};
    for (const Case& c : cases)
    {
        CAPTURE(c.loop);
        CAPTURE(c.speed);
        Machine m;
        m.lengths[A] = 4.0f;
        m.desc.states[A].loop = c.loop;
        m.desc.states[A].speed = c.speed;
        m.Start();
        for (size_t i = 0; i < PROGRESS.size(); ++i)
        {
            CAPTURE(PROGRESS[i]);
            CHECK(IsNear(m.machine.GetCyclePosition({.state = A, .progress = PROGRESS[i]}), c.positions[i]));
        }
        CHECK(m.machine.GetCyclePosition({.state = -1, .progress = 0.25}) == 0.0);
    }
}
