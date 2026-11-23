#include <doctest/doctest.h>

#include "RenderPipeline/RenderPipelineAsset.h"

using namespace SDEngine;

TEST_CASE("RenderPipelineAsset passes the shadow values to ShadowSettings")
{
    Asset::RenderPipelineAssetDesc desc;
    desc.shadow_max_distance = 80.0f;
    desc.shadow_cascade_count = 2;
    desc.shadow_resolution = 1024;
    const RenderPipeline::RenderPipelineAsset asset(desc);
    const RenderPipeline::ShadowSettings settings = asset.GetShadowSettings();
    CHECK(settings.max_distance == 80.0f);
    CHECK(settings.cascade_count == 2);
    CHECK(settings.resolution == 1024);
}

TEST_CASE("RenderPipelineAsset clamps out of range shadow values")
{
    Asset::RenderPipelineAssetDesc desc;
    desc.shadow_cascade_count = 9;
    desc.shadow_resolution = 0;
    desc.shadow_max_distance = -5.0f;
    const RenderPipeline::RenderPipelineAsset asset(desc);
    const RenderPipeline::ShadowSettings settings = asset.GetShadowSettings();
    CHECK(settings.cascade_count == RenderPipeline::MAX_SHADOW_CASCADES);
    CHECK(settings.resolution >= 1);
    CHECK(settings.max_distance > 0.0f);
}

TEST_CASE("RenderPipelineAsset default matches ShadowSettings default and SetDesc replaces the values")
{
    RenderPipeline::RenderPipelineAsset asset;
    CHECK(asset.GetShadowSettings().cascade_count == 4);
    CHECK(asset.GetShadowSettings().resolution == 2048);
    Asset::RenderPipelineAssetDesc desc;
    desc.shadow_cascade_count = 3;
    asset.SetDesc(desc);
    CHECK(asset.GetShadowSettings().cascade_count == 3);
}
