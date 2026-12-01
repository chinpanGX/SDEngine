#include <array>
#include <cstdint>
#include <set>
#include <string>

#include <doctest/doctest.h>

#include "Core/Reflection/TypeInfo.h"
#include "Core/Reflection/TypeRegistry.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheGlobalIllumination.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheSettings.h"
#include "RenderPipeline/Volume/VolumeInput.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeStack.h"

// SCGI のオーバーライドの項目（FR-GI-05）。GPU を使わない。
namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;

    constexpr double TOLERANCE = 1e-5;

    struct SurfaceCacheVolumes
    {
        VolumeProfile global_profile;
        VolumeProfile local_profile;
    };

    // Global（Intensity 1、Temporal Smoothing 0.9）と、Local の球（Intensity 2、Temporal Smoothing 0.5、Quality High、
    // priority 1）。球は原点で半径 1、blend distance 5。カメラを (5, 0, 0) に置くと、球までの距離は 4 で
    // t = 1 - 4^2 / 5^2 = 0.36。
    void FillSurfaceCacheProfiles(SurfaceCacheVolumes& volumes)
    {
        SurfaceCacheGlobalIllumination& global = volumes.global_profile.Add<SurfaceCacheGlobalIllumination>();
        global.intensity.value = 1.0f;
        global.intensity.override_state = true;
        global.temporal_smoothing.value = 0.9f;
        global.temporal_smoothing.override_state = true;

        SurfaceCacheGlobalIllumination& local = volumes.local_profile.Add<SurfaceCacheGlobalIllumination>();
        local.intensity.value = 2.0f;
        local.intensity.override_state = true;
        local.temporal_smoothing.value = 0.5f;
        local.temporal_smoothing.override_state = true;
        local.quality.value = SurfaceCacheQuality::High;
        local.quality.override_state = true;
    }

    std::array<VolumeInput, 2> MakeGlobalAndLocalSurfaceCacheVolumes(const SurfaceCacheVolumes& volumes)
    {
        VolumeInput global;
        global.mode = VolumeMode::Global;
        global.profile = &volumes.global_profile;
        global.weight = 1.0f;
        global.priority = 0.0f;
        global.registration_order = 0;

        VolumeInput local;
        local.mode = VolumeMode::Local;
        local.shape = VolumeShape::Sphere;
        local.radius = 1.0f;
        local.blend_distance = 5.0f;
        local.profile = &volumes.local_profile;
        local.weight = 1.0f;
        local.priority = 1.0f;
        local.registration_order = 1;
        return {global, local};
    }
}

TEST_CASE("surface cache override blends by D-VOL-03 and replaces the quality enum when t > 0") // 受け入れ条件 1
{
    SurfaceCacheVolumes volumes;
    FillSurfaceCacheProfiles(volumes);
    const std::array<VolumeInput, 2> inputs = MakeGlobalAndLocalSurfaceCacheVolumes(volumes);

    VolumeManager manager;
    VolumeStack stack;
    manager.Update(stack, inputs, Vector3{5.0f, 0.0f, 0.0f}, LayerMask{});
    const SurfaceCacheGlobalIllumination& blended = stack.Get<SurfaceCacheGlobalIllumination>();

    constexpr float t = 0.36f;
    // 既定値 -> Global（t = 1）で置き換え -> Local を t で lerp。
    CHECK(doctest::Approx(blended.intensity.value).epsilon(TOLERANCE) == 1.0f + (2.0f - 1.0f) * t);
    CHECK(doctest::Approx(blended.temporal_smoothing.value).epsilon(TOLERANCE) == 0.9f + (0.5f - 0.9f) * t);
    CHECK(blended.quality.value == SurfaceCacheQuality::High);
}

TEST_CASE("reflection lists exactly the nine surface cache items") // 受け入れ条件 2 (a)
{
    const auto info = TypeRegistry::Get().FindVolumeOverride("SurfaceCacheGlobalIllumination");
    REQUIRE(info.has_value());
    std::set<std::string> names;
    for (const FieldInfo& field : info->get().fields)
    {
        names.insert(field.name);
    }
    const std::set<std::string> expected{"state",
                                         "intensity",
                                         "quality",
                                         "size",
                                         "distanceFallback",
                                         "sampleCount",
                                         "warmUpSampleMultiplier",
                                         "temporalSmoothing",
                                         "patchBudget"};
    CHECK(names == expected);
}

TEST_CASE("only the Custom quality uses the size, sample count and distance fallback fields") // 補助
{
    SurfaceCacheGlobalIllumination gi;
    gi.size.value = 32.0f;
    gi.sample_count.value = 8.0f;
    gi.distance_fallback.value = true;
    gi.intensity.value = 1.5f;
    gi.warm_up_sample_multiplier.value = 3.0f;
    gi.temporal_smoothing.value = 0.7f;
    gi.patch_budget.value = 20000.4f;

    gi.quality.value = SurfaceCacheQuality::Low;
    const SurfaceCacheSettings low = ResolveSurfaceCacheSettings(gi);
    CHECK(low.size == doctest::Approx(128.0f));
    CHECK(low.sample_count == 1u);
    CHECK_FALSE(low.distance_fallback);
    // Quality に依らない項目は、どの段でも欄の値（整数の欄は丸める）。
    CHECK(low.intensity == doctest::Approx(1.5f));
    CHECK(low.warmup_multiplier == doctest::Approx(3.0f));
    CHECK(low.temporal_smoothing == doctest::Approx(0.7f));
    CHECK(low.patch_budget == 20000u);

    gi.quality.value = SurfaceCacheQuality::Custom;
    const SurfaceCacheSettings custom = ResolveSurfaceCacheSettings(gi);
    CHECK(custom.size == doctest::Approx(32.0f));
    CHECK(custom.min_cell_size == doctest::Approx(32.0f / 256.0f));
    CHECK(custom.sample_count == 8u);
    CHECK(custom.distance_fallback);
    CHECK(custom.capacity == (1u << 18));
}
