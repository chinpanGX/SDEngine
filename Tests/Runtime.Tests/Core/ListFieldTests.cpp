#include <string>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Asset/ComponentYaml.h"
#include "Common/TestGuid.h"
#include "Core/Reflection/SchemaWriter.h"
#include "Core/Reflection/TypeRegistry.h"
#include "Scene/Camera.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/Entity.h"
#include "Scene/MeshFilter.h"
#include "Scene/MeshRenderer.h"
#include "Scene/Scene.h"

using SDEngine::FieldError;
using SDEngine::Asset::ReadComponentYaml;
using SDEngine::Asset::WriteComponentYaml;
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
}

// 並びのフィールドの最小の形（FR-INS-05。D-PH-17）
TEST_CASE("MeshRenderer materials is a list of Material references in the schema")
{
    const auto info = SDEngine::TypeRegistry::Get().FindComponent("MeshRenderer");
    REQUIRE(info.has_value());
    const auto field = info->get().FindField("materials");
    REQUIRE(field.has_value());
    const nlohmann::json schema = SDEngine::FieldInfoToSchemaJson(field->get());
    CHECK(schema["ftype"] == "list");
    CHECK(schema["element"]["ftype"] == "ref");
    CHECK(schema["element"]["ref"]["assetType"] == "Material");
    CHECK(schema["default"] == nlohmann::json::array());
}

TEST_CASE("MeshFilter mesh is a Mesh reference, and Camera volumeMask is a layerMask that selects every layer")
{
    const auto mesh = Info("MeshFilter").FindField("mesh");
    REQUIRE(mesh.has_value());
    const nlohmann::json mesh_schema = SDEngine::FieldInfoToSchemaJson(mesh->get());
    CHECK(mesh_schema["ftype"] == "ref");
    CHECK(mesh_schema["ref"]["assetType"] == "Mesh");
    CHECK(mesh_schema["default"].is_null());

    const auto mask = Info("Camera").FindField("volumeMask");
    REQUIRE(mask.has_value());
    const nlohmann::json mask_schema = SDEngine::FieldInfoToSchemaJson(mask->get());
    CHECK(mask_schema["ftype"] == "layerMask");
    CHECK(mask_schema["default"] == 4294967295u);

    const auto near_plane = Info("Camera").FindField("nearClipPlane");
    REQUIRE(near_plane.has_value());
    CHECK(SDEngine::FieldInfoToSchemaJson(near_plane->get())["meta"]["header"] == "Clipping Planes");
}

TEST_CASE("a list of references round-trips through JSON and YAML in Unity's block sequence form")
{
    SDEngine::Scene::Scene scene;
    auto entity = scene.CreateEntity(TestGuid(1));
    REQUIRE(entity.has_value());
    entity->Add(SDEngine::Scene::MeshRenderer{
        .enabled = true,
        .materials = {{TestGuid(2), 2100000}, {TestGuid(3), 2100000}},
    });

    const auto& ops = Ops("MeshRenderer");
    const nlohmann::json json = ops.ToJson(*entity);
    REQUIRE(json["materials"].is_array());
    CHECK(json["materials"].size() == 2);

    const auto yaml = WriteComponentYaml(Info("MeshRenderer"), json);
    REQUIRE(yaml.has_value());
    // 並びは、Unity と同じく鍵と同じ位置に "- " を置く。type は、Material が 2（本体が YAML のアセット）。
    CHECK(*yaml == "m_Enabled: 1\nm_Materials:\n- {fileID: 2100000, guid: " + TestGuid(2).ToString() +
                       ", type: 2}\n- {fileID: 2100000, guid: " + TestGuid(3).ToString() + ", type: 2}\n");

    ops.Remove(*entity);
    const auto read = ReadComponentYaml(Info("MeshRenderer"), *yaml);
    REQUIRE(read.has_value());
    REQUIRE(ops.AddFromJson(*entity, *read).has_value());
    const auto& back = entity->Get<SDEngine::Scene::MeshRenderer>();
    REQUIRE(back.materials.size() == 2);
    CHECK(back.materials[0] == SDEngine::AssetRef{TestGuid(2), 2100000});
    CHECK(back.materials[1] == SDEngine::AssetRef{TestGuid(3), 2100000});
}

TEST_CASE("an empty list is written as [] and read back, and an unset reference is {fileID: 0}")
{
    SDEngine::Scene::Scene scene;
    auto entity = scene.CreateEntity(TestGuid(1));
    REQUIRE(entity.has_value());
    entity->Add(SDEngine::Scene::MeshRenderer{});
    entity->Add(SDEngine::Scene::MeshFilter{});

    const auto renderer_yaml = WriteComponentYaml(Info("MeshRenderer"), Ops("MeshRenderer").ToJson(*entity));
    REQUIRE(renderer_yaml.has_value());
    CHECK(*renderer_yaml == "m_Enabled: 1\nm_Materials: []\n");
    const auto read = ReadComponentYaml(Info("MeshRenderer"), *renderer_yaml);
    REQUIRE(read.has_value());
    CHECK((*read)["materials"] == nlohmann::json::array());

    const auto filter_yaml = WriteComponentYaml(Info("MeshFilter"), Ops("MeshFilter").ToJson(*entity));
    REQUIRE(filter_yaml.has_value());
    CHECK(*filter_yaml == "m_Mesh: {fileID: 0}\n");
}

TEST_CASE("a list that is not a sequence, or has a broken element, is refused")
{
    CHECK(ReadComponentYaml(Info("MeshRenderer"), "m_Materials: 5\n").error() == FieldError::BadValue);
    CHECK(ReadComponentYaml(Info("MeshRenderer"), "m_Materials:\n- 5\n").error() == FieldError::BadValue);
    CHECK(WriteComponentYaml(Info("MeshRenderer"), nlohmann::json{{"materials", 5}}).error() == FieldError::BadValue);
    CHECK(WriteComponentYaml(Info("MeshRenderer"), nlohmann::json{{"materials", {5}}}).error() == FieldError::BadValue);
}

TEST_CASE("a layerMask is written as an unsigned integer and read back")
{
    SDEngine::Scene::Scene scene;
    auto entity = scene.CreateEntity(TestGuid(1));
    REQUIRE(entity.has_value());
    entity->Add(SDEngine::Scene::Camera{});

    const auto& ops = Ops("Camera");
    const auto yaml = WriteComponentYaml(Info("Camera"), ops.ToJson(*entity));
    REQUIRE(yaml.has_value());
    CHECK(yaml->contains("m_VolumeMask: 4294967295\n"));

    const auto read = ReadComponentYaml(Info("Camera"), "m_VolumeMask: 5\n");
    REQUIRE(read.has_value());
    REQUIRE(ops.SetFromJson(*entity, *read).has_value());
    CHECK(entity->Get<SDEngine::Scene::Camera>().volume_mask.bits == 5u);

    CHECK(ReadComponentYaml(Info("Camera"), "m_VolumeMask: -1\n").error() == FieldError::BadValue);
    CHECK(ReadComponentYaml(Info("Camera"), "m_VolumeMask: 4294967296\n").error() == FieldError::BadValue);
}
