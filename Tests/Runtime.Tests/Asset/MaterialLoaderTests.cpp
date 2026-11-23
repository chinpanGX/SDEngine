#include <string>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Asset/AssetGuid.h"
#include "Asset/BuiltinAssets.h"
#include "Asset/LitMaterialDesc.h"
#include "Asset/MaterialLoader.h"
#include "Common/TestData.h"
#include "Core/Math.h"

namespace
{
    using SDEngine::Tests::TestDataPath;

    constexpr const char* UNKNOWN_GUID = "00000000000000000000000000000abc";

    struct MatYamlOptions
    {
        std::string shader_guid = "5d3e0000000000000000000000000001";
        std::string shader_file_id = "4800000";
        std::string header = "--- !u!21 &2100000";
    };

    std::string MakeMatYaml(const MatYamlOptions& options)
    {
        return "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n" + options.header +
               "\nMaterial:\n  serializedVersion: 8\n  m_Name: test\n  m_Shader: {fileID: " + options.shader_file_id +
               ", guid: " + options.shader_guid + ", type: 0}\n  m_SavedProperties:\n    serializedVersion: 3\n";
    }
}

TEST_CASE("LoadMaterial reads the URP Lit properties of a .mat file")
{
    const auto desc = SDEngine::Asset::LoadMaterialFile(TestDataPath("Material/known_lit.mat"));
    REQUIRE(desc.has_value());
    CHECK(desc->base_color == SDEngine::Float4{0.8f, 0.4f, 0.2f, 1.0f});
    CHECK(desc->metallic == doctest::Approx(1.0f));
    CHECK(desc->smoothness == doctest::Approx(0.25f));
    CHECK(desc->bump_scale == doctest::Approx(0.75f));
    CHECK(desc->occlusion_strength == doctest::Approx(0.5f));
    CHECK(desc->emission_color == SDEngine::Float4{0.1f, 0.2f, 0.3f, 1.0f});
    CHECK(desc->surface_type == SDEngine::Asset::SurfaceType::Opaque);
    CHECK(desc->alpha_clip);
    CHECK(desc->alpha_cutoff == doctest::Approx(0.4f));
    CHECK(desc->double_sided);
    CHECK(desc->base_map.guid == *SDEngine::Guid::Parse("7f1a0000000000000000000000000001"));
    CHECK(desc->base_map.file_id == 2800000);
    // fileID だけで guid の無い参照は、無参照。
    CHECK(desc->bump_map == SDEngine::AssetRef{});
    CHECK(desc->occlusion_map == SDEngine::AssetRef{});
}

TEST_CASE("LoadMaterial gives the URP Lit defaults to the properties a .mat file does not have")
{
    const auto desc = SDEngine::Asset::LoadMaterial(MakeMatYaml({}));
    REQUIRE(desc.has_value());
    CHECK(desc->base_color == SDEngine::Float4{1.0f, 1.0f, 1.0f, 1.0f});
    CHECK(desc->metallic == doctest::Approx(0.0f));
    CHECK(desc->smoothness == doctest::Approx(0.5f));
    CHECK(desc->surface_type == SDEngine::Asset::SurfaceType::Opaque);
    CHECK_FALSE(desc->double_sided);
}

TEST_CASE("LoadMaterial fails when m_Shader is not the built-in Lit")
{
    CHECK_FALSE(SDEngine::Asset::LoadMaterial(MakeMatYaml({.shader_guid = UNKNOWN_GUID})).has_value());
    CHECK_FALSE(SDEngine::Asset::LoadMaterial(MakeMatYaml({.shader_file_id = "10303"})).has_value());
}

TEST_CASE("LoadMaterial fails when the document is not the main Material object or the YAML is broken")
{
    CHECK_FALSE(SDEngine::Asset::LoadMaterial(MakeMatYaml({.header = "--- !u!1 &1"})).has_value());
    CHECK_FALSE(SDEngine::Asset::LoadMaterial("").has_value());
    CHECK_FALSE(SDEngine::Asset::LoadMaterial("--- !u!21 &2100000\nMaterial:\n  m_Shader: {fileID: [\n    - x: }{\n")
                    .has_value());
    CHECK_FALSE(SDEngine::Asset::LoadMaterialFile(TestDataPath("Material/missing.mat")).has_value());
}

// FR-INS-08: DocPatch の path と値を LitMaterialDesc に反映する
TEST_CASE("ApplyMaterialPatch updates floats, colors and textures by the .mat path")
{
    SDEngine::Asset::LitMaterialDesc desc;
    CHECK(SDEngine::Asset::ApplyMaterialPatch(desc, "m_SavedProperties.m_Floats._Metallic", 0.75));
    CHECK(desc.metallic == doctest::Approx(0.75f));
    CHECK(SDEngine::Asset::ApplyMaterialPatch(desc, "m_SavedProperties.m_Floats._Cull", 0));
    CHECK(desc.double_sided);
    CHECK(SDEngine::Asset::ApplyMaterialPatch(desc, "m_SavedProperties.m_Colors._BaseColor",
                                              nlohmann::json::array({0.1, 0.2, 0.3, 1.0})));
    CHECK(desc.base_color.x == doctest::Approx(0.1f));
    CHECK(desc.base_color.z == doctest::Approx(0.3f));
    CHECK(SDEngine::Asset::ApplyMaterialPatch(
        desc, "m_SavedProperties.m_TexEnvs._BaseMap",
        nlohmann::json{{"guid", "00000000000000000000000000000abc"}, {"fileID", 2800000}}));
    CHECK(SDEngine::Asset::AssetGuid(desc.base_map.guid) ==
          SDEngine::Asset::AssetGuid::Parse("00000000000000000000000000000abc").value());
}

TEST_CASE("ApplyMaterialPatch refuses unknown paths and wrongly shaped values without changing the desc")
{
    SDEngine::Asset::LitMaterialDesc desc;
    CHECK_FALSE(SDEngine::Asset::ApplyMaterialPatch(desc, "m_SavedProperties.m_Floats._Nothing", 1.0));
    CHECK_FALSE(SDEngine::Asset::ApplyMaterialPatch(desc, "m_Name", 1.0));
    CHECK_FALSE(SDEngine::Asset::ApplyMaterialPatch(desc, "m_SavedProperties.m_Floats._Metallic", "x"));
    CHECK_FALSE(SDEngine::Asset::ApplyMaterialPatch(desc, "m_SavedProperties.m_Colors._BaseColor",
                                                    nlohmann::json::array({1.0, 2.0})));
    CHECK_FALSE(SDEngine::Asset::ApplyMaterialPatch(desc, "m_SavedProperties.m_TexEnvs._BaseMap",
                                                    nlohmann::json{{"guid", "zz"}, {"fileID", 0}}));
    CHECK(desc.metallic == doctest::Approx(0.0f));
}
