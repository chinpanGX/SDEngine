#include <doctest/doctest.h>

#include <nlohmann/json.hpp>

#include "Core/Guid.h"
#include "RenderPipeline/RenderPipelineAsset.h"
#include "RenderPipeline/Volume/Overrides/DummyOverrideA.h"
#include "RenderPipeline/Volume/VolumeInput.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeStack.h"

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

TEST_CASE("RenderPipelineAsset ApplyPatch changes one key and raises the revision")
{
    RenderPipeline::RenderPipelineAsset asset;
    const uint64_t before = asset.GetRevision();
    CHECK(asset.ApplyPatch("m_ShadowResolution", 1024));
    CHECK(asset.ApplyPatch("m_ShadowCascadeCount", 2));
    CHECK(asset.ApplyPatch("m_Hdr", false));
    CHECK(asset.ApplyPatch("m_RenderScale", 0.5));
    CHECK(asset.GetDesc().shadow_resolution == 1024);
    CHECK(asset.GetShadowSettings().cascade_count == 2);
    CHECK_FALSE(asset.GetDesc().hdr);
    CHECK(asset.GetDesc().render_scale == doctest::Approx(0.5f));
    CHECK(asset.GetRevision() == before + 4);
}

TEST_CASE("RenderPipelineAsset ApplyPatch rejects an unknown path or a wrong type without changing anything")
{
    RenderPipeline::RenderPipelineAsset asset;
    const uint64_t before = asset.GetRevision();
    const int32_t resolution = asset.GetDesc().shadow_resolution;
    CHECK_FALSE(asset.ApplyPatch("m_NoSuchKey", 1));
    CHECK_FALSE(asset.ApplyPatch("m_ShadowResolution", "big"));
    CHECK_FALSE(asset.ApplyPatch("m_Hdr", 3));
    CHECK_FALSE(asset.ApplyPatch("m_DefaultVolumeProfile", nlohmann::json::object({{"fileID", 1}})));
    CHECK(asset.GetDesc().shadow_resolution == resolution);
    CHECK(asset.GetRevision() == before);
}

TEST_CASE("the Default Volume Profile of the asset reaches the VolumeManager")
{
    const Guid profile_guid = *Guid::Parse("b1b1b1b1b1b1b1b1b1b1b1b1b1b1b1b1");
    RenderPipeline::RenderPipelineAsset asset;
    REQUIRE(asset.ApplyPatch("m_DefaultVolumeProfile",
                             nlohmann::json{{"fileID", 11400000}, {"guid", "b1b1b1b1b1b1b1b1b1b1b1b1b1b1b1b1"}}));
    CHECK(asset.GetDesc().default_volume_profile.guid == profile_guid);
    CHECK(asset.GetDesc().default_volume_profile.file_id == 11400000);

    // 参照から読んだ Profile（ここでは同じ内容を組む）を VolumeManager に渡すと、Volume が無いスタックに Default
    // の値が入る。
    RenderPipeline::VolumeProfile profile;
    auto& component = profile.Add<RenderPipeline::DummyOverrideA>();
    component.amount.value = 0.7f;
    component.amount.override_state = true;
    RenderPipeline::VolumeManager manager;
    manager.SetDefaultProfile(&profile);
    RenderPipeline::VolumeStack stack;
    manager.Update(stack, {}, Vector3{0.0f, 0.0f, 0.0f}, LayerMask{});
    CHECK(stack.Get<RenderPipeline::DummyOverrideA>().amount.value == doctest::Approx(0.7f).epsilon(1e-5));

    // 参照を外すと（null）、Default 無しに戻る。
    REQUIRE(asset.ApplyPatch("m_DefaultVolumeProfile", nullptr));
    CHECK(asset.GetDesc().default_volume_profile.guid == Guid{});
    manager.SetDefaultProfile(nullptr);
    manager.Update(stack, {}, Vector3{0.0f, 0.0f, 0.0f}, LayerMask{});
    CHECK(stack.Get<RenderPipeline::DummyOverrideA>().amount.value != doctest::Approx(0.7f).epsilon(1e-5));
}
