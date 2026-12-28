#include <cstdint>
#include <filesystem>
#include <ranges>
#include <set>
#include <string>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Asset/BuiltinAssets.h"
#include "Asset/TextureImporter.h"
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
        const char* kind = asset.kind == BuiltinAssetKind::Mesh               ? "Mesh"
                           : asset.kind == BuiltinAssetKind::Material         ? "Material"
                           : asset.kind == BuiltinAssetKind::Font             ? "Font"
                           : asset.kind == BuiltinAssetKind::Texture          ? "Texture"
                           : asset.kind == BuiltinAssetKind::ParticleMaterial ? "ParticleMaterial"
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

TEST_CASE("BuiltinAssets: particle material and texture")
{
    using SDEngine::Asset::ParticleBlendMode;
    const auto material = BuiltinAssets::Find(BuiltinAssets::GetGuid(), 10308);
    REQUIRE(material.has_value());
    CHECK(material->name == "DefaultParticleMaterial");
    CHECK(material->kind == BuiltinAssetKind::ParticleMaterial);
    CHECK(BuiltinAssets::GetDefaultParticleMaterial() ==
          SDEngine::AssetRef{.guid = BuiltinAssets::GetGuid().GetGuid(), .file_id = 10308});
    const auto texture = BuiltinAssets::Find(BuiltinAssets::GetGuid(), 10300);
    REQUIRE(texture.has_value());
    CHECK(texture->name == "DefaultParticle");
    CHECK(texture->kind == BuiltinAssetKind::Texture);

    const auto desc = BuiltinAssets::CreateParticleMaterial();
    CHECK(desc.blend_mode == ParticleBlendMode::Alpha);
    CHECK(desc.base_color == SDEngine::Float4{1.0f, 1.0f, 1.0f, 1.0f});
    CHECK(desc.emission_color == SDEngine::Float4{0.0f, 0.0f, 0.0f, 1.0f});
    CHECK(desc.base_map == SDEngine::AssetRef{.guid = BuiltinAssets::GetGuid().GetGuid(), .file_id = 10300});

    // URP のパッケージのシェーダの GUID は、内蔵の Lit ではない。
    CHECK_FALSE(BuiltinAssets::IsLitShader(*AssetGuid::Parse("0406db5a14f94604a8c57ccfbc9f3b46"), 4800000));
    // 粒の材質は、内蔵のモデルの材質に入らない。
    CHECK(BuiltinAssets::CreateModelData().materials.size() == 1);

    const auto path = BuiltinAssets::GetTexturePath(BuiltinAssets::GetGuid(), 10300);
    REQUIRE(path.has_value());
    CHECK(*path == SDEngine::GetResourceDirectory() / "Particles" / "DefaultParticle.png");
    CHECK(*BuiltinAssets::GetTexturePath(BuiltinAssets::GetGuid(), 10905) ==
          SDEngine::GetResourceDirectory() / "UI" / "RoundedRect.png");
    CHECK_FALSE(BuiltinAssets::GetTexturePath(BuiltinAssets::GetGuid(), 10308).has_value());

    const auto image = SDEngine::Asset::ImportTexture(path->string(), SDEngine::Asset::ColorSpace::Srgb);
    REQUIRE(image.has_value());
    REQUIRE(image->width == 128);
    REQUIRE(image->height == 128);
    const std::vector<uint8_t>& pixels = image->mips[0].pixels;
    REQUIRE(pixels.size() == 128u * 128u * 4u);
    const auto alpha = [&](uint32_t x, uint32_t y) { return pixels[(y * 128u + x) * 4u + 3u]; };
    for (uint32_t y = 0; y < 128; ++y)
    {
        for (uint32_t x = 0; x < 128; ++x)
        {
            const size_t offset = (y * 128u + x) * 4u;
            const bool same = pixels[offset] == pixels[offset + 3] && pixels[offset + 1] == pixels[offset + 3] &&
                              pixels[offset + 2] == pixels[offset + 3];
            if (!same)
            {
                FAIL_CHECK("RGB がアルファと違う: " << x << ", " << y);
                return;
            }
            if ((x == 0 || y == 0 || x == 127 || y == 127) && alpha(x, y) != 0)
            {
                FAIL_CHECK("辺の画素が透明でない: " << x << ", " << y);
                return;
            }
        }
    }
    CHECK(alpha(63, 63) == 254);
    CHECK(alpha(64, 63) == 254);
    CHECK(alpha(63, 64) == 254);
    CHECK(alpha(64, 64) == 254);
    CHECK(alpha(95, 63) == 83);
    CHECK(alpha(63, 95) == 83);
    CHECK(alpha(32, 63) == 83);
    CHECK(alpha(95, 95) == 25);
}
