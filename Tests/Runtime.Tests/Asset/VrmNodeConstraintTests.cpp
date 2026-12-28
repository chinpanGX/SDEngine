#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Asset/Vrm/VrmImporter.h"
#include "Asset/Vrm/VrmNodeConstraint.h"
#include "Asset/VrmTestHelpers.h"
#include "Common/TemporaryDirectory.h"
#include "Common/TestData.h"
#include "Core/Log.h"
#include "Core/StringConversion.h"

namespace
{
    using nlohmann::json;
    using SDEngine::Float3;
    using SDEngine::Asset::ImportVrmFromMemory;
    using SDEngine::Asset::VrmConstraintType;
    using SDEngine::Asset::VrmModel;
    using SDEngine::Asset::VrmNodeConstraint;
    using SDEngine::Tests::BuildGlb;

    constexpr std::string_view EXTENSION = "VRMC_node_constraint";

    // 読んでいるあいだに書かれたログを集める。
    struct LogCapture
    {
        std::vector<std::string> warnings;
        std::vector<std::string> messages;
        SDEngine::LogSinkHandle handle = SDEngine::AddLogSink([this](const SDEngine::LogEntry& entry) {
            this->messages.push_back(entry.message);
            if (entry.level == SDEngine::LogLevel::Warning)
            {
                this->warnings.push_back(entry.message);
            }
        });

        LogCapture() = default;
        LogCapture(const LogCapture&) = delete;
        LogCapture& operator=(const LogCapture&) = delete;
        ~LogCapture()
        {
            SDEngine::RemoveLogSink(this->handle);
        }
    };

    json Extension(json constraint)
    {
        return {{"specVersion", "1.0"}, {"constraint", std::move(constraint)}};
    }

    json Rotation(int source)
    {
        return Extension({{"rotation", {{"source", source}}}});
    }

    json Roll(int source)
    {
        return Extension({{"roll", {{"source", source}, {"rollAxis", "X"}}}});
    }

    json Aim(int source, const std::string& axis = "PositiveX")
    {
        return Extension({{"aim", {{"source", source}, {"aimAxis", axis}}}});
    }

    struct TestNode
    {
        int parent = -1;
        // null のときは、制約が無い。
        json extension;
    };

    // ノード 0 が根で hips の VRM。
    json MakeVrmJson(const std::vector<TestNode>& nodes)
    {
        json root = json::parse(R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],
            "extensionsUsed":["VRMC_vrm","VRMC_node_constraint"],
            "extensions":{"VRMC_vrm":{"specVersion":"1.0","humanoid":{"humanBones":{"hips":{"node":0}}}}}})");
        root["nodes"] = json::array();
        for (size_t i = 0; i < nodes.size(); ++i)
        {
            root["nodes"].push_back({{"name", std::format("node{}", i)}});
        }
        for (size_t i = 0; i < nodes.size(); ++i)
        {
            if (nodes[i].parent >= 0)
            {
                root["nodes"][static_cast<size_t>(nodes[i].parent)]["children"].push_back(i);
            }
            if (!nodes[i].extension.is_null())
            {
                root["nodes"][i]["extensions"][EXTENSION] = nodes[i].extension;
            }
        }
        return root;
    }

    std::vector<VrmNodeConstraint> Import(const json& root)
    {
        const auto vrm = ImportVrmFromMemory(BuildGlb(root.dump()));
        REQUIRE(vrm.has_value());
        return vrm->node_constraints;
    }

    std::vector<uint32_t> Order(const std::vector<TestNode>& nodes)
    {
        std::vector<uint32_t> order;
        for (const VrmNodeConstraint& constraint : Import(MakeVrmJson(nodes)))
        {
            order.push_back(constraint.node);
        }
        return order;
    }
}

TEST_CASE("vrm constraint: the bundled model has eight rolls and six aims")
{
    const std::string path =
        SDEngine::Tests::AssetsPath("Characters/VRM1_Constraint_Twist_Sample/VRM1_Constraint_Twist_Sample.vrm");
    const LogCapture log;
    const auto vrm = SDEngine::Asset::ImportVrm(path);
    REQUIRE(vrm.has_value());
    CHECK(std::ranges::none_of(log.messages, [](const std::string& message) { return message.contains(EXTENSION); }));

    const auto count = [&](VrmConstraintType type) {
        return std::ranges::count(vrm->node_constraints, type, &VrmNodeConstraint::type);
    };
    CHECK(count(VrmConstraintType::Roll) == 8);
    CHECK(count(VrmConstraintType::Aim) == 6);
    CHECK(count(VrmConstraintType::Rotation) == 0);

    const json root = SDEngine::Tests::ReadGlbJsonChunk(path);
    const auto expected_axis = [](const std::string& name) -> Float3 {
        const float sign = name.starts_with("Negative") ? -1.0f : 1.0f;
        return name.ends_with('X')   ? Float3{sign, 0, 0}
               : name.ends_with('Y') ? Float3{0, sign, 0}
                                     : Float3{0, 0, name.size() == 1 ? 1.0f : -sign};
    };
    for (const VrmNodeConstraint& constraint : vrm->node_constraints)
    {
        CAPTURE(constraint.node);
        const json& source = root["nodes"][constraint.node]["extensions"][EXTENSION]["constraint"];
        const bool is_roll = constraint.type == VrmConstraintType::Roll;
        REQUIRE(source.contains(is_roll ? "roll" : "aim"));
        const json& body = source[is_roll ? "roll" : "aim"];
        CHECK(constraint.source == body["source"].get<uint32_t>());
        CHECK(constraint.axis == expected_axis(body[is_roll ? "rollAxis" : "aimAxis"].get<std::string>()));
        CHECK(constraint.weight == body.value("weight", 1.0f));
    }
}

TEST_CASE("vrm constraint: axes are converted to the left-handed space")
{
    const std::vector<std::pair<std::string, Float3>> cases = {
        {"PositiveX", {1, 0, 0}},  {"NegativeX", {-1, 0, 0}}, {"PositiveY", {0, 1, 0}},
        {"NegativeY", {0, -1, 0}}, {"PositiveZ", {0, 0, -1}}, {"NegativeZ", {0, 0, 1}},
    };
    for (const auto& [name, axis] : cases)
    {
        CAPTURE(name);
        const auto constraints = Import(MakeVrmJson({{}, {0, Aim(2, name)}, {0, {}}}));
        REQUIRE(constraints.size() == 1);
        CHECK(constraints[0].type == VrmConstraintType::Aim);
        CHECK(constraints[0].axis == axis);
        CHECK(constraints[0].weight == 1.0f);
    }
}

TEST_CASE("vrm constraint: constraints are sorted by dependency")
{
    CHECK(Order({{}, {0, Rotation(2)}, {0, Rotation(3)}, {0, {}}}) == std::vector<uint32_t>{2, 1});
    CHECK(Order({{}, {0, {}}, {0, Rotation(1)}, {0, Rotation(2)}}) == std::vector<uint32_t>{2, 3});

    // Aim の親が Roll で動く。
    CHECK(Order({{}, {2, Aim(3)}, {0, Roll(3)}, {0, {}}}) == std::vector<uint32_t>{2, 1});
    CHECK(Order({{}, {0, {}}, {0, Roll(1)}, {2, Aim(1)}}) == std::vector<uint32_t>{2, 3});

    // Aim の相手の親が Roll で動く。
    CHECK(Order({{}, {0, Aim(2)}, {3, {}}, {0, Roll(4)}, {0, {}}}) == std::vector<uint32_t>{3, 1});

    // 頼る関係が無ければ、ノードの番号の順。
    CHECK(Order({{}, {0, Roll(3)}, {0, Rotation(3)}, {0, {}}}) == std::vector<uint32_t>{1, 2});
}

TEST_CASE("vrm constraint: broken constraints are skipped")
{
    std::vector<std::pair<std::string, json>> cases;
    const std::vector<json> not_objects = {1, "x", json::array(), nullptr};
    for (const json& value : not_objects)
    {
        cases.emplace_back("constraint " + value.dump(), Extension(value));
        for (const char* kind : {"roll", "aim", "rotation"})
        {
            cases.emplace_back(kind + (" " + value.dump()), Extension({{kind, value}}));
        }
    }
    // 拡張の値がオブジェクトでない glTF は、cgltf がファイルごと失敗にする。それでも読めることを見る。
    for (const json& value : std::vector<json>{1, "x", json::array(), nullptr})
    {
        cases.emplace_back("extension " + value.dump(), value);
    }
    cases.emplace_back("no constraint", json{{"specVersion", "1.0"}});

    const auto change = [](json base, const char* pointer, json value) {
        base[json::json_pointer(pointer)] = std::move(value);
        return base;
    };
    const auto remove = [](json base, const char* parent, const char* key) {
        base[json::json_pointer(parent)].erase(key);
        return base;
    };
    cases.emplace_back("no specVersion", remove(Rotation(2), "", "specVersion"));
    cases.emplace_back("numeric specVersion", change(Rotation(2), "/specVersion", 1.0));
    cases.emplace_back("other specVersion", change(Rotation(2), "/specVersion", "1.1"));
    cases.emplace_back("no kind", Extension(json::object()));
    cases.emplace_back("two kinds", change(Rotation(2), "/constraint/roll", {{"source", 2}, {"rollAxis", "X"}}));
    cases.emplace_back("no source", remove(Rotation(2), "/constraint/rotation", "source"));
    for (const json& source : std::vector<json>{"2", 2.5, -1, 4, UINT64_MAX, 1})
    {
        cases.emplace_back("source " + source.dump(), change(Rotation(2), "/constraint/rotation/source", source));
    }
    cases.emplace_back("no rollAxis", remove(Roll(2), "/constraint/roll", "rollAxis"));
    cases.emplace_back("no aimAxis", remove(Aim(2), "/constraint/aim", "aimAxis"));
    for (const json& axis : std::vector<json>{1, "W", "x"})
    {
        cases.emplace_back("rollAxis " + axis.dump(), change(Roll(2), "/constraint/roll/rollAxis", axis));
        cases.emplace_back("aimAxis " + axis.dump(), change(Aim(2), "/constraint/aim/aimAxis", axis));
    }
    for (const json& weight : std::vector<json>{"1", nullptr, -0.1, 1.1})
    {
        cases.emplace_back("weight " + weight.dump(), change(Rotation(2), "/constraint/rotation/weight", weight));
    }

    for (const auto& [name, extension] : cases)
    {
        CAPTURE(name);
        // ノード 1 が壊れた制約、ノード 3 が正しい制約。
        json root = MakeVrmJson({{}, {0, {}}, {0, {}}, {0, Rotation(2)}});
        root["nodes"][1]["extensions"][EXTENSION] = extension;
        const LogCapture log;
        const auto constraints = Import(root);
        REQUIRE(constraints.size() == 1);
        CHECK(constraints[0].node == 3);
        REQUIRE(log.warnings.size() == 1);
        CHECK(log.warnings[0].contains("ノード 1 "));
    }
}

TEST_CASE("vrm constraint: an extension that is not an object is skipped in a file")
{
    const SDEngine::Tests::TemporaryDirectory directory;
    json root = MakeVrmJson({{}, {0, {}}, {0, {}}, {0, Rotation(2)}});
    root["nodes"][1]["extensions"][EXTENSION] = 1;
    const std::vector<std::byte> glb = BuildGlb(root.dump());
    const std::filesystem::path file = directory.GetPath() / "broken.vrm";
    SDEngine::Tests::WriteTextFile(file, std::string_view(reinterpret_cast<const char*>(glb.data()), glb.size()));

    const LogCapture log;
    const auto vrm = SDEngine::Asset::ImportVrm(SDEngine::ToUtf8(file.wstring()));
    REQUIRE(vrm.has_value());
    REQUIRE(vrm->node_constraints.size() == 1);
    CHECK(vrm->node_constraints[0].node == 3);
    REQUIRE(log.warnings.size() == 1);
    CHECK(log.warnings[0].contains("ノード 1 "));
}

TEST_CASE("vrm constraint: json without usable nodes gives no constraints")
{
    const std::vector<int32_t> parents = {-1};
    for (const char* text :
         {R"({})", R"({"nodes":1})", R"({"nodes":[1]})", R"({"nodes":[{"extensions":[]}]})", R"([])"})
    {
        CAPTURE(text);
        const LogCapture log;
        std::vector<VrmNodeConstraint> constraints;
        CHECK_NOTHROW(constraints = SDEngine::Asset::ReadNodeConstraints(json::parse(text), parents));
        CHECK(constraints.empty());
        CHECK(log.warnings.empty());
    }
}

TEST_CASE("vrm constraint: cycles are skipped")
{
    const LogCapture log;
    // 1 と 2 は互いを、3 は自分の子の 4 を、5 は循環する 1 を相手にする。6 だけが正しい。
    const auto order =
        Order({{}, {0, Rotation(2)}, {0, Rotation(1)}, {0, Aim(4)}, {3, {}}, {0, Rotation(1)}, {0, Rotation(0)}});
    CHECK(order == std::vector<uint32_t>{6});
    REQUIRE(log.warnings.size() == 4);
    for (const int node : {1, 2, 3, 5})
    {
        CAPTURE(node);
        CHECK(std::ranges::count_if(log.warnings, [&](const std::string& message) {
                  return message.contains(std::format("ノード {} ", node));
              }) == 1);
    }
}
