#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Asset/ComponentYaml.h"
#include "Asset/PrefabExpander.h"
#include "Common/TestData.h"
#include "Core/Gradient.h"
#include "Core/Guid.h"
#include "Core/Reflection/FieldJson.h"
#include "Core/Reflection/FieldJsonCollections.h"
#include "Core/Reflection/TypeRegistry.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"
#include "Scene/TestComponents.h"

using namespace SDEngine;

// 曲線、色の変化、構造体の、Prefab の上書き。値の全体を 1 行の {...} で持つ。
namespace
{
    constexpr std::string_view PREFAB_GUID = "eeeeeeeeeeeeeeeeffffffffffffffff";
    constexpr int64_t ROOT_FILE_ID = 100;
    constexpr int64_t VALUES_FILE_ID = 510;
    constexpr int64_t POSE_FILE_ID = 520;
    constexpr int64_t INSTANCE_FILE_ID = 1001;
    constexpr std::string_view HEADER = "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n";

    struct Override
    {
        int64_t target;
        std::string path;
        std::string value;
    };

    const ComponentTypeInfo& ValuesInfo()
    {
        const auto info = TypeRegistry::Get().FindComponent("TestParticleValues");
        REQUIRE(info);
        return info->get();
    }

    // 項目 1 つを、エンジンがファイルに書く 1 行の値にする。
    template <typename T> std::string ValueText(std::string_view field, const T& value)
    {
        const auto line = Asset::WriteComponentYaml(ValuesInfo(), {{std::string(field), FieldToJson(value)}}, {});
        REQUIRE(line);
        const size_t begin = line->find(": ") + 2;
        return line->substr(begin, line->size() - begin - 1);
    }

    // Transform、TestParticleValues、TestPose を持つ Box だけの Prefab。
    // with_lines が false なら、2 つのコンポーネントは項目の行を持たない（読むと既定値になる）。
    std::string PrefabYaml(bool with_lines)
    {
        std::string text(HEADER);
        text += "--- !u!1 &100\nGameObject:\n  serializedVersion: 1\n"
                "  m_EntityGuid: 00000000000000010000000000000064\n  m_Name: \"Box\"\n  m_IsActive: 1\n"
                "  m_TagString: \"Untagged\"\n  m_Layer: 0\n  m_StaticEditorFlags: 0\n  m_Component:\n"
                "  - component: {fileID: 500}\n  - component: {fileID: 510}\n  - component: {fileID: 520}\n"
                "--- !u!4 &500\nTransform:\n  serializedVersion: 1\n  m_GameObject: {fileID: 100}\n"
                "  m_LocalPosition: {x: 0, y: 0, z: 0}\n  m_LocalRotation: {x: 0, y: 0, z: 0, w: 1}\n"
                "  m_LocalScale: {x: 1, y: 1, z: 1}\n  m_Father: {fileID: 0}\n"
                "--- !u!114 &510\nMonoBehaviour:\n  serializedVersion: 1\n  m_GameObject: {fileID: 100}\n"
                "  m_TypeName: \"TestParticleValues\"\n";
        if (with_lines)
        {
            text += "  m_Fade: " + ValueText("fade", Curve{}) + "\n";
            text += "  m_Ramp: " + ValueText("ramp", Gradient{}) + "\n";
            text += "  m_Amount: " + ValueText("amount", MinMaxCurve{.scalar = 5.0f}) + "\n";
        }
        text += "--- !u!114 &520\nMonoBehaviour:\n  serializedVersion: 1\n  m_GameObject: {fileID: 100}\n"
                "  m_TypeName: \"TestPose\"\n";
        if (with_lines)
        {
            text += "  m_Label: \"pose\"\n";
        }
        return text;
    }

    std::string SceneYaml(const std::vector<Override>& overrides)
    {
        std::string text(HEADER);
        text += std::format("--- !u!1001 &{}\nPrefabInstance:\n  serializedVersion: 2\n  m_Modification:\n"
                            "    serializedVersion: 3\n    m_TransformParent: {{fileID: 0}}\n    m_Modifications:\n",
                            INSTANCE_FILE_ID);
        for (const Override& entry : overrides)
        {
            text += std::format("    - target: {{fileID: {}, guid: {}, type: 3}}\n      propertyPath: {}\n"
                                "      value: {}\n      objectReference: {{fileID: 0}}\n",
                                entry.target, PREFAB_GUID, entry.path, Asset::QuoteYamlString(entry.value));
        }
        text += std::format("    m_RemovedComponents: []\n    m_RemovedGameObjects: []\n    m_AddedGameObjects: []\n"
                            "    m_AddedComponents: []\n  m_SourcePrefab: {{fileID: 100100000, guid: {}, type: 3}}\n",
                            PREFAB_GUID);
        return text;
    }

    // 上書きを当てたシーンを読み、Box のコンポーネントを返す。
    template <typename T> T LoadBox(bool with_lines, const std::vector<Override>& overrides)
    {
        const Asset::PrefabTextSource source = [with_lines](std::string_view guid) -> std::optional<std::string> {
            return guid == PREFAB_GUID ? std::optional(PrefabYaml(with_lines)) : std::nullopt;
        };
        Scene::Scene scene;
        REQUIRE(Scene::LoadSceneYaml(scene, SceneYaml(overrides), source));
        const auto box = scene.FindEntity(Asset::PrefabEntityGuid(INSTANCE_FILE_ID, ROOT_FILE_ID));
        REQUIRE(box);
        return box->Get<T>();
    }
}

// 値は、C# の PrefabOverridesTests.MinMaxCurveAndGradient_AreRestoredFromTheFile と同じ。
TEST_CASE("Prefab: a min max curve override is read")
{
    const MinMaxCurve amount{MinMaxCurveMode::TwoConstants, 3.0f, 1.0f};
    const Gradient ramp{GradientMode::Fixed,
                        {{0.0f, {1.0f, 0.0f, 0.0f, 1.0f}}, {1.0f, {0.0f, 0.0f, 1.0f, 1.0f}}},
                        {{0.0f, 1.0f}, {1.0f, 0.5f}}};
    const Curve fade{{{0.0f, 0.0f, 0.0f, 1.0f}, {0.5f, 1.0f, 0.0f, 0.0f}, {1.0f, 0.0f, -1.0f, 0.0f}}, 2, 2};
    const std::vector<Override> overrides{
        {VALUES_FILE_ID, "m_Amount", ValueText("amount", amount)},
        {VALUES_FILE_ID, "m_Ramp", ValueText("ramp", ramp)},
        {VALUES_FILE_ID, "m_Fade", ValueText("fade", fade)},
    };
    REQUIRE(overrides[0].value.starts_with('{'));

    // 元の Prefab に項目の行があるものと、無いもの。
    for (const bool with_lines : {true, false})
    {
        CAPTURE(with_lines);
        const TestParticleValues values = LoadBox<TestParticleValues>(with_lines, overrides);
        CHECK(values.amount == amount);
        CHECK(values.ramp == ramp);
        CHECK(values.fade == fade);
        // 上書きしていない項目は、元の Prefab のまま。
        CHECK(values.tint == MinMaxGradient{});
    }
}

TEST_CASE("Prefab: a broken value is not applied")
{
    std::ifstream stream(SDEngine::Tests::TestDataPath("Particles/gradient_invalid.json"), std::ios::binary);
    REQUIRE(stream);
    const auto nine_keys = nlohmann::json::parse(stream).at("gradients").at(0);
    REQUIRE(nine_keys.at("name").get<std::string>() == "color_count_9");

    const std::vector<Override> broken{
        {VALUES_FILE_ID, "m_Amount", "{scalar: x}"},
        {VALUES_FILE_ID, "m_Amount", "{foo: 1}"},
        {VALUES_FILE_ID, "m_Amount", "{scalar: 1"},
        {VALUES_FILE_ID, "m_Amount", "{scalar: @x}"},
        {VALUES_FILE_ID, "m_Amount", "{scalar: \"1}"},
        // 値の全体は、1 行の 1 つの {...}。エディタと同じ値だけを当てる。
        {VALUES_FILE_ID, "m_Amount", "{scalar: 1,\n minScalar: 2}"},
        {VALUES_FILE_ID, "m_Amount", "{scalar: 1} x"},
        {VALUES_FILE_ID, "m_Amount", "{scalar: 1}}"},
        {VALUES_FILE_ID, "m_Amount", "scalar: 1"},
        {VALUES_FILE_ID, "m_Ramp", nine_keys.at("yaml").get<std::string>()},
        // 中の 1 つだけの上書きは、当てない。
        {VALUES_FILE_ID, "m_Amount.scalar", "9"},
    };
    for (const bool with_lines : {true, false})
    {
        for (const Override& entry : broken)
        {
            CAPTURE(with_lines);
            CAPTURE(entry.path);
            CAPTURE(entry.value);
            // シーンは読める。値は元の Prefab のまま。
            const TestParticleValues values = LoadBox<TestParticleValues>(with_lines, {entry});
            CHECK(values.amount == MinMaxCurve{.scalar = 5.0f});
            CHECK(values.ramp == Gradient{});
        }

        // 文字列の項目は、`{` で始まっても辞書にしない。
        CAPTURE(with_lines);
        CHECK(LoadBox<TestPose>(with_lines, {{POSE_FILE_ID, "m_Label", "{a}"}}).label == "{a}");
    }
}
