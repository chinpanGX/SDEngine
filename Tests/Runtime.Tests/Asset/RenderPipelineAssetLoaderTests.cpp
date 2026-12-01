#include <filesystem>
#include <fstream>
#include <string>

#include <doctest/doctest.h>

#include "Asset/RenderPipelineAssetLoader.h"
#include "Common/TemporaryDirectory.h"
#include "Common/TestData.h"

namespace
{
    using SDEngine::Tests::TestDataPath;

    constexpr const char* KNOWN_PROFILE_GUID = "6a0000000000000000000000000000f2";
}

TEST_CASE("render pipeline asset defaults match the specified defaults")
{
    const SDEngine::Asset::RenderPipelineAssetDesc desc;
    CHECK(desc.shadow_max_distance == 150.0f);
    CHECK(desc.shadow_cascade_count == 4);
    CHECK(desc.shadow_resolution == 2048);
    CHECK(desc.render_scale == 1.0f);
    CHECK(desc.lut_size == 32);
    CHECK_FALSE(desc.toon_receive_ssao);
    CHECK_FALSE(desc.toon_receive_ssr);
}

TEST_CASE("LoadRenderPipelineAsset reads the values written in the file")
{
    const auto desc = SDEngine::Asset::LoadRenderPipelineAssetFile(TestDataPath("RenderPipeline/known.renderpipeline"));
    REQUIRE(desc.has_value());
    CHECK(desc->shadow_max_distance == 80.0f);
    CHECK(desc->shadow_cascade_count == 2);
    CHECK(desc->shadow_resolution == 1024);
    CHECK(desc->render_scale == 0.75f);
    CHECK_FALSE(desc->depth_priming);
    CHECK_FALSE(desc->hdr);
    CHECK(desc->grading_mode == SDEngine::Asset::GradingMode::LowDynamicRange);
    CHECK(desc->lut_size == 16);
    CHECK(desc->toon_receive_ssao);
    CHECK_FALSE(desc->toon_receive_ssr);
    CHECK(desc->default_volume_profile.guid.ToString() == KNOWN_PROFILE_GUID);
    CHECK(desc->default_volume_profile.file_id == 11400000);
    REQUIRE(desc->renderer_features.size() == 2);
    CHECK(desc->renderer_features[0].name == "ToonFeature");
    CHECK(desc->renderer_features[0].enabled);
    CHECK(desc->renderer_features[1].name == "SurfaceCacheGiFeature");
    CHECK_FALSE(desc->renderer_features[1].enabled);
}

// D-EDT-41: enabled の無い要素と、名前だけの古い形の要素は、有効として読む。
TEST_CASE("LoadRenderPipelineAsset reads renderer features without enabled as enabled")
{
    const auto desc = SDEngine::Asset::LoadRenderPipelineAsset(
        "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!114 &11400000\nMonoBehaviour:\n  m_Name: x\n"
        "  m_RendererFeatures:\n  - name: Toon (MToon)\n  - Surface Cache GI\n");
    REQUIRE(desc.has_value());
    REQUIRE(desc->renderer_features.size() == 2);
    CHECK(desc->renderer_features[0].name == "Toon (MToon)");
    CHECK(desc->renderer_features[0].enabled);
    CHECK(desc->renderer_features[1].name == "Surface Cache GI");
    CHECK(desc->renderer_features[1].enabled);
}

TEST_CASE("LoadRenderPipelineAsset uses defaults for missing items")
{
    const auto desc = SDEngine::Asset::LoadRenderPipelineAsset(
        "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!114 &11400000\nMonoBehaviour:\n  m_Name: x\n");
    REQUIRE(desc.has_value());
    CHECK(desc->shadow_max_distance == 150.0f);
    CHECK(desc->shadow_cascade_count == 4);
    CHECK(desc->renderer_features.empty());
}

TEST_CASE("LoadRenderPipelineAsset rejects a wrong header or top key")
{
    CHECK_FALSE(
        SDEngine::Asset::LoadRenderPipelineAsset("--- !u!21 &2100000\nMonoBehaviour:\n  m_Name: x\n").has_value());
    CHECK_FALSE(SDEngine::Asset::LoadRenderPipelineAsset("--- !u!114 &11400000\nMaterial:\n  m_Name: x\n").has_value());
    CHECK_FALSE(SDEngine::Asset::LoadRenderPipelineAsset("").has_value());
}

TEST_CASE("SelectRenderPipelineAssetFile picks the first by case-insensitive ordinal order")
{
    namespace fs = std::filesystem;
    const SDEngine::Tests::TemporaryDirectory temporary;
    const fs::path directory = temporary.GetPath() / "settings";
    CHECK_FALSE(SDEngine::Asset::SelectRenderPipelineAssetFile(directory).has_value());
    fs::create_directories(directory);
    CHECK_FALSE(SDEngine::Asset::SelectRenderPipelineAssetFile(directory).has_value());
    for (const char* name : {"b.renderpipeline", "Zed.renderpipeline", "A.renderpipeline", "a.txt"})
    {
        std::ofstream(directory / name) << "x";
    }
    const auto selected = SDEngine::Asset::SelectRenderPipelineAssetFile(directory);
    REQUIRE(selected.has_value());
    CHECK(selected->filename().string() == "A.renderpipeline");
}
