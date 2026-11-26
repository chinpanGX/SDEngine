#include <string>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Asset/MetaFile.h"
#include "Asset/Vrm/MToonMaterialDesc.h"
#include "Common/TestData.h"
#include "Common/TestFiles.h"

using namespace SDEngine::Asset;

namespace
{
    // C# の書き手（MetaFile.WithVrmMaterialOverrides）が出した .meta。Editor.Tests が同じ中身を作れることを確かめる。
    std::string LoadOverridesMeta()
    {
        return SDEngine::Tests::ReadAllBytes(SDEngine::Tests::TestDataPath("Toon/toon_overrides.vrm.meta"));
    }
}

TEST_CASE("ReadMetaFile reads vrmMaterialOverrides")
{
    const auto meta = ReadMetaFile(LoadOverridesMeta());
    REQUIRE(meta.has_value());
    REQUIRE(meta->vrm_material_overrides.size() == 1);
    const auto& item = meta->vrm_material_overrides[0];
    CHECK(item.material_index == 1);
    CHECK(item.values.at("alphaCutoff")[0] == doctest::Approx(0.25f));
    CHECK(item.values.at("shadeColorFactor")[2] == doctest::Approx(0.3f));
}

TEST_CASE("ReadMetaFile rejects a vrmMaterialOverrides item without values")
{
    const auto meta = ReadMetaFile("fileFormatVersion: 2\nguid: 0123456789abcdef0123456789abcdef\nModelImporter:\n  "
                                   "vrmMaterialOverrides:\n  - materialIndex: 0\n");
    CHECK_FALSE(meta.has_value());
}

TEST_CASE("ApplyVrmMaterialOverrides changes only the listed items")
{
    const auto meta = ReadMetaFile(LoadOverridesMeta());
    REQUIRE(meta.has_value());
    MToonMaterialDesc desc;
    ApplyVrmMaterialOverrides(desc, meta->vrm_material_overrides[0]);
    CHECK(desc.alpha_mode == AlphaMode::Blend);
    CHECK(desc.alpha_cutoff == doctest::Approx(0.25f));
    CHECK(desc.double_sided);
    CHECK(desc.shade_color_factor.y == doctest::Approx(0.2f));
    CHECK(desc.outline_width_mode == OutlineWidthMode::WorldCoordinates);
    CHECK(desc.render_queue_offset_number == -3);
    CHECK(desc.shading_toony_factor == doctest::Approx(0.9f));
    CHECK_FALSE(desc.transparent_with_z_write);
}

TEST_CASE("ApplyVrmMaterialOverrides ignores an out of range enum")
{
    MToonMaterialDesc desc;
    MetaVrmMaterialOverride item;
    item.values["alphaMode"] = {7.0f, 0, 0, 0};
    item.values["outlineWidthMode"] = {-1.0f, 0, 0, 0};
    ApplyVrmMaterialOverrides(desc, item);
    CHECK(desc.alpha_mode == AlphaMode::Opaque);
    CHECK(desc.outline_width_mode == OutlineWidthMode::None);
}

TEST_CASE("ApplyVrmMaterialPatch applies a number and a color, and rejects a bad path")
{
    std::vector<MToonMaterialDesc> materials(2);
    CHECK(ApplyVrmMaterialPatch(materials, "vrmMaterialOverrides/1/alphaCutoff", nlohmann::json(0.3)));
    CHECK(materials[1].alpha_cutoff == doctest::Approx(0.3f));
    CHECK(ApplyVrmMaterialPatch(materials, "vrmMaterialOverrides/0/shadeColorFactor",
                                nlohmann::json{{"r", 0.1}, {"g", 0.2}, {"b", 0.3}, {"a", 1.0}}));
    CHECK(materials[0].shade_color_factor.z == doctest::Approx(0.3f));
    CHECK_FALSE(ApplyVrmMaterialPatch(materials, "vrmMaterialOverrides/2/alphaCutoff", nlohmann::json(0.3)));
    CHECK_FALSE(ApplyVrmMaterialPatch(materials, "floats/_Cutoff", nlohmann::json(0.3)));
    CHECK_FALSE(ApplyVrmMaterialPatch(materials, "vrmMaterialOverrides/0/alphaCutoff", nlohmann::json("x")));
}

TEST_CASE("ReadMetaFile reads a vrmMaterialOverrides texture reference")
{
    const auto meta =
        ReadMetaFile("fileFormatVersion: 2\nguid: 0123456789abcdef0123456789abcdef\nModelImporter:\n"
                     "  vrmMaterialOverrides:\n  - materialIndex: 2\n    values:\n      alphaCutoff: 0.5\n"
                     "      baseColorTexture: {fileID: 0, guid: fedcba9876543210fedcba9876543210, type: 3}\n");
    REQUIRE(meta.has_value());
    REQUIRE(meta->vrm_material_overrides.size() == 1);
    const auto& item = meta->vrm_material_overrides[0];
    CHECK(item.texture_guids.at("baseColorTexture") == "fedcba9876543210fedcba9876543210");
    CHECK(item.values.contains("alphaCutoff"));
    CHECK_FALSE(item.values.contains("baseColorTexture"));
}

TEST_CASE("ReadMetaFile rejects a texture reference without guid")
{
    const auto meta = ReadMetaFile("fileFormatVersion: 2\nguid: 0123456789abcdef0123456789abcdef\nModelImporter:\n"
                                   "  vrmMaterialOverrides:\n  - materialIndex: 0\n    values:\n"
                                   "      baseColorTexture: {fileID: 0, type: 3}\n");
    CHECK_FALSE(meta.has_value());
}

TEST_CASE("FindMToonTextureSlot and ReadVrmTextureGuid")
{
    MToonMaterialDesc desc;
    REQUIRE(FindMToonTextureSlot(desc, "shadeMultiplyTexture") == &desc.shade_multiply_texture);
    REQUIRE(FindMToonTextureSlot(desc, "baseColorTexture") == &desc.base_color_texture);
    CHECK(FindMToonTextureSlot(desc, "alphaCutoff") == nullptr);

    const nlohmann::json reference{{"fileID", 0}, {"guid", "fedcba9876543210fedcba9876543210"}, {"type", 3}};
    CHECK(ReadVrmTextureGuid(reference) == "fedcba9876543210fedcba9876543210");
    CHECK_FALSE(ReadVrmTextureGuid(nlohmann::json(0.3)).has_value());
    CHECK_FALSE(ReadVrmTextureGuid(nlohmann::json{{"r", 1}}).has_value());
}
