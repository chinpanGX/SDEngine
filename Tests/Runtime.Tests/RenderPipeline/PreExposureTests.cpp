#include <cmath>
#include <format>

#include <doctest/doctest.h>

#include "Common/Tolerances.h"
#include "Core/Log.h"
#include "RenderPipeline/DeferredTestFixture.h"
#include "RenderPipeline/PostProcess/Overrides/ExposureOverride.h"
#include "RenderPipeline/Volume/VolumeInput.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeStack.h"
#include "RenderPipeline/Volume/VolumeProfile.h"

namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;

    // 一様な空だけの場面を、Fixed の露出と compensation で 3 フレーム描き、Scene Color の R の平均を返す。
    double MeanSceneColor(float compensation)
    {
        Tests::DeferredFixture fixture(64, 64);
        RenderScene scene;
        scene.uniform_environment = Float3{1.0f, 1.0f, 1.0f};
        scene.camera = RenderCamera{.camera = Camera::LookAt({0, 0, -8}, {0, 0, 0}, {0, 1, 0})};
        VolumeProfile profile;
        auto& exposure = profile.Add<Exposure>();
        exposure.mode.value = ExposureMode::Fixed;
        exposure.mode.override_state = true;
        exposure.adaptation_mode.value = ExposureAdaptationMode::Fixed;
        exposure.adaptation_mode.override_state = true;
        exposure.compensation.value = compensation;
        exposure.compensation.override_state = true;
        VolumeInput input;
        input.mode = VolumeMode::Global;
        input.profile = &profile;
        VolumeStack stack;
        VolumeManager manager;
        manager.Update(stack, std::span<const VolumeInput>(&input, 1), Vector3{0.0f, 0.0f, 0.0f}, LayerMask{});
        fixture.volume_stack = &stack;
        // 1 フレーム目は露出が未初期化なので、最後のフレームを見る。
        Tests::FloatImage image;
        for (int i = 0; i < 3; ++i)
        {
            image = fixture.Render(scene).scene_color;
        }
        double sum = 0.0;
        for (uint32_t y = 0; y < image.height; ++y)
        {
            for (uint32_t x = 0; x < image.width; ++x)
            {
                sum += image.At(x, y, 0);
            }
        }
        return sum / (static_cast<double>(image.width) * image.height);
    }
}

// FR-PP-03 受け入れ条件 2: Compensation を 1 段上げると、プリエクスポージャ済みの Scene Color が 2 倍になる。
TEST_CASE("pre-exposure doubles Scene Color when compensation rises by one stop")
{
    const double base = MeanSceneColor(0.0f);
    const double bright = MeanSceneColor(1.0f);
    REQUIRE(base > 0.0);
    const double ratio = bright / base;
    SDEngine::LogInfo(std::format("pre-exposure ratio={} (expected 2)", ratio));
    CHECK(std::abs(ratio - 2.0) / 2.0 <= SDEngine::Tests::GetTolerance("pre_exposure_ratio"));
}
