#include <limits>
#include <ostream>
#include <string>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Asset/ComponentYaml.h"
#include "Common/TestGuid.h"
#include "Core/Reflection/TypeRegistry.h"
#include "Scene/Animator.h"
#include "Scene/Audio/AudioSource.h"
#include "Scene/Component.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/TestComponents.h"

using SDEngine::FieldError;
using SDEngine::Asset::ReadComponentYaml;
using SDEngine::Asset::WriteComponentYaml;
using SDEngine::Asset::YamlEntityIds;
using SDEngine::Tests::TestGuid;

namespace
{
    const SDEngine::ComponentTypeInfo& Info(const char* type_name)
    {
        const auto info = SDEngine::TypeRegistry::Get().FindComponent(type_name);
        REQUIRE(info.has_value());
        return info->get();
    }

    const SDEngine::Scene::ComponentOps& Ops(const char* type_name)
    {
        const auto ops = SDEngine::Scene::ComponentRegistry::Get().Find(type_name);
        REQUIRE(ops.has_value());
        return ops->get();
    }

    // 対応表を持つ、テスト用のエンティティ参照の fileID。TestGuid(5) が fileID 4242。
    YamlEntityIds TestEntityIds()
    {
        return YamlEntityIds{
            .to_file_id = [](const SDEngine::Guid& guid) -> std::optional<int64_t> {
                return guid == TestGuid(5) ? std::optional<int64_t>(4242) : std::nullopt;
            },
            .from_file_id = [](int64_t file_id) -> std::optional<SDEngine::Guid> {
                return file_id == 4242 ? std::optional<SDEngine::Guid>(TestGuid(5)) : std::nullopt;
            },
        };
    }
}

// シーンのファイルの形（Unity と同じ YAML）への往復
TEST_CASE("a component round-trips through YAML with m_ names and Unity's value forms")
{
    SDEngine::Scene::Scene scene;
    auto entity = scene.CreateEntity(TestGuid(1));
    REQUIRE(entity.has_value());
    entity->Add(TestLamp{.mode = TestMode::Off, .intensity = 0.1f, .count = 7, .spot_angle = 30.0f});

    const auto& ops = Ops("TestLamp");
    const auto yaml = WriteComponentYaml(Info("TestLamp"), ops.ToJson(*entity));
    REQUIRE(yaml.has_value());
    // enum は整数、float は最短の 10 進表記
    CHECK(*yaml == "m_Mode: 0\nm_Intensity: 0.1\nm_Count: 7\nm_SpotAngle: 30\n");

    ops.Remove(*entity);
    const auto read = ReadComponentYaml(Info("TestLamp"), *yaml);
    REQUIRE(read.has_value());
    REQUIRE(ops.AddFromJson(*entity, *read).has_value());
    CHECK(entity->Get<TestLamp>().mode == TestMode::Off);
    CHECK(entity->Get<TestLamp>().intensity == 0.1f);
    CHECK(entity->Get<TestLamp>().count == 7);
    CHECK(entity->Get<TestLamp>().spot_angle == 30.0f);
}

// グループは .mixer（YAML のアセット）の中にあるので、Unity と同じ type: 2 で書く
TEST_CASE("the output of an audio source is written as a yaml asset and only when it is set")
{
    SDEngine::Scene::Scene scene;
    auto entity = scene.CreateEntity(TestGuid(1));
    REQUIRE(entity.has_value());
    entity->Add(SDEngine::Scene::AudioSource{});
    const auto& ops = Ops("AudioSource");

    const auto without = WriteComponentYaml(Info("AudioSource"), ops.ToJson(*entity));
    REQUIRE(without.has_value());
    CHECK(!without->contains("m_Output"));

    entity->Get<SDEngine::Scene::AudioSource>().output = {TestGuid(3), 24300002};
    const auto with = WriteComponentYaml(Info("AudioSource"), ops.ToJson(*entity));
    REQUIRE(with.has_value());
    CHECK(with->contains("m_Output: {fileID: 24300002, guid: " + TestGuid(3).ToString() + ", type: 2}\n"));

    ops.Remove(*entity);
    const auto read = ReadComponentYaml(Info("AudioSource"), *with);
    REQUIRE(read.has_value());
    REQUIRE(ops.AddFromJson(*entity, *read).has_value());
    CHECK(entity->Read<SDEngine::Scene::AudioSource>().output == SDEngine::AssetRef{TestGuid(3), 24300002});
}

// あとから足した項目で、今あるシーンの保存を変えない
TEST_CASE("a field marked omit_default is written only when it differs from the default")
{
    SDEngine::Scene::Scene scene;
    auto entity = scene.CreateEntity(TestGuid(1));
    REQUIRE(entity.has_value());
    entity->Add(SDEngine::Scene::Animator{});
    const auto& ops = Ops("Animator");

    const auto without = WriteComponentYaml(Info("Animator"), ops.ToJson(*entity));
    REQUIRE(without.has_value());
    CHECK(*without == "m_Enabled: 1\nm_Clips: []\nm_CurrentClip: 0\nm_Speed: 1\nm_Loop: 1\n");
    const auto read_without = ReadComponentYaml(Info("Animator"), *without);
    REQUIRE(read_without.has_value());

    entity->Get<SDEngine::Scene::Animator>().controller = {TestGuid(3), 9100000};
    const auto with = WriteComponentYaml(Info("Animator"), ops.ToJson(*entity));
    REQUIRE(with.has_value());
    CHECK(with->starts_with("m_Enabled: 1\nm_Controller: {fileID: 9100000, guid: "));
    CHECK(with->contains(", type: 2}\nm_Clips: []\n"));

    ops.Remove(*entity);
    const auto read = ReadComponentYaml(Info("Animator"), *with);
    REQUIRE(read.has_value());
    REQUIRE(ops.AddFromJson(*entity, *read).has_value());
    CHECK(entity->Get<SDEngine::Scene::Animator>().controller == SDEngine::AssetRef{TestGuid(3), 9100000});
}

TEST_CASE("bool, vectors, color, string and references use Unity's YAML forms and round-trip")
{
    SDEngine::Scene::Scene scene;
    auto entity = scene.CreateEntity(TestGuid(1));
    REQUIRE(entity.has_value());
    const TestPose original{
        .enabled = false,
        .position = {1.5f, -2.0f, 0.1f},
        .rotation = {0.0f, 0.5f, 0.0f, 0.75f},
        .tint = {0.2f, 0.4f, 0.6f, 0.8f},
        .label = "a \"quoted\"\nname: with \\ and 日本語",
        .target = {TestGuid(5)},
        .texture = {TestGuid(2), -1234},
        .material = {TestGuid(3), 2100000},
    };
    entity->Add(original);

    const auto& ops = Ops("TestPose");
    const YamlEntityIds ids = TestEntityIds();
    const auto yaml = WriteComponentYaml(Info("TestPose"), ops.ToJson(*entity), ids);
    REQUIRE(yaml.has_value());
    CHECK(yaml->contains("m_Enabled: 0\n"));
    CHECK(yaml->contains("m_Position: {x: 1.5, y: -2, z: 0.1}\n"));
    CHECK(yaml->contains("m_Rotation: {x: 0, y: 0.5, z: 0, w: 0.75}\n"));
    CHECK(yaml->contains("m_Tint: {r: 0.2, g: 0.4, b: 0.6, a: 0.8}\n"));
    CHECK(yaml->contains("m_Target: {fileID: 4242}\n"));
    // type は、本体が YAML のアセット（Material）が 2、インポートしたアセット（Texture）が 3
    CHECK(yaml->contains("m_Texture: {fileID: -1234, guid: " + TestGuid(2).ToString() + ", type: 3}\n"));
    CHECK(yaml->contains("m_Material: {fileID: 2100000, guid: " + TestGuid(3).ToString() + ", type: 2}\n"));

    ops.Remove(*entity);
    const auto read = ReadComponentYaml(Info("TestPose"), *yaml, ids);
    REQUIRE(read.has_value());
    REQUIRE(ops.AddFromJson(*entity, *read).has_value());
    const TestPose& back = entity->Get<TestPose>();
    CHECK(back.enabled == original.enabled);
    CHECK(back.position == original.position);
    CHECK(back.rotation == original.rotation);
    CHECK(back.tint == original.tint);
    CHECK(back.label == original.label);
    CHECK(back.target == original.target);
    CHECK(back.texture == original.texture);
    CHECK(back.material == original.material);
}

// float の最大値は、JSON では 9 桁に丸めた値（FLT_MAX より少し大きい double）になる。それでも YAML に書ける。
TEST_CASE("the largest float written as JSON can be written to YAML and read back")
{
    SDEngine::Scene::Scene scene;
    auto entity = scene.CreateEntity(TestGuid(1));
    REQUIRE(entity.has_value());
    const auto& ops = Ops("TestLamp");
    for (const float value : {std::numeric_limits<float>::max(), -std::numeric_limits<float>::max()})
    {
        entity->Add(TestLamp{.intensity = value});
        const auto yaml = WriteComponentYaml(Info("TestLamp"), ops.ToJson(*entity));
        REQUIRE(yaml.has_value());
        ops.Remove(*entity);
        const auto read = ReadComponentYaml(Info("TestLamp"), *yaml);
        REQUIRE(read.has_value());
        REQUIRE(ops.AddFromJson(*entity, *read).has_value());
        CHECK(entity->Get<TestLamp>().intensity == value);
        ops.Remove(*entity);
    }
}

TEST_CASE("empty references are written as fileID 0 and read back as empty")
{
    SDEngine::Scene::Scene scene;
    auto entity = scene.CreateEntity(TestGuid(1));
    REQUIRE(entity.has_value());
    entity->Add(TestPose{});

    const auto& ops = Ops("TestPose");
    // 無参照は、対応表が無くても書ける
    const auto yaml = WriteComponentYaml(Info("TestPose"), ops.ToJson(*entity));
    REQUIRE(yaml.has_value());
    CHECK(yaml->contains("m_Target: {fileID: 0}\n"));
    CHECK(yaml->contains("m_Texture: {fileID: 0}\n"));

    ops.Remove(*entity);
    const auto read = ReadComponentYaml(Info("TestPose"), *yaml);
    REQUIRE(read.has_value());
    REQUIRE(ops.AddFromJson(*entity, *read).has_value());
    CHECK(entity->Get<TestPose>().target == SDEngine::EntityRef{});
    CHECK(entity->Get<TestPose>().texture == SDEngine::AssetRef{});
}

TEST_CASE("reading YAML writes only the fields that are given and rejects broken input")
{
    const auto partial = ReadComponentYaml(Info("TestLamp"), "m_Count: 9\n");
    REQUIRE(partial.has_value());
    CHECK(*partial == nlohmann::json{{"count", 9}});

    const auto unknown = ReadComponentYaml(Info("TestLamp"), "m_NoSuchField: 1\n");
    REQUIRE_FALSE(unknown.has_value());
    CHECK(unknown.error() == FieldError::UnknownField);

    // 値の型の誤り、列挙子に無い値、bool に 0 と 1 以外
    CHECK(ReadComponentYaml(Info("TestLamp"), "m_Intensity: abc\n").error() == FieldError::BadValue);
    CHECK(ReadComponentYaml(Info("TestLamp"), "m_Mode: 9\n").error() == FieldError::BadValue);
    CHECK(ReadComponentYaml(Info("TestPose"), "m_Enabled: 2\n").error() == FieldError::BadValue);
    CHECK(ReadComponentYaml(Info("TestPose"), "m_Position: {x: 1, y: 2}\n").error() == FieldError::BadValue);

    // YAML の文法の誤りは、例外ではなく BadValue で返る
    const auto broken = ReadComponentYaml(Info("TestLamp"), "m_Count: [1, 2\nm_Mode: {\n");
    REQUIRE_FALSE(broken.has_value());
    CHECK(broken.error() == FieldError::BadValue);
}

TEST_CASE("writing YAML rejects an entity reference without an ID table")
{
    SDEngine::Scene::Scene scene;
    auto entity = scene.CreateEntity(TestGuid(1));
    REQUIRE(entity.has_value());
    entity->Add(TestPose{.target = {TestGuid(5)}});

    const auto yaml = WriteComponentYaml(Info("TestPose"), Ops("TestPose").ToJson(*entity));
    REQUIRE_FALSE(yaml.has_value());
    CHECK(yaml.error() == FieldError::BadValue);
}
