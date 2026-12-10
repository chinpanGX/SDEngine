#include <string>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Asset/RenderPipelineAssetLoader.h"
#include "Common/TestData.h"
#include "RenderPipeline/RenderPipelineAsset.h"
#include "RenderPipeline/ScreenSpace/ContactShadows.h"

namespace
{
    // 項目を何も書かない .renderpipeline（既定値になる）。
    constexpr const char* DEFAULT_PIPELINE_YAML =
        "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!114 &11400000\nMonoBehaviour:\n  m_Name: x\n"
        "  m_TypeName: RenderPipelineAsset\n";
}

TEST_CASE("high quality shadow and diffuse options default to off")
{
    const SDEngine::Asset::RenderPipelineAssetDesc desc =
        SDEngine::Asset::LoadRenderPipelineAsset(DEFAULT_PIPELINE_YAML).value();
    CHECK(desc.directional_shadow_filter == SDEngine::Asset::DirectionalShadowFilter::Pcf5x5);
    CHECK(desc.diffuse_model == SDEngine::Asset::DiffuseModel::Lambert);
    const SDEngine::RenderPipeline::RenderPipelineAsset asset(desc);
    const SDEngine::RenderPipeline::ShadowSettings shadows = asset.GetShadowSettings();
    CHECK(shadows.directional_filter == SDEngine::RenderPipeline::DirectionalShadowFilter::Pcf5x5);
    CHECK(shadows.pcss_angular_diameter_degrees == 0.53f);
    CHECK(shadows.pcss_blocker_samples == 16);
    CHECK(shadows.pcss_filter_samples == 32);
    CHECK(asset.GetDiffuseModel() == SDEngine::RenderPipeline::DiffuseModel::Lambert);
    const SDEngine::RenderPipeline::ContactShadows contact_shadows;
    CHECK_FALSE(contact_shadows.enable.value);
    CHECK(contact_shadows.opacity.value == 1.0f);
    CHECK(contact_shadows.length.value == 0.15f);
    CHECK_FALSE(contact_shadows.IsActive());
}

TEST_CASE("directional pcf radius is read, patched and clamped")
{
    // 既定は 5 x 5（半径 2）。
    auto desc = SDEngine::Asset::LoadRenderPipelineAsset(DEFAULT_PIPELINE_YAML).value();
    CHECK(desc.directional_shadow_pcf_radius == 2);
    CHECK(SDEngine::RenderPipeline::RenderPipelineAsset(desc).GetShadowSettings().directional_pcf_radius == 2);

    desc = SDEngine::Asset::LoadRenderPipelineAsset(std::string(DEFAULT_PIPELINE_YAML) +
                                                    "  directionalShadowPcfRadius: 0\n")
               .value();
    CHECK(desc.directional_shadow_pcf_radius == 0);
    SDEngine::RenderPipeline::RenderPipelineAsset asset(desc);
    CHECK(asset.GetShadowSettings().directional_pcf_radius == 0);

    CHECK(asset.ApplyPatch("directionalShadowPcfRadius", nlohmann::json(4)));
    CHECK(asset.GetShadowSettings().directional_pcf_radius == 4);
    // 範囲の外の値は入れない。ファイルに書かれた範囲の外の値は、範囲の中へ寄せる。
    CHECK_FALSE(asset.ApplyPatch("directionalShadowPcfRadius", nlohmann::json(5)));
    CHECK_FALSE(asset.ApplyPatch("directionalShadowPcfRadius", nlohmann::json(-1)));
    desc.directional_shadow_pcf_radius = 99;
    CHECK(SDEngine::RenderPipeline::RenderPipelineAsset(desc).GetShadowSettings().directional_pcf_radius ==
          SDEngine::RenderPipeline::MAX_DIRECTIONAL_PCF_RADIUS);
}

TEST_CASE("pcss and burley survive a save and load round trip")
{
    // C++ 側に .renderpipeline の書き手は無い（書くのは Editor の RenderPipelineAssetSerializer で、知らない項目は
    // Extras として書き戻す）。ここでは、書いたファイルを読む側と、DocPatch で変える側を確かめる。
    const auto pcss = SDEngine::Asset::LoadRenderPipelineAssetFile(
        SDEngine::Tests::TestDataPath("RenderPipeline/Pcss.renderpipeline"));
    REQUIRE(pcss.has_value());
    CHECK(pcss->directional_shadow_filter == SDEngine::Asset::DirectionalShadowFilter::Pcss);
    CHECK(pcss->diffuse_model == SDEngine::Asset::DiffuseModel::Lambert);
    const auto burley = SDEngine::Asset::LoadRenderPipelineAssetFile(
        SDEngine::Tests::TestDataPath("RenderPipeline/Burley.renderpipeline"));
    REQUIRE(burley.has_value());
    CHECK(burley->directional_shadow_filter == SDEngine::Asset::DirectionalShadowFilter::Pcf5x5);
    CHECK(burley->diffuse_model == SDEngine::Asset::DiffuseModel::Burley);

    SDEngine::RenderPipeline::RenderPipelineAsset asset(*pcss);
    CHECK(asset.GetShadowSettings().directional_filter == SDEngine::RenderPipeline::DirectionalShadowFilter::Pcss);
    CHECK(asset.ApplyPatch("diffuseModel", nlohmann::json(1)));
    CHECK(asset.GetDiffuseModel() == SDEngine::RenderPipeline::DiffuseModel::Burley);
    CHECK(asset.ApplyPatch("directionalShadowFilter", nlohmann::json(0)));
    CHECK(asset.GetShadowSettings().directional_filter == SDEngine::RenderPipeline::DirectionalShadowFilter::Pcf5x5);
    // 範囲の外の値は入れない。
    CHECK_FALSE(asset.ApplyPatch("directionalShadowFilter", nlohmann::json(2)));
    CHECK_FALSE(asset.ApplyPatch("diffuseModel", nlohmann::json(-1)));
    CHECK(asset.GetDiffuseModel() == SDEngine::RenderPipeline::DiffuseModel::Burley);
}
