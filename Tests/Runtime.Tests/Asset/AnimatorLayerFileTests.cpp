#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AnimatorControllerFile.h"
#include "Asset/MetaFile.h"
#include "Common/TestData.h"
#include "Common/TestFiles.h"

namespace
{
    using namespace SDEngine::Asset;
    using SDEngine::AssetRef;
    using SDEngine::Guid;

    constexpr std::string_view MASK_GUID = "11111111111111111111111111111111";
    constexpr std::string_view CLIP_GUID = "22222222222222222222222222222222";

    std::string State(int64_t id, std::string_view name, std::string_view fields = "")
    {
        return std::format("--- !u!1102 &{}\nAnimatorState:\n  m_Name: {}\n{}", id, name, fields);
    }

    std::string TreeState(int64_t id, std::string_view name, int64_t tree)
    {
        return State(id, name, std::format("  m_Motion: {{fileID: {}}}\n", tree)) +
               std::format("--- !u!206 &{}\nBlendTree:\n  m_Name: Tree\n  m_BlendParameter: Speed\n", tree);
    }

    std::string Machine(int64_t id, const std::vector<int64_t>& states, std::string_view fields = "")
    {
        std::string text = std::format("--- !u!1107 &{}\nAnimatorStateMachine:\n  m_ChildStates:\n", id);
        for (const int64_t state : states)
        {
            text += std::format("  - m_State: {{fileID: {}}}\n", state);
        }
        if (!states.empty())
        {
            text += std::format("  m_DefaultState: {{fileID: {}}}\n", states.front());
        }
        return text + std::string(fields);
    }

    // すぐに始まる、0.5 秒の遷移。
    std::string Transition(int64_t id, int64_t destination)
    {
        return std::format("--- !u!1101 &{}\nAnimatorStateTransition:\n  m_DstState: {{fileID: {}}}\n"
                           "  m_TransitionDuration: 0.5\n",
                           id, destination);
    }

    std::string Layer(std::string_view name, int64_t machine, std::string_view fields = "")
    {
        return std::format("  - m_Name: {}\n    m_StateMachine: {{fileID: {}}}\n{}", name, machine, fields);
    }

    // layers は一覧の順。documents は、区切りの行を含む。
    std::string Controller(std::string_view layers, std::string_view documents)
    {
        return std::format("%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n{}--- !u!91 &9100000\nAnimatorController:\n"
                           "  m_AnimatorParameters:\n  - m_Name: Speed\n    m_Type: 1\n  m_AnimatorLayers:\n{}",
                           documents, layers);
    }

    AnimatorControllerFile Load(const std::string& text)
    {
        auto loaded = LoadAnimatorController(text);
        INFO((loaded ? std::string() : loaded.error().message));
        REQUIRE(loaded.has_value());
        return std::move(*loaded);
    }

    uint32_t LineOf(std::string_view text, std::string_view line)
    {
        const size_t position = text.find(line);
        REQUIRE(position != std::string_view::npos);
        return static_cast<uint32_t>(std::ranges::count(text.substr(0, position), '\n')) + 1;
    }

    void CheckError(const std::string& text, std::string_view document)
    {
        CAPTURE(text);
        const auto loaded = LoadAnimatorController(text);
        REQUIRE_FALSE(loaded.has_value());
        CHECK(loaded.error().line == LineOf(text, document));
    }

    Guid MetaGuid(std::string_view path)
    {
        const auto meta =
            ReadMetaFile(SDEngine::Tests::ReadAllBytes(std::filesystem::path(SDEngine::Tests::AssetsPath(path))));
        REQUIRE(meta.has_value());
        return meta->guid.GetGuid();
    }
}

TEST_CASE("animator layers: loaded layers keep their number")
{
    const AnimatorControllerFile file = Load(Controller(
        Layer("Base", 401) + Layer("Lost", 0) + Layer("Synced", 0, "    m_SyncedLayerIndex: 0\n") + Layer("Last", 402),
        State(101, "Idle") + State(102, "Wave") + Machine(401, {101}) + Machine(402, {102})));

    REQUIRE(file.desc.upper_layers.size() == 3);
    CHECK(file.desc.upper_layers[0].name == "Lost");
    CHECK(file.desc.upper_layers[0].states.empty());
    CHECK(file.desc.upper_layers[1].states.empty());
    CHECK(file.desc.upper_layers[2].name == "Last");
    REQUIRE(file.desc.upper_layers[2].states.size() == 1);
    CHECK(file.desc.upper_layers[2].states[0].name == "Wave");
    CHECK(file.warnings ==
          std::vector<std::string>{"レイヤー Lost: m_StateMachine: fileID 0 の AnimatorStateMachine が無い",
                                   "レイヤー Synced: Sync は使えない"});
}

TEST_CASE("animator layers: an empty upper layer does not warn")
{
    const AnimatorControllerFile file = Load(Controller(Layer("Base", 401) + Layer("New", 402),
                                                        State(101, "Idle") + Machine(401, {101}) + Machine(402, {})));

    CHECK(file.warnings.empty());
    REQUIRE(file.desc.upper_layers.size() == 1);
    CHECK(file.desc.upper_layers[0].default_state == -1);
}

// 読む量が、レイヤーの数と状態の数の掛け算で増えないこと。
TEST_CASE("animator layers: a state machine belongs to one layer")
{
    const AnimatorControllerFile file =
        Load(Controller(Layer("Base", 401) + Layer("Same", 401) + Layer("Shared", 402),
                        State(101, "Idle") + State(102, "Wave") + Machine(401, {101}) + Machine(402, {101, 102})));

    REQUIRE(file.desc.upper_layers.size() == 2);
    CHECK(file.desc.upper_layers[0].states.empty());
    REQUIRE(file.desc.upper_layers[1].states.size() == 1);
    CHECK(file.desc.upper_layers[1].states[0].name == "Wave");
    REQUIRE(file.warnings.size() == 3);
    CHECK(file.warnings[0] == "レイヤー Same: m_StateMachine: fileID 401 は、ほかのレイヤーが使っている");
}

TEST_CASE("animator layers: a synced layer keeps its settings only")
{
    const std::string settings =
        std::format("    m_SyncedLayerIndex: 0\n    m_DefaultWeight: 0.3\n    m_BlendingMode: 1\n"
                    "    m_Mask: {{fileID: 31900000, guid: {}, type: 2}}\n",
                    MASK_GUID);
    const AnimatorControllerFile file =
        Load(Controller(Layer("Base", 401) + Layer("Upper", 402, settings) + Layer("Tree", 403),
                        State(101, "Idle") + TreeState(102, "Synced", 501) + TreeState(103, "Blend", 502) +
                            Machine(401, {101}) + Machine(402, {102}, "  m_AnyStateTransitions:\n  - {fileID: 201}\n") +
                            Machine(403, {103}) + Transition(201, 999)));

    REQUIRE(file.desc.upper_layers.size() == 2);
    const AnimatorLayerDesc& synced = file.desc.upper_layers[0];
    CHECK(synced == AnimatorLayerDesc{.name = "Upper",
                                      .weight = 0.3f,
                                      .blending = AnimatorLayerBlending::Additive,
                                      .mask = AssetRef{.guid = *Guid::Parse(MASK_GUID), .file_id = 31900000}});
    CHECK(file.warnings == std::vector<std::string>{"レイヤー Upper: Sync は使えない"});
    CHECK(file.desc.blend_trees.size() == 1);
    REQUIRE(file.desc.upper_layers[1].states.size() == 1);
    CHECK(file.desc.upper_layers[1].states[0].blend_tree == 0);
}

TEST_CASE("animator layers: a synced base layer runs as usual")
{
    const std::string documents =
        State(101, "Idle") + State(102, "Walk") + State(103, "Wave") + Machine(401, {101, 102}) + Machine(402, {103});
    const AnimatorControllerFile file =
        Load(Controller(Layer("Base", 401, "    m_SyncedLayerIndex: 1\n") + Layer("Upper", 402), documents));
    CHECK(file.desc.states.size() == 2);
    CHECK(file.desc.default_state == 0);
    CHECK(file.warnings == std::vector<std::string>{"Base Layer の Sync は使えない"});

    const AnimatorControllerFile additive =
        Load(Controller(Layer("Base", 401, "    m_BlendingMode: 1\n") + Layer("Upper", 402), documents));
    CHECK(additive.desc.states.size() == 2);
    CHECK(additive.warnings == std::vector<std::string>{"Base Layer の Blending は Override にする"});
}

TEST_CASE("animator layers: reads every field")
{
    const std::string mask = std::format("    m_Mask: {{fileID: 31900000, guid: {}, type: 2}}\n", MASK_GUID);
    const std::string upper_settings = "    m_DefaultWeight: 0.5\n    m_BlendingMode: 1\n" + mask;
    const std::string to_run = "  m_Transitions:\n  - {fileID: 201}\n";
    const std::string text = Controller(
        Layer("Base", 401, mask) + Layer("Upper", 402, upper_settings),
        TreeState(101, "Idle", 501) + State(102, "Run") +
            // Base と同じ名前の状態。行き先は、自分のレイヤーの 2 つ目。
            State(111, "Run", to_run + std::format("  m_Motion: {{fileID: 0, guid: {}, type: 3}}\n", CLIP_GUID)) +
            State(112, "Idle") + TreeState(113, "Blend", 502) + Transition(201, 112) + Transition(202, 111) +
            "--- !u!1109 &301\nAnimatorTransition:\n  m_DstState: {fileID: 113}\n" + Machine(401, {101, 102}) +
            Machine(402, {111, 112, 113},
                    "  m_AnyStateTransitions:\n  - {fileID: 202}\n  m_EntryTransitions:\n  - {fileID: 301}\n"));
    const AnimatorControllerFile file = Load(text);

    CHECK(file.warnings.empty());
    const AssetRef mask_ref{.guid = *Guid::Parse(MASK_GUID), .file_id = 31900000};
    CHECK(file.desc.base_mask == mask_ref);
    CHECK(file.desc.states.size() == 2);
    CHECK(file.desc.states[0].blend_tree == 0);
    CHECK(file.desc.blend_trees.size() == 2);

    AnimatorLayerDesc expected{.name = "Upper", .weight = 0.5f, .blending = AnimatorLayerBlending::Additive};
    expected.mask = mask_ref;
    expected.states = {
        {.name = "Run",
         .motion = AssetRef{.guid = *Guid::Parse(CLIP_GUID)},
         .transitions = {{.destination = 1, .duration = 0.5f}}},
        {.name = "Idle"},
        {.name = "Blend", .blend_tree = 1},
    };
    expected.any_state_transitions = {{.destination = 0, .duration = 0.5f}};
    expected.entry_transitions = {{.destination = 2}};
    expected.default_state = 0;
    expected.ids = {.states = {111, 112, 113}, .any_state_transitions = {202}, .state_transitions = {{201}, {}, {}}};
    REQUIRE(file.desc.upper_layers.size() == 1);
    CHECK(file.desc.upper_layers[0] == expected);
}

TEST_CASE("animator layers: transitions stay in their layer")
{
    const AnimatorControllerFile file =
        Load(Controller(Layer("Base", 401) + Layer("Upper", 402),
                        State(101, "Idle") + State(102, "Wave", "  m_Transitions:\n  - {fileID: 201}\n") +
                            Transition(201, 101) + Machine(401, {101}) + Machine(402, {102})));

    REQUIRE(file.desc.upper_layers.size() == 1);
    CHECK(file.desc.upper_layers[0].states.at(0).transitions.empty());
    CHECK(file.warnings == std::vector<std::string>{
                               "レイヤー Upper: 状態 Wave の遷移 1: m_DstState: fileID 101 の状態が無い（使わない）"});
}

TEST_CASE("animator layers: broken values are errors")
{
    const std::string documents = State(101, "Idle") + State(102, "Wave") + Machine(401, {101}) + Machine(402, {102});
    for (const std::string_view field :
         {"    m_BlendingMode: 2\n", "    m_DefaultWeight: a\n", "    m_SyncedLayerIndex: a\n",
          "    m_Mask: {fileID: 31900000, guid: abc, type: 2}\n"})
    {
        CheckError(Controller(Layer("Base", 401, field) + Layer("Upper", 402), documents), "--- !u!91 ");
        CheckError(Controller(Layer("Base", 401) + Layer("Upper", 402, field), documents), "--- !u!91 ");
    }
    CheckError(
        Controller(Layer("Base", 401) + Layer("Upper", 402, "    m_SyncedLayerIndex: 0\n    m_Mask: 1\n"), documents),
        "--- !u!91 ");

    const std::string broken_state =
        State(101, "Idle") + State(102, "Wave", "  m_Speed: a\n") + Machine(401, {101}) + Machine(402, {102});
    for (const std::string_view sync : {"", "    m_SyncedLayerIndex: 0\n"})
    {
        CheckError(Controller(Layer("Base", 401) + Layer("Upper", 402, sync), broken_state), "--- !u!1102 &102");
    }
}

TEST_CASE("animator layers: the visual test controller")
{
    const auto loaded = LoadAnimatorControllerFile(
        std::filesystem::path(SDEngine::Tests::AssetsPath("VisualTests/animation/layer.controller")));
    REQUIRE(loaded.has_value());
    CHECK(loaded->warnings.empty());
    const AnimatorControllerDesc& desc = loaded->desc;
    const Guid idle = MetaGuid("Motions/Idle/idle_loop.vrma.meta");
    const Guid walk = MetaGuid("Motions/Walk/walk_normal_002.vrma.meta");

    CHECK(desc.parameters == std::vector<AnimatorParameterDesc>{
                                 {.name = "Walk", .type = AnimatorParameterType::Bool, .default_bool = true}});
    REQUIRE(desc.states.size() == 1);
    CHECK(desc.states[0].name == "Idle");
    CHECK(desc.states[0].speed == 0.0f);
    CHECK(desc.states[0].motion.guid == idle);

    REQUIRE(desc.upper_layers.size() == 1);
    const AnimatorLayerDesc& layer = desc.upper_layers[0];
    CHECK(layer.name == "Upper Body");
    CHECK(layer.weight == 1.0f);
    CHECK(layer.blending == AnimatorLayerBlending::Override);
    CHECK(layer.mask.guid == MetaGuid("VisualTests/animation/layer.mask.meta"));
    CHECK(layer.default_state == 0);
    REQUIRE(layer.states.size() == 2);
    CHECK(layer.states[0].name == "Empty");
    CHECK(layer.states[0].motion == AssetRef{});
    CHECK(layer.states[1].name == "Walk");
    CHECK(layer.states[1].speed == 0.0f);
    CHECK(layer.states[1].motion.guid == walk);
    CHECK(layer.states[1].transitions.empty());
    REQUIRE(layer.states[0].transitions.size() == 1);
    const AnimatorTransitionDesc& transition = layer.states[0].transitions[0];
    CHECK(transition.destination == 1);
    CHECK(transition.duration == 1.0f);
    CHECK(transition.has_fixed_duration);
    CHECK_FALSE(transition.has_exit_time);
    CHECK(transition.conditions ==
          std::vector<AnimatorConditionDesc>{{.parameter = 0, .mode = AnimatorConditionMode::If}});
}
