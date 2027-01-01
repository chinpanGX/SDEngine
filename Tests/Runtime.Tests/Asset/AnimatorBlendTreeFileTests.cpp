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
#include "Common/TestFiles.h"
namespace
{
    using namespace SDEngine::Asset;
    using SDEngine::AssetRef;
    using SDEngine::Float2;
    using SDEngine::Guid;

    constexpr std::string_view GUID_A = "68bb6de3db5149dc809d45131de36360";
    constexpr std::string_view GUID_B = "05bb7af621cc49039321ec4a90086952";
    constexpr std::string_view GUID_C = "8fdad5d4dfcd2104f8787dae1a80be47";
    constexpr std::string_view STATE = "--- !u!1102 &101\n";

    AssetRef Ref(std::string_view guid)
    {
        return AssetRef{.guid = *Guid::Parse(guid)};
    }

    std::string Clip(std::string_view guid)
    {
        return std::format("{{fileID: 0, guid: {}, type: 3}}", guid);
    }

    std::string Local(int64_t file_id)
    {
        return std::format("{{fileID: {}}}", file_id);
    }

    std::string Child(std::string_view motion, std::string_view threshold = "0", std::string_view speed = "1",
                      std::string_view position = "{x: 0, y: 0}")
    {
        return std::format("  - serializedVersion: 2\n    m_Motion: {}\n    m_Threshold: {}\n    m_Position: {}\n"
                           "    m_TimeScale: {}\n    m_CycleOffset: 0\n    m_DirectBlendParameter: Speed\n"
                           "    m_Mirror: 0\n",
                           motion, threshold, position, speed);
    }

    std::string TreeWithList(int64_t id, std::string_view name, std::string_view list, std::string_view parameter,
                             std::string_view type, std::string_view parameter_y = "Speed")
    {
        return std::format("--- !u!206 &{}\nBlendTree:\n  m_Name: {}\n  m_Childs:{}"
                           "  m_BlendParameter: {}\n  m_BlendParameterY: {}\n  m_MinThreshold: 0\n"
                           "  m_MaxThreshold: 1\n  m_UseAutomaticThresholds: 1\n  m_NormalizedBlendValues: 0\n"
                           "  m_BlendType: {}\n",
                           id, name, list, parameter, parameter_y, type);
    }

    std::string Tree(int64_t id, std::string_view name, const std::vector<std::string>& children,
                     std::string_view parameter = "Speed", std::string_view type = "0",
                     std::string_view parameter_y = "Speed")
    {
        std::string list = children.empty() ? " []\n" : "\n";
        for (const std::string& child : children)
        {
            list += child;
        }
        return TreeWithList(id, name, list, parameter, type, parameter_y);
    }

    std::string StateDocument(int64_t id, std::string_view name, int64_t tree_id, std::string_view speed = "1")
    {
        return std::format("--- !u!1102 &{}\nAnimatorState:\n  m_Name: {}\n  m_Speed: {}\n  m_Transitions: []\n"
                           "  m_Motion: {{fileID: {}}}\n",
                           id, name, speed, tree_id);
    }

    // パラメータは Float の Speed（0）、Int の Count（1）、Float の Turn（2）。
    std::string Controller(const std::vector<int64_t>& states)
    {
        std::string text = "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n"
                           "--- !u!91 &9100000\nAnimatorController:\n  m_AnimatorParameters:\n"
                           "  - m_Name: Speed\n    m_Type: 1\n  - m_Name: Count\n    m_Type: 3\n"
                           "  - m_Name: Turn\n    m_Type: 1\n"
                           "  m_AnimatorLayers:\n  - m_Name: Base Layer\n    m_StateMachine: {fileID: 401}\n"
                           "--- !u!1107 &401\nAnimatorStateMachine:\n  m_ChildStates:\n";
        for (const int64_t state : states)
        {
            text += std::format("  - m_State: {{fileID: {}}}\n", state);
        }
        return text + std::format("  m_DefaultState: {{fileID: {}}}\n", states.front());
    }

    // 状態 Walk の Motion が、木 501 を指す。
    std::string Walk(std::string_view trees, std::string_view speed = "1")
    {
        return Controller({101}) + StateDocument(101, "Walk", 501, speed) + std::string(trees);
    }

    AnimatorControllerFile Load(const std::string& text)
    {
        auto loaded = LoadAnimatorController(text);
        INFO((loaded ? std::string() : loaded.error().message));
        REQUIRE(loaded.has_value());
        return std::move(*loaded);
    }

    void CheckError(const std::string& text, std::string_view separator)
    {
        const auto loaded = LoadAnimatorController(text);
        REQUIRE_FALSE(loaded.has_value());
        const size_t position = text.find(separator);
        REQUIRE(position != std::string::npos);
        CAPTURE(loaded.error().message);
        CHECK(loaded.error().line ==
              std::count(text.begin(), text.begin() + static_cast<ptrdiff_t>(position), '\n') + 1);
    }

    void CheckNoTree(const AnimatorControllerFile& file)
    {
        REQUIRE(file.desc.states.size() == 1);
        CHECK(file.desc.states[0].blend_tree == -1);
        CHECK(file.desc.states[0].motion == AssetRef{});
        CHECK(file.desc.blend_trees.empty());
    }
}

TEST_CASE("blend tree file: reads the tree")
{
    const auto file = Load(Walk(Tree(501, "Blend",
                                     {Child(Clip(GUID_A), "0", "1", "{x: 0.5, y: -2}"), Child(Clip(GUID_B), "1", "-2"),
                                      Child(Clip(GUID_C), "3", "0.5")})));

    CHECK(file.warnings.empty());
    CHECK(file.desc.states[0].motion == AssetRef{});
    CHECK(file.desc.states[0].blend_tree == 0);
    REQUIRE(file.desc.blend_trees.size() == 1);
    const BlendTreeDesc expected{
        .name = "Blend",
        .parameter_x = 0,
        .children = {{.motion = Ref(GUID_A), .threshold = 0.0f, .position = {0.5f, -2.0f}, .speed = 1.0f},
                     {.motion = Ref(GUID_B), .threshold = 1.0f, .speed = -2.0f},
                     {.motion = Ref(GUID_C), .threshold = 3.0f, .speed = 0.5f}}};
    CHECK(file.desc.blend_trees[0] == expected);
}

TEST_CASE("blend tree file: reads nested trees")
{
    const auto file =
        Load(Walk(Tree(501, "Outer", {Child(Clip(GUID_A)), Child(Local(502), "1"), Child(Clip(GUID_B), "2")}) +
                  Tree(502, "Inner", {Child(Clip(GUID_B)), Child(Clip(GUID_C), "1")})));

    CHECK(file.warnings.empty());
    REQUIRE(file.desc.blend_trees.size() == 2);
    const BlendTreeDesc& outer = file.desc.blend_trees[0];
    CHECK(outer.name == "Outer");
    REQUIRE(outer.children.size() == 3);
    CHECK(outer.children[0].blend_tree == -1);
    CHECK(outer.children[1].blend_tree == 1);
    CHECK(outer.children[1].motion == AssetRef{});
    CHECK(outer.children[2].motion == Ref(GUID_B));
    CHECK(file.desc.blend_trees[1].name == "Inner");
    REQUIRE(file.desc.blend_trees[1].children.size() == 2);
    CHECK(file.desc.blend_trees[1].children[1].motion == Ref(GUID_C));
}

TEST_CASE("blend tree file: two states copy the same tree")
{
    const auto file = Load(Controller({101, 102}) + StateDocument(101, "Walk", 501) + StateDocument(102, "Run", 501) +
                           Tree(501, "Blend", {Child(Clip(GUID_A)), Child(Clip(GUID_B), "1")}));

    CHECK(file.warnings.empty());
    REQUIRE(file.desc.blend_trees.size() == 2);
    CHECK(file.desc.states[0].blend_tree == 0);
    CHECK(file.desc.states[1].blend_tree == 1);
    CHECK(file.desc.blend_trees[0] == file.desc.blend_trees[1]);
    CHECK(file.desc.blend_trees[1].children.size() == 2);
}

TEST_CASE("blend tree file: a loop is cut")
{
    SUBCASE("itself")
    {
        const auto file = Load(Walk(Tree(501, "Blend", {Child(Clip(GUID_A)), Child(Local(501), "1")})));
        REQUIRE(file.warnings.size() == 1);
        CHECK(file.warnings[0] == "状態 Walk の Blend Tree Blend: 子 1 の Blend Tree は、もう使われている");
        REQUIRE(file.desc.blend_trees.size() == 1);
        CHECK(file.desc.blend_trees[0].children.at(1) == BlendTreeChildDesc{.threshold = 1.0f});
    }
    SUBCASE("each other")
    {
        const auto file = Load(Walk(Tree(501, "One", {Child(Local(502))}) + Tree(502, "Two", {Child(Local(501))})));
        CHECK(file.warnings.size() == 1);
        REQUIRE(file.desc.blend_trees.size() == 2);
        CHECK(file.desc.blend_trees[1].children.at(0) == BlendTreeChildDesc{});
    }
}

TEST_CASE("blend tree file: unusable trees")
{
    std::string parameter = "Speed";
    std::string type = "0";
    std::string reason;
    SUBCASE("a missing parameter")
    {
        parameter = "Missing";
        reason = "Float のパラメータ Missing が無い";
    }
    SUBCASE("an int parameter")
    {
        parameter = "Count";
        reason = "Float のパラメータ Count が無い";
    }
    SUBCASE("direct")
    {
        type = "4";
        reason = "種類 Direct は使えない";
    }
    CAPTURE(reason);
    const std::vector<std::string> clips = {Child(Clip(GUID_A)), Child(Clip(GUID_B), "1", "0")};

    const auto outer = Load(Walk(Tree(501, "Blend", clips, parameter, type)));
    CheckNoTree(outer);
    REQUIRE(outer.warnings.size() == 1);
    CHECK(outer.warnings[0] == "状態 Walk の Blend Tree Blend: " + reason);

    const auto inner = Load(Walk(Tree(501, "Outer", {Child(Local(502)), Child(Clip(GUID_C), "1")}) +
                                 Tree(502, "Inner", clips, parameter, type)));
    REQUIRE(inner.warnings.size() == 1);
    CHECK(inner.warnings[0] == "状態 Walk の Blend Tree Inner: " + reason);
    REQUIRE(inner.desc.blend_trees.size() == 2);
    CHECK(inner.desc.blend_trees[0].children.at(0).blend_tree == 1);
    CHECK(inner.desc.blend_trees[1] == BlendTreeDesc{.name = "Inner"});
}

TEST_CASE("blend tree file: a 2d tree without y is unusable")
{
    for (const std::string_view type : {"1", "2", "3"})
    {
        CAPTURE(type);
        const auto file =
            Load(Walk(Tree(501, "Blend", {Child(Clip(GUID_A)), Child(Clip(GUID_B), "1")}, "Speed", type, "Missing")));
        CheckNoTree(file);
        CHECK(file.warnings.size() == 1);
    }
}

TEST_CASE("blend tree file: reads the 2d types")
{
    for (const auto& [type, expected] :
         {std::pair{"1", BlendTreeType::SimpleDirectional2D}, std::pair{"2", BlendTreeType::FreeformDirectional2D},
          std::pair{"3", BlendTreeType::FreeformCartesian2D}})
    {
        CAPTURE(type);
        const auto file =
            Load(Walk(Tree(501, "Blend", {Child(Clip(GUID_A), "0", "1", "{x: 0.5, y: -1}")}, "Speed", type, "Turn")));
        CHECK(file.warnings.empty());
        REQUIRE(file.desc.blend_trees.size() == 1);
        const BlendTreeDesc& tree = file.desc.blend_trees[0];
        CHECK(tree.type == expected);
        CHECK(tree.parameter_x == 0);
        CHECK(tree.parameter_y == 2);
        REQUIRE(tree.children.size() == 1);
        CHECK(tree.children[0].position == Float2{0.5f, -1.0f});
    }
}

TEST_CASE("blend tree file: a 2d tree needs both parameters")
{
    const auto load = [](std::string_view x, std::string_view type, std::string_view y) {
        return Load(Walk(Tree(501, "Blend", {Child(Clip(GUID_A))}, x, type, y)));
    };
    const auto check = [&](std::string_view x, std::string_view y, std::string_view missing) {
        const auto file = load(x, "1", y);
        CheckNoTree(file);
        REQUIRE(file.warnings.size() == 1);
        CHECK(file.warnings[0] == std::format("状態 Walk の Blend Tree Blend: Float のパラメータ {} が無い", missing));
    };
    check("Speed", "MissingY", "MissingY");
    check("MissingX", "Turn", "MissingX");
    check("Speed", "Count", "Count");
    check("MissingX", "MissingY", "MissingX");

    const auto line = load("Speed", "0", "MissingY");
    CHECK(line.warnings.empty());
    REQUIRE(line.desc.blend_trees.size() == 1);
    CHECK(line.desc.blend_trees[0].parameter_y == -1);
}

TEST_CASE("blend tree file: a missing child motion is reported")
{
    const auto file = Load(Walk(Tree(501, "Blend", {Child(Local(777), "0.25"), Child(Clip(GUID_A), "1")})));

    REQUIRE(file.desc.blend_trees.size() == 1);
    REQUIRE(file.desc.blend_trees[0].children.size() == 2);
    CHECK(file.desc.blend_trees[0].children[0] == BlendTreeChildDesc{.threshold = 0.25f});
    REQUIRE(file.warnings.size() == 1);
    CHECK(file.warnings[0] == "状態 Walk の Blend Tree Blend: 子 0 の Motion が無い（fileID 777）");
}

TEST_CASE("blend tree file: an empty child motion is not reported")
{
    const auto file = Load(Walk(Tree(501, "Blend", {Child(Local(0), "0.25"), Child(Clip(GUID_A), "1")})));

    REQUIRE(file.desc.blend_trees.size() == 1);
    REQUIRE(file.desc.blend_trees[0].children.size() == 2);
    CHECK(file.desc.blend_trees[0].children[0] == BlendTreeChildDesc{.threshold = 0.25f});
    CHECK(file.warnings.empty());
}

TEST_CASE("blend tree file: trees below an unusable tree are dropped")
{
    const std::string below =
        Tree(502, "M", {Child(Local(503))}, "Speed", "4") + Tree(503, "G", {Child(Clip(GUID_A))}, "Missing");

    const auto inner = Load(Walk(Tree(501, "Outer", {Child(Clip(GUID_B)), Child(Local(502), "1")}) + below));
    REQUIRE(inner.desc.blend_trees.size() == 2);
    CHECK(inner.desc.blend_trees[1] == BlendTreeDesc{.name = "M"});
    REQUIRE(inner.warnings.size() == 1);
    CHECK(inner.warnings[0] == "状態 Walk の Blend Tree M: 種類 Direct は使えない");

    const auto outer = Load(Walk(Tree(501, "Outer", {Child(Local(502))}, "Speed", "4") + below));
    CheckNoTree(outer);
    REQUIRE(outer.warnings.size() == 1);
    CHECK(outer.warnings[0] == "状態 Walk の Blend Tree Outer: 種類 Direct は使えない");
}

TEST_CASE("blend tree file: a zero speed becomes 0.01")
{
    const auto file = Load(Walk(Tree(501, "Blend", {Child(Clip(GUID_A), "0", "0"), Child(Local(502), "1", "0")}) +
                                Tree(502, "Inner", {Child(Clip(GUID_B))})));

    REQUIRE(file.desc.blend_trees.size() == 2);
    CHECK(file.desc.blend_trees[0].children.at(0).speed == 0.01f);
    REQUIRE(file.warnings.size() == 1);
    CHECK(file.warnings[0] == "状態 Walk の Blend Tree Blend: 子 0 の Speed が 0（0.01 にする）");
}

TEST_CASE("blend tree file: missing values use the defaults")
{
    const auto file = Load(Walk(Tree(501, "Blend", {"  - m_Motion: " + Clip(GUID_A) + "\n"})));

    CHECK(file.warnings.empty());
    REQUIRE(file.desc.blend_trees.size() == 1);
    REQUIRE(file.desc.blend_trees[0].children.size() == 1);
    CHECK(file.desc.blend_trees[0].children[0] ==
          BlendTreeChildDesc{.motion = Ref(GUID_A), .threshold = 0.0f, .position = {0.0f, 0.0f}, .speed = 1.0f});
}

TEST_CASE("blend tree file: broken values are errors")
{
    constexpr std::string_view OUTER = "--- !u!206 &501\n";
    constexpr std::string_view INNER = "--- !u!206 &502\n";
    const std::string broken_speed = Child(Clip(GUID_A), "0", "abc");

    SUBCASE("an unknown type")
    {
        CheckError(Walk(Tree(501, "Blend", {}, "Speed", "5")), OUTER);
    }
    SUBCASE("a threshold")
    {
        CheckError(Walk(Tree(501, "Blend", {Child(Clip(GUID_A), "abc")})), OUTER);
    }
    SUBCASE("a child list")
    {
        CheckError(Walk(TreeWithList(501, "Blend", " 3\n", "Speed", "0")), OUTER);
    }
    SUBCASE("a guid")
    {
        CheckError(Walk(Tree(501, "Blend", {Child(Clip("xyz"))})), OUTER);
    }
    SUBCASE("a position")
    {
        CheckError(Walk(Tree(501, "Blend", {Child(Clip(GUID_A), "0", "1", "3")})), OUTER);
        CheckError(Walk(Tree(501, "Blend", {Child(Clip(GUID_A), "0", "1", "{x: abc, y: 0}")})), OUTER);
    }
    SUBCASE("below an unusable outer tree")
    {
        CheckError(Walk(Tree(501, "Outer", {Child(Local(502))}, "Speed", "4") + Tree(502, "Inner", {broken_speed})),
                   INNER);
    }
    SUBCASE("two levels below")
    {
        CheckError(Walk(Tree(501, "Outer", {Child(Clip(GUID_B)), Child(Local(502), "1")}) +
                        Tree(502, "M", {Child(Local(503))}, "Speed", "4") + Tree(503, "G", {broken_speed}, "Missing")),
                   "--- !u!206 &503\n");
    }
}

TEST_CASE("blend tree file: a broken state value keeps the state line")
{
    SUBCASE("a usable tree")
    {
        CheckError(Walk(Tree(501, "Blend", {Child(Clip(GUID_A))}), "abc"), STATE);
    }
    SUBCASE("nested trees")
    {
        CheckError(Walk(Tree(501, "Outer", {Child(Local(502))}) + Tree(502, "Inner", {Child(Clip(GUID_A))}), "abc"),
                   STATE);
    }
    SUBCASE("a direct tree")
    {
        CheckError(Walk(Tree(501, "Blend", {Child(Clip(GUID_A))}, "Speed", "4"), "abc"), STATE);
    }
}

TEST_CASE("blend tree file: reads the file written by the editor")
{
    const std::string text = SDEngine::Tests::ReadAllBytes(SDEngine::Tests::FindRepositoryRoot() / "Tests" / "Data" /
                                                           "AnimatorController" / "blend_tree_sample.controller");
    REQUIRE_FALSE(text.empty());
    const auto file = Load(text);

    CHECK(file.warnings.empty());
    REQUIRE(file.desc.states.size() == 2);
    CHECK(file.desc.states[0].motion == Ref(GUID_A));
    CHECK(file.desc.states[0].blend_tree == -1);
    CHECK(file.desc.states[1].motion == AssetRef{});
    CHECK(file.desc.states[1].blend_tree == 0);
    REQUIRE(file.desc.blend_trees.size() == 2);
    CHECK(file.desc.blend_trees[0] ==
          BlendTreeDesc{.name = "Move Tree",
                        .type = BlendTreeType::Simple1D,
                        .parameter_x = 0,
                        .parameter_y = -1,
                        .children = {BlendTreeChildDesc{.motion = Ref(GUID_A)},
                                     BlendTreeChildDesc{.blend_tree = 1, .threshold = 0.5f},
                                     BlendTreeChildDesc{.motion = Ref(GUID_B), .threshold = 1.0f, .speed = -2.0f}}});
    CHECK(file.desc.blend_trees[1] ==
          BlendTreeDesc{.name = "Turn Tree",
                        .type = BlendTreeType::FreeformCartesian2D,
                        .parameter_x = 0,
                        .parameter_y = 1,
                        .children = {BlendTreeChildDesc{.motion = Ref(GUID_B), .threshold = -1.0f, .speed = 1.5f},
                                     BlendTreeChildDesc{.threshold = 3.0f, .position = Float2{1.0f, -0.5f}}}});
}
