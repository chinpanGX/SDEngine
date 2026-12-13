#include <cmath>
#include <cstring>
#include <format>
#include <vector>

#include <doctest/doctest.h>

#include "Common/Tolerances.h"
#include "Core/Log.h"
#include "RenderPipeline/DeferredTestFixture.h"
#include "RenderPipeline/Exposure.h"
#include "RenderPipeline/PostProcess/ExposureState.h"
#include "RenderPipeline/PostProcess/Overrides/ExposureOverride.h"
#include "RenderPipeline/Volume/VolumeInput.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeStack.h"
#include "RenderPipeline/Volume/VolumeProfile.h"

// 一様な輝度を auto_exposure_frames フレーム見ると、EV が CPU の期待の許容に収まる。
TEST_CASE("automatic exposure converges to the CPU target EV for a uniform luminance")
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;
    const float tolerance_ev = static_cast<float>(Tests::GetTolerance("auto_exposure_convergence"));
    const uint32_t frames = static_cast<uint32_t>(Tests::GetTolerance("auto_exposure_frames"));

    // ヒストグラムのビン 50 の中心の EV になる輝度（CPU と GPU のビンの丸めが一致する）。
    constexpr uint32_t BIN = 50;
    const float bin_ev = EXPOSURE_HISTOGRAM_EV_MIN + (static_cast<float>(BIN) + 0.5f) *
                                                         (EXPOSURE_HISTOGRAM_EV_MAX - EXPOSURE_HISTOGRAM_EV_MIN) /
                                                         static_cast<float>(EXPOSURE_HISTOGRAM_BIN_COUNT);
    const float luminance = 0.125f * std::exp2(bin_ev);

    Tests::DeferredFixture fixture(64, 64);
    RenderScene scene;
    scene.uniform_environment = Float3{luminance, luminance, luminance};
    scene.camera = RenderCamera{.camera = Camera::LookAt({0, 0, -8}, {0, 0, 0}, {0, 1, 0})};
    VolumeProfile profile;
    auto& exposure = profile.Add<Exposure>();
    exposure.mode.value = ExposureMode::Automatic;
    exposure.mode.override_state = true;
    exposure.adaptation_mode.value = ExposureAdaptationMode::Progressive;
    exposure.adaptation_mode.override_state = true;
    VolumeInput input;
    input.mode = VolumeMode::Global;
    input.profile = &profile;
    VolumeStack stack;
    VolumeManager manager;
    manager.Update(stack, std::span<const VolumeInput>(&input, 1), Vector3{0.0f, 0.0f, 0.0f}, LayerMask{});
    fixture.volume_stack = &stack;

    for (uint32_t i = 0; i < frames; ++i)
    {
        (void)fixture.Render(scene);
    }
    const std::vector<uint32_t> words = fixture.ReadExposureWords();
    REQUIRE(words.size() > EXPOSURE_OFFSET_EV / sizeof(uint32_t));
    float gpu_ev = 0.0f;
    std::memcpy(&gpu_ev, &words[EXPOSURE_OFFSET_EV / sizeof(uint32_t)], sizeof(float));

    std::vector<uint32_t> cpu_histogram(EXPOSURE_HISTOGRAM_BIN_COUNT, 0);
    cpu_histogram[ComputeHistogramBin(luminance, EXPOSURE_HISTOGRAM_EV_MIN, EXPOSURE_HISTOGRAM_EV_MAX)] = 64 * 64;
    const ExposureSettings defaults;
    const float cpu_ev =
        ComputeTargetEv(cpu_histogram, EXPOSURE_HISTOGRAM_EV_MIN, EXPOSURE_HISTOGRAM_EV_MAX, defaults.low_percent,
                        defaults.high_percent, defaults.limit_min, defaults.limit_max, 0.0f, 0.0f);
    LogInfo(std::format("auto exposure gpu_ev={} cpu_ev={} diff={} frames={}", gpu_ev, cpu_ev,
                        std::abs(gpu_ev - cpu_ev), frames));
    CHECK(std::abs(gpu_ev - cpu_ev) <= tolerance_ev);
    CHECK(fixture.GetDebugMessageCount() == 0);
}
