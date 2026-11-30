#include <filesystem>
#include <fstream>

#include <doctest/doctest.h>

#include <nlohmann/json.hpp>

#include "Asset/AssetRegistry.h"
#include "Common/TestFiles.h"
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

TEST_CASE("RenderPipelineAsset ApplyPatch sets m_HdrOutput and rejects a value outside Off, HDR10, scRGB")
{
    RenderPipeline::RenderPipelineAsset asset;
    CHECK(static_cast<int32_t>(asset.GetDesc().hdr_output) == 0);
    const uint64_t before = asset.GetRevision();
    CHECK(asset.ApplyPatch("m_HdrOutput", 2));
    CHECK(static_cast<int32_t>(asset.GetDesc().hdr_output) == 2);
    CHECK(asset.GetRevision() == before + 1);
    CHECK_FALSE(asset.ApplyPatch("m_HdrOutput", 3));
    CHECK_FALSE(asset.ApplyPatch("m_HdrOutput", -1));
    CHECK_FALSE(asset.ApplyPatch("m_HdrOutput", true));
    CHECK(static_cast<int32_t>(asset.GetDesc().hdr_output) == 2);
    CHECK(asset.GetRevision() == before + 1);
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

// D-EDT-41: m_RendererFeatures の要素は {"name", "enabled"}。enabled
// が無ければ有効。型の合わない要素があれば何も変えない。
TEST_CASE("RenderPipelineAsset ApplyPatch sets m_RendererFeatures with the enabled flag")
{
    RenderPipeline::RenderPipelineAsset asset;
    REQUIRE(asset.ApplyPatch("m_RendererFeatures",
                             nlohmann::json::array({{{"name", "Toon (MToon)"}, {"enabled", true}},
                                                    {{"name", "Surface Cache GI"}, {"enabled", false}},
                                                    {{"name", "Other"}}})));
    const auto& features = asset.GetDesc().renderer_features;
    REQUIRE(features.size() == 3);
    CHECK(features[0].name == "Toon (MToon)");
    CHECK(features[0].enabled);
    CHECK(features[1].name == "Surface Cache GI");
    CHECK_FALSE(features[1].enabled);
    CHECK(features[2].enabled);

    const uint64_t before = asset.GetRevision();
    CHECK_FALSE(
        asset.ApplyPatch("m_RendererFeatures", nlohmann::json::array({{{"name", "Toon (MToon)"}, {"enabled", 1}}})));
    CHECK_FALSE(asset.ApplyPatch("m_RendererFeatures", nlohmann::json::array({{{"enabled", true}}})));
    CHECK(asset.GetDesc().renderer_features.size() == 3);
    CHECK(asset.GetRevision() == before);
}

TEST_CASE("the Default Volume Profile of the asset reaches the VolumeManager")
{
    constexpr std::string_view PROFILE_GUID = "b1b1b1b1b1b1b1b1b1b1b1b1b1b1b1b1";
    const Guid profile_guid = *Guid::Parse(PROFILE_GUID);
    RenderPipeline::RenderPipelineAsset asset;
    REQUIRE(asset.ApplyPatch("m_DefaultVolumeProfile",
                             nlohmann::json{{"fileID", 11400000}, {"guid", "b1b1b1b1b1b1b1b1b1b1b1b1b1b1b1b1"}}));
    CHECK(asset.GetDesc().default_volume_profile.guid == profile_guid);
    CHECK(asset.GetDesc().default_volume_profile.file_id == 11400000);

    // Profile と .meta（GUID は PROFILE_GUID）を置いた registry から、参照を引いて読む。
    const std::filesystem::path root = Tests::MakeTemporaryDirectory();
    std::filesystem::create_directories(root / "Assets" / "Settings");
    std::ofstream(root / "Assets" / "Settings" / "Default.volumeprofile", std::ios::binary)
        << "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!114 &11400000\nMonoBehaviour:\n  serializedVersion: 1\n"
           "  m_TypeName: \"VolumeProfile\"\n  components:\n  - {fileID: 1}\n--- !u!114 &1\nMonoBehaviour:\n"
           "  serializedVersion: 1\n  m_TypeName: \"DummyOverrideA\"\n  m_Active: 1\n  m_Amount:\n"
           "    m_OverrideState: 1\n    m_Value: 0.7\n";
    std::ofstream(root / "Assets" / "Settings" / "Default.volumeprofile.meta", std::ios::binary)
        << "fileFormatVersion: 2\nguid: " << PROFILE_GUID << "\n";
    Asset::AssetRegistry registry;
    registry.Scan(root);

    auto profile = RenderPipeline::LoadDefaultVolumeProfile(asset, registry, root);
    REQUIRE(profile.has_value());

    // 読んだ Profile を VolumeManager に渡すと、Volume が無いスタックに Default の値が入る。
    RenderPipeline::VolumeManager manager;
    manager.SetDefaultProfile(&*profile);
    RenderPipeline::VolumeStack stack;
    manager.Update(stack, {}, Vector3{0.0f, 0.0f, 0.0f}, LayerMask{});
    CHECK(stack.Get<RenderPipeline::DummyOverrideA>().amount.value == doctest::Approx(0.7f).epsilon(1e-5));

    // 表に無い GUID は nullopt。
    REQUIRE(asset.ApplyPatch("m_DefaultVolumeProfile",
                             nlohmann::json{{"fileID", 11400000}, {"guid", "c2c2c2c2c2c2c2c2c2c2c2c2c2c2c2c2"}}));
    CHECK_FALSE(RenderPipeline::LoadDefaultVolumeProfile(asset, registry, root).has_value());

    // 参照を外すと（null）、nullopt で Default 無しに戻る。
    REQUIRE(asset.ApplyPatch("m_DefaultVolumeProfile", nullptr));
    CHECK(asset.GetDesc().default_volume_profile.guid == Guid{});
    CHECK_FALSE(RenderPipeline::LoadDefaultVolumeProfile(asset, registry, root).has_value());
    manager.SetDefaultProfile(nullptr);
    manager.Update(stack, {}, Vector3{0.0f, 0.0f, 0.0f}, LayerMask{});
    CHECK(stack.Get<RenderPipeline::DummyOverrideA>().amount.value != doctest::Approx(0.7f).epsilon(1e-5));
    std::filesystem::remove_all(root);
}
