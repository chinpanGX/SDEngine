#include <cstdint>
#include <filesystem>
#include <ranges>
#include <set>
#include <string>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Asset/BuiltinAssets.h"
#include "Core/ResourceDirectory.h"
#include "Core/Reflection/SchemaWriter.h"

namespace
{
    using SDEngine::Asset::AssetGuid;
    using SDEngine::Asset::BuiltinAssetKind;
    using SDEngine::Asset::BuiltinAssets;
}

TEST_CASE("the builtin GUID is written in the 32-digit lower-case form of the conventions")
{
    const std::string text = BuiltinAssets::GetGuid().ToString();
    CHECK(text.size() == 32);
    CHECK(AssetGuid::Parse(text).has_value());
    CHECK(BuiltinAssets::GetGuid() != AssetGuid());
}

TEST_CASE("every builtin asset is found by its GUID and fileID, and nothing else is")
{
    std::set<int64_t> file_ids;
    for (const auto& asset : BuiltinAssets::GetAssets())
    {
        CHECK(file_ids.insert(asset.file_id).second);
        const auto found = BuiltinAssets::Find(BuiltinAssets::GetGuid(), asset.file_id);
        REQUIRE(found.has_value());
        CHECK(found->name == asset.name);
        CHECK(found->kind == asset.kind);
    }
    CHECK_FALSE(BuiltinAssets::Find(BuiltinAssets::GetGuid(), 1).has_value());
    CHECK_FALSE(BuiltinAssets::Find(AssetGuid(), BuiltinAssets::GetAssets()[0].file_id).has_value());
}

TEST_CASE("the builtin model has the 3 primitive meshes and the default material in the table order")
{
    const auto model = BuiltinAssets::CreateModelData();
    REQUIRE(model.meshes.size() == 3);
    CHECK(model.meshes[0].name == "Cube");
    CHECK(model.meshes[1].name == "Sphere");
    CHECK(model.meshes[2].name == "Plane");
    REQUIRE(model.materials.size() == 1);
    CHECK(model.materials[0].base_color_factor == SDEngine::Float4{1, 1, 1, 1});

    uint32_t mesh_count = 0;
    uint32_t material_count = 0;
    for (const auto& asset : BuiltinAssets::GetAssets())
    {
        if (asset.kind == BuiltinAssetKind::Mesh)
        {
            CHECK(model.meshes[mesh_count++].name == asset.name);
        }
        else if (asset.kind == BuiltinAssetKind::Material)
        {
            ++material_count;
        }
    }
    CHECK(mesh_count == 3);
    CHECK(material_count == 1);
}

TEST_CASE("the builtin Lit shader is in the table but is not a part of the builtin model")
{
    CHECK(BuiltinAssets::IsLitShader(BuiltinAssets::GetGuid(), 4800000));
    CHECK_FALSE(BuiltinAssets::IsLitShader(BuiltinAssets::GetGuid(), 10303));
    CHECK_FALSE(BuiltinAssets::IsLitShader(AssetGuid(), 4800000));
}

TEST_CASE("the builtin default font is in the table with the Font kind")
{
    const SDEngine::AssetRef reference = BuiltinAssets::GetDefaultFont();
    CHECK(AssetGuid(reference.guid) == BuiltinAssets::GetGuid());
    CHECK(reference.file_id == 10102);

    const auto asset = BuiltinAssets::Find(BuiltinAssets::GetGuid(), 10102);
    REQUIRE(asset.has_value());
    CHECK(asset->name == "DefaultFont");
    CHECK(asset->kind == BuiltinAssetKind::Font);
}

TEST_CASE("schema.json carries the builtinAssets section with the GUID and every asset")
{
    const auto section = BuiltinAssets::ToSchemaJson();
    CHECK(section["guid"].get<std::string>() == BuiltinAssets::GetGuid().ToString());
    REQUIRE(section["assets"].size() == BuiltinAssets::GetAssets().size());
    for (const auto& [index, asset] : std::views::enumerate(BuiltinAssets::GetAssets()))
    {
        const auto& entry = section["assets"][static_cast<size_t>(index)];
        CHECK(entry["name"].get<std::string>() == asset.name);
        const char* kind = asset.kind == BuiltinAssetKind::Mesh       ? "Mesh"
                           : asset.kind == BuiltinAssetKind::Material ? "Material"
                           : asset.kind == BuiltinAssetKind::Font     ? "Font"
                           : asset.kind == BuiltinAssetKind::Texture  ? "Texture"
                                                                      : "Shader";
        CHECK(entry["kind"].get<std::string>() == kind);
        CHECK(entry["fileID"].get<int64_t>() == asset.file_id);
    }

    const auto with_section = nlohmann::json::parse(SDEngine::WriteSchemaJson(section));
    CHECK(with_section["builtinAssets"] == section);
    CHECK_FALSE(nlohmann::json::parse(SDEngine::WriteSchemaJson()).contains("builtinAssets"));
    // ハッシュは節も含む（節が変わったら、エディタの握手が合わなくなる）。
    CHECK(with_section["schemaHash"] != nlohmann::json::parse(SDEngine::WriteSchemaJson())["schemaHash"]);
}

TEST_CASE("builtin assets: texture path")
{
    const auto path = BuiltinAssets::GetTexturePath(BuiltinAssets::GetGuid(), 10905);
    REQUIRE(path.has_value());
    CHECK(*path == SDEngine::GetResourceDirectory() / "UI" / "RoundedRect.png");
    CHECK(std::filesystem::is_regular_file(*path));
    // Cube のメッシュの fileID は、画像ではない。
    CHECK_FALSE(BuiltinAssets::GetTexturePath(BuiltinAssets::GetGuid(), 10202).has_value());
    CHECK_FALSE(BuiltinAssets::GetTexturePath(AssetGuid(), 10905).has_value());
}
