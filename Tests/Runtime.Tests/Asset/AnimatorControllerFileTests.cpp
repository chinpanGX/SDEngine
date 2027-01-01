#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AnimatorControllerFile.h"
#include "Common/TestFiles.h"

namespace
{
    using namespace SDEngine::Asset;
    using SDEngine::AssetRef;
    using SDEngine::Guid;

    constexpr std::string_view IDLE = "--- !u!1102 &101\n";
    constexpr std::string_view WALK = "--- !u!1102 &102\n";
    constexpr std::string_view EMPTY = "--- !u!1102 &103\n";
    constexpr std::string_view IDLE_TO_WALK = "--- !u!1101 &201\n";
    constexpr std::string_view WALK_TO_EXIT = "--- !u!1101 &202\n";
    constexpr std::string_view ANY_TO_EMPTY = "--- !u!1101 &203\n";
    constexpr std::string_view ENTRY_TO_WALK = "--- !u!1109 &301\n";
    constexpr std::string_view STATE_MACHINE = "--- !u!1107 &401\n";
    constexpr std::string_view CONTROLLER = "--- !u!91 &9100000\n";

    std::string ReadSample(std::string_view name)
    {
        std::string text = SDEngine::Tests::ReadAllBytes(SDEngine::Tests::FindRepositoryRoot() / "Tests" / "Data" /
                                                         "AnimatorController" / name);
        REQUIRE_FALSE(text.empty());
        return text;
    }

    std::string EditorSample()
    {
        return ReadSample("editor_sample.controller");
    }

    // anchor より後ろの、最初の from を to に変える。
    std::string Replace(std::string text, std::string_view anchor, std::string_view from, std::string_view to)
    {
        const size_t start = text.find(anchor);
        REQUIRE(start != std::string::npos);
        const size_t position = text.find(from, start);
        REQUIRE(position != std::string::npos);
        return text.replace(position, from.size(), to);
    }

    // anchor より後ろの、最初の from から until の前までを to に変える。
    std::string ReplaceRange(std::string text, std::string_view anchor, std::string_view from, std::string_view until,
                             std::string_view to)
    {
        const size_t start = text.find(from, text.find(anchor));
        REQUIRE(start != std::string::npos);
        const size_t end = text.find(until, start + from.size());
        REQUIRE(end != std::string::npos);
        return text.replace(start, end - start, to);
    }

    uint32_t LineOf(std::string_view text, std::string_view line)
    {
        const size_t position = text.find(line);
        REQUIRE(position != std::string_view::npos);
        return static_cast<uint32_t>(std::ranges::count(text.substr(0, position), '\n')) + 1;
    }

    AnimatorControllerFile Load(const std::string& text)
    {
        auto loaded = LoadAnimatorController(text);
        INFO((loaded ? std::string() : loaded.error().message));
        REQUIRE(loaded.has_value());
        return std::move(*loaded);
    }

    // エディタのテストの AnimatorControllerSamples.Full() と同じ値。
    AnimatorControllerDesc Full()
    {
        AnimatorControllerDesc desc;
        desc.parameters = {
            {.name = "Speed", .type = AnimatorParameterType::Float, .default_float = 0.5f},
            {.name = "Count", .type = AnimatorParameterType::Int, .default_int = 2},
            {.name = "Grounded", .type = AnimatorParameterType::Bool, .default_bool = true},
            {.name = "Jump", .type = AnimatorParameterType::Trigger},
        };
        AnimatorStateDesc idle;
        idle.name = "Idle";
        idle.motion = AssetRef{.guid = *Guid::Parse("68bb6de3db5149dc809d45131de36360")};
        idle.transitions = {{
            .destination = 1,
            .conditions = {{.parameter = 0, .mode = AnimatorConditionMode::Greater, .threshold = 0.1f},
                           {.parameter = 1, .mode = AnimatorConditionMode::NotEqual, .threshold = 3.0f}},
            .has_exit_time = false,
            .exit_time = 0.5f,
            .has_fixed_duration = false,
            .duration = 0.4f,
            .offset = 0.25f,
            .interruption_source = TransitionInterruptionSource::CurrentStateThenNextState,
            .ordered_interruption = false,
        }};
        AnimatorStateDesc walk;
        walk.name = "Walk Fast";
        walk.motion = AssetRef{.guid = *Guid::Parse("05bb7af621cc49039321ec4a90086952")};
        walk.speed = -1.5f;
        walk.speed_parameter = 0;
        walk.loop = false;
        walk.transitions = {AnimatorTransitionDesc{}};
        AnimatorStateDesc empty;
        empty.name = "Empty";
        desc.states = {idle, walk, empty};
        desc.any_state_transitions = {{
            .destination = 2,
            .conditions = {{.parameter = 3, .mode = AnimatorConditionMode::If, .threshold = 0.0f}},
            .has_exit_time = false,
            .can_transition_to_self = false,
        }};
        desc.entry_transitions = {{
            .destination = 1,
            .conditions = {{.parameter = 1, .mode = AnimatorConditionMode::Equals, .threshold = 3.0f}},
        }};
        desc.default_state = 1;
        return desc;
    }

    // エラーになるか、警告が 1 件以上あれば真。
    bool IsReported(std::string_view text)
    {
        const auto loaded = LoadAnimatorController(text);
        return !loaded || !loaded->warnings.empty();
    }

    void CheckError(const std::string& text, std::string_view separator)
    {
        const auto loaded = LoadAnimatorController(text);
        REQUIRE_FALSE(loaded.has_value());
        CHECK_FALSE(loaded.error().message.empty());
        CHECK(loaded.error().line == LineOf(text, separator));
    }
}

TEST_CASE("animator controller: reads the file written by the editor")
{
    const auto file = Load(EditorSample());

    CHECK(file.warnings.empty());
    CHECK(file.desc.parameters == Full().parameters);
    CHECK(file.desc.states == Full().states);
    CHECK(file.desc.any_state_transitions == Full().any_state_transitions);
    CHECK(file.desc.entry_transitions == Full().entry_transitions);
    CHECK(file.desc.default_state == 1);
}

TEST_CASE("animator controller: ids follow the kept transitions")
{
    // 2 つの正しい遷移の間に、読めない遷移を置く。
    const auto file = Load(Replace(EditorSample(), IDLE, "  m_Transitions:\n  - {fileID: 201}\n",
                                   "  m_Transitions:\n  - {fileID: 201}\n  - {fileID: 999}\n  - {fileID: 202}\n"));

    CHECK(file.desc.ids.states == std::vector<int64_t>{101, 102, 103});
    CHECK(file.desc.ids.any_state_transitions == std::vector<int64_t>{203});
    REQUIRE(file.desc.ids.state_transitions.size() == file.desc.states.size());
    CHECK(file.desc.ids.state_transitions[0] == std::vector<int64_t>{201, 202});
    CHECK(file.desc.ids.state_transitions[0].size() == file.desc.states[0].transitions.size());
    CHECK(file.desc.ids.state_transitions[1] == std::vector<int64_t>{202});
    CHECK(file.desc.ids.state_transitions[2].empty());
}

TEST_CASE("animator controller: reads the unity sample")
{
    const auto file = Load(ReadSample("unity_sample.controller"));

    REQUIRE(file.desc.states.size() == 4);
    CHECK(file.desc.states[1].name == "Walk");
    CHECK(file.desc.states[1].speed_parameter == 0);
    CHECK(file.desc.states[1].transitions.at(1).destination == AnimatorTransitionDesc::EXIT);
    CHECK(file.desc.states[0].loop);
    REQUIRE(file.desc.any_state_transitions.size() == 1);
    CHECK(file.desc.any_state_transitions[0].destination == 2);
    CHECK(file.warnings.empty());
}

TEST_CASE("animator controller: a truncated file never crashes")
{
    const std::string text = EditorSample();

    for (size_t length = 0; length <= text.size(); ++length)
    {
        static_cast<void>(LoadAnimatorController(std::string_view(text).substr(0, length)));
    }

    CHECK(IsReported(std::string_view(text).substr(0, text.size() / 2)));
}

TEST_CASE("animator controller: a file cut after the controller never crashes")
{
    const std::string text = ReadSample("unity_sample.controller");
    const size_t first = text.find("--- !u!1101 &1089651773318794924");
    REQUIRE(first != std::string::npos);
    // 最後のドキュメントの途中で切ると、正しいファイルになることがある。そこでは、落ちないことだけを確かめる。
    const size_t last = text.find("--- !u!1102 &9088248224988932354");
    REQUIRE(last != std::string::npos);

    size_t silent = 0;
    for (size_t length = first; length <= text.size(); ++length)
    {
        const bool is_reported = IsReported(std::string_view(text).substr(0, length));
        silent += is_reported || length > last ? 0 : 1;
    }
    CHECK(silent == 0);
}

TEST_CASE("animator controller: a missing last document drops only its references")
{
    const std::string text = ReadSample("unity_sample.controller");
    const auto file = Load(text.substr(0, text.find("--- !u!1102 &9088248224988932354")));

    REQUIRE(file.desc.states.size() == 3);
    CHECK(file.desc.states[0].name == "Idle");
    CHECK(file.desc.states[1].name == "Walk");
    CHECK(file.desc.states[2].name == "Blend");
    CHECK(file.desc.any_state_transitions.empty());
    REQUIRE(file.warnings.size() == 2);
    CHECK(file.warnings[0] == "m_ChildStates: fileID 9088248224988932354 の AnimatorState が無い");
}

TEST_CASE("animator controller: errors carry the line")
{
    const std::string sample = EditorSample();

    SUBCASE("a float is not a number")
    {
        CheckError(Replace(sample, WALK_TO_EXIT, "m_ExitTime: 0.75", "m_ExitTime: abc"), WALK_TO_EXIT);
    }
    SUBCASE("a file id appears twice")
    {
        const std::string text = Replace(sample, EMPTY, EMPTY, "--- !u!114 &101\n");
        CheckError(text, "--- !u!114 &101\n");
    }
    SUBCASE("no controller")
    {
        const auto loaded = LoadAnimatorController(sample.substr(0, sample.find(CONTROLLER)));
        REQUIRE_FALSE(loaded.has_value());
        CHECK_FALSE(loaded.error().message.empty());
    }
    SUBCASE("two controllers")
    {
        const std::string text = Replace(sample, EMPTY, EMPTY, "--- !u!91 &103\n");
        CheckError(text, CONTROLLER);
    }
    SUBCASE("an unknown condition mode")
    {
        CheckError(Replace(sample, IDLE_TO_WALK, "m_ConditionMode: 3", "m_ConditionMode: 5"), IDLE_TO_WALK);
    }
    SUBCASE("a separator without &")
    {
        CheckError(Replace(sample, IDLE, IDLE, "--- !u!1102 101\n"), "--- !u!1102 101\n");
    }
    SUBCASE("a body that is not yaml")
    {
        CheckError(Replace(sample, IDLE, "  m_Name: Idle\n", "  m_Name: [\n"), IDLE);
    }
    SUBCASE("an empty body")
    {
        CheckError(ReplaceRange(sample, IDLE, "AnimatorState:\n", "--- ", ""), IDLE);
    }
    SUBCASE("a fraction for an integer")
    {
        CheckError(Replace(sample, CONTROLLER, "m_DefaultInt: 2", "m_DefaultInt: 1.5"), CONTROLLER);
    }
    SUBCASE("an integer out of range")
    {
        CheckError(Replace(sample, CONTROLLER, "m_DefaultInt: 2", "m_DefaultInt: 2147483648"), CONTROLLER);
    }
    SUBCASE("a word for a bool")
    {
        CheckError(Replace(sample, IDLE, "m_Loop: 1", "m_Loop: true"), IDLE);
    }
    SUBCASE("a broken guid")
    {
        CheckError(Replace(sample, IDLE, "guid: 68bb6de3db5149dc809d45131de36360", "guid: xyz"), IDLE);
    }
    SUBCASE("a reference without a file id")
    {
        CheckError(Replace(sample, IDLE, "m_Motion: {fileID: 0, ", "m_Motion: {"), IDLE);
    }
    SUBCASE("child state machines that are a map")
    {
        CheckError(Replace(sample, STATE_MACHINE, "m_ChildStateMachines: []", "m_ChildStateMachines: {a: 1}"),
                   STATE_MACHINE);
    }
    SUBCASE("child state machines that are a word")
    {
        CheckError(Replace(sample, STATE_MACHINE, "m_ChildStateMachines: []", "m_ChildStateMachines: x"),
                   STATE_MACHINE);
    }
}

TEST_CASE("animator controller: a nonzero bool is true")
{
    const auto file = Load(Replace(EditorSample(), WALK, "m_Loop: 0", "m_Loop: 2"));

    CHECK(file.warnings.empty());
    CHECK(file.desc.states.at(1).loop);
}

TEST_CASE("animator controller: suspicious content is reported once")
{
    const std::string sample = EditorSample();
    std::string text;
    AnimatorControllerDesc expected = Full();

    SUBCASE("no states")
    {
        text = ReplaceRange(sample, STATE_MACHINE, "  m_ChildStates:\n", "  m_ChildStateMachines",
                            "  m_ChildStates: []\n");
        text = Replace(text, STATE_MACHINE, "  m_AnyStateTransitions:\n  - {fileID: 203}\n",
                       "  m_AnyStateTransitions: []\n");
        text = Replace(text, STATE_MACHINE, "  m_EntryTransitions:\n  - {fileID: 301}\n", "  m_EntryTransitions: []\n");
        expected.states.clear();
        expected.any_state_transitions.clear();
        expected.entry_transitions.clear();
        expected.default_state = -1;
    }
    SUBCASE("no default state")
    {
        text = Replace(sample, STATE_MACHINE, "m_DefaultState: {fileID: 102}", "m_DefaultState: {fileID: 0}");
        expected.default_state = 0;
    }
    SUBCASE("a missing default state")
    {
        text = Replace(sample, STATE_MACHINE, "m_DefaultState: {fileID: 102}", "m_DefaultState: {fileID: 999}");
        expected.default_state = 0;
    }
    SUBCASE("a transition without conditions and exit time")
    {
        text = Replace(sample, WALK_TO_EXIT, "m_HasExitTime: 1", "m_HasExitTime: 0");
        expected.states[1].transitions.clear();
    }
    SUBCASE("a condition of a missing parameter")
    {
        text = Replace(sample, IDLE_TO_WALK, "m_ConditionEvent: Speed", "m_ConditionEvent: Missing");
        expected.states[0].transitions[0].conditions[0].parameter = -1;
    }
    SUBCASE("a mode that does not fit the type")
    {
        text = Replace(sample, ANY_TO_EMPTY, "m_ConditionMode: 1", "m_ConditionMode: 3");
        expected.any_state_transitions[0].conditions[0] = {.parameter = -1, .mode = AnimatorConditionMode::Greater};
    }
    SUBCASE("a parameter with a used name")
    {
        text = Replace(sample, CONTROLLER, "  - m_Name: Count\n",
                       "  - m_Name: Speed\n    m_Type: 3\n    m_DefaultInt: 9\n  - m_Name: Count\n");
    }
    SUBCASE("a missing speed parameter")
    {
        text = Replace(sample, WALK, "m_SpeedParameter: Speed", "m_SpeedParameter: Missing");
        expected.states[1].speed_parameter = -1;
    }
    SUBCASE("a speed parameter that is not a float")
    {
        text = Replace(sample, WALK, "m_SpeedParameter: Speed", "m_SpeedParameter: Count");
        expected.states[1].speed_parameter = -1;
    }
    SUBCASE("a blend tree")
    {
        text = Replace(sample, EMPTY, "m_Motion: {fileID: 0}", "m_Motion: {fileID: 501}") +
               "--- !u!206 &501\nBlendTree:\n  m_Name: Blend\n";
    }
    SUBCASE("a second layer")
    {
        text = Replace(sample, CONTROLLER, "  m_EvaluateTransitionsOnStart",
                       "  - m_Name: Upper\n    m_StateMachine: {fileID: 0}\n  m_EvaluateTransitionsOnStart");
    }
    SUBCASE("a sub-state machine")
    {
        text = Replace(sample, STATE_MACHINE, "  m_ChildStateMachines: []\n",
                       "  m_ChildStateMachines:\n  - m_StateMachine: {fileID: 402}\n") +
               "--- !u!1107 &402\nAnimatorStateMachine:\n  m_Name: Sub\n";
    }
    SUBCASE("a child state of a missing document")
    {
        text = Replace(sample, STATE_MACHINE, "  m_ChildStates:\n", "  m_ChildStates:\n  - m_State: {fileID: 999}\n");
    }
    SUBCASE("a child state of another class")
    {
        text = Replace(sample, STATE_MACHINE, "  m_ChildStates:\n", "  m_ChildStates:\n  - m_State: {fileID: 201}\n");
    }
    SUBCASE("a child state listed twice")
    {
        text = Replace(sample, STATE_MACHINE, "  m_ChildStateMachines",
                       "  - m_State: {fileID: 101}\n  m_ChildStateMachines");
    }
    SUBCASE("a missing state transition")
    {
        text = Replace(sample, IDLE, "  m_Transitions:\n", "  m_Transitions:\n  - {fileID: 999}\n");
    }
    SUBCASE("a missing any state transition")
    {
        text = Replace(sample, STATE_MACHINE, "  m_AnyStateTransitions:\n",
                       "  m_AnyStateTransitions:\n  - {fileID: 999}\n");
    }
    SUBCASE("a missing entry transition")
    {
        text = Replace(sample, STATE_MACHINE, "  m_EntryTransitions:\n", "  m_EntryTransitions:\n  - {fileID: 999}\n");
    }
    SUBCASE("an entry transition of another class")
    {
        text = Replace(sample, STATE_MACHINE, "  m_EntryTransitions:\n", "  m_EntryTransitions:\n  - {fileID: 201}\n");
    }
    SUBCASE("a transition to a missing document")
    {
        text = Replace(sample, ANY_TO_EMPTY, "m_DstState: {fileID: 103}", "m_DstState: {fileID: 999}");
        expected.any_state_transitions.clear();
    }
    SUBCASE("a transition to a state that is not in the list")
    {
        text = ReplaceRange(sample, "    m_Position: {x: 300, y: 100, z: 0}\n", "  - serializedVersion: 1\n",
                            "  m_ChildStateMachines", "");
        expected.states.pop_back();
        expected.any_state_transitions.clear();
    }
    SUBCASE("a missing motion")
    {
        text = Replace(sample, EMPTY, "m_Motion: {fileID: 0}", "m_Motion: {fileID: 999}");
    }

    const auto file = Load(text);

    CHECK(file.warnings.size() == 1);
    CHECK(file.desc.parameters == expected.parameters);
    CHECK(file.desc.states == expected.states);
    CHECK(file.desc.any_state_transitions == expected.any_state_transitions);
    CHECK(file.desc.entry_transitions == expected.entry_transitions);
    CHECK(file.desc.default_state == expected.default_state);
}

TEST_CASE("animator controller: a condition accepts only the modes of its type")
{
    struct Parameter
    {
        std::string_view name;
        std::vector<int32_t> modes;
    };
    const std::vector<Parameter> parameters = {
        {"Speed", {3, 4}}, {"Count", {3, 4, 6, 7}}, {"Grounded", {1, 2}}, {"Jump", {1}}};

    for (size_t index = 0; index < parameters.size(); ++index)
    {
        for (const int32_t mode : {1, 2, 3, 4, 6, 7})
        {
            INFO(std::format("{} {}", parameters[index].name, mode));
            const auto file = Load(
                Replace(EditorSample(), ANY_TO_EMPTY, "m_ConditionMode: 1\n    m_ConditionEvent: Jump\n",
                        std::format("m_ConditionMode: {}\n    m_ConditionEvent: {}\n", mode, parameters[index].name)));
            const bool fits = std::ranges::find(parameters[index].modes, mode) != parameters[index].modes.end();
            REQUIRE(file.desc.any_state_transitions.size() == 1);
            const auto& condition = file.desc.any_state_transitions[0].conditions.at(0);
            CHECK(condition.parameter == (fits ? static_cast<int32_t>(index) : -1));
            CHECK(static_cast<int32_t>(condition.mode) == mode);
            CHECK(file.warnings.size() == (fits ? 0 : 1));
        }
    }
}

TEST_CASE("animator controller: an entry transition without conditions is kept")
{
    const auto file = Load(ReplaceRange(EditorSample(), ENTRY_TO_WALK, "  m_Conditions:\n", "  m_DstStateMachine",
                                        "  m_Conditions: []\n"));

    CHECK(file.warnings.empty());
    REQUIRE(file.desc.entry_transitions.size() == 1);
    CHECK(file.desc.entry_transitions[0].destination == 1);
    CHECK(file.desc.entry_transitions[0].conditions.empty());
}

TEST_CASE("animator controller: negative lengths become zero")
{
    std::string text = Replace(EditorSample(), IDLE_TO_WALK, "m_TransitionDuration: 0.4", "m_TransitionDuration: -1");
    text = Replace(text, IDLE_TO_WALK, "m_TransitionOffset: 0.25", "m_TransitionOffset: -1");
    const auto file = Load(text);

    CHECK(file.desc.states.at(0).transitions.at(0).duration == 0.0f);
    CHECK(file.desc.states.at(0).transitions.at(0).offset == 0.0f);
}
