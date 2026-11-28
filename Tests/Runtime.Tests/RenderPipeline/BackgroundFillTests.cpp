#include <cmath>

#include <doctest/doctest.h>

#include "RenderPipeline/DeferredTestFixture.h"
#include "RenderPipeline/PostProcess/Overrides/ExposureOverride.h"
#include "RenderPipeline/Volume/VolumeInput.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeStack.h"

namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;

    // 何も置かない場面を、Solid Color の背景と Fixed の露出（compensation）で描き、出力の中央の画素を返す。
    Tests::FloatImage RenderSolidBackground(Float3 color, float compensation, uint32_t& debug_messages)
    {
        Tests::DeferredFixture fixture(32, 32);
        RenderScene scene;
        // 空があっても、Solid Color なら背景の色で塗る。
        scene.uniform_environment = Float3{1.0f, 1.0f, 1.0f};
        scene.camera = RenderCamera{.camera = Camera::LookAt({0, 0, -8}, {0, 0, 0}, {0, 1, 0}),
                                    .solid_background = true,
                                    .background_color = color};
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
        Tests::FloatImage image;
        for (int i = 0; i < 3; ++i)
        {
            image = fixture.Render(scene).output;
        }
        debug_messages = fixture.GetDebugMessageCount();
        return image;
    }

    float EncodeSrgb(float linear)
    {
        return linear <= 0.0031308f ? linear * 12.92f : 1.055f * std::pow(linear, 1.0f / 2.4f) - 0.055f;
    }
}

// D-EDT-39: Solid Color の背景は、露出とトーンマップを通さずに、指定した色（リニア）を出力の符号化だけ掛けて塗る。
TEST_CASE("Background: Solid Color の背景は露出とトーンマップを受けない")
{
    const Float3 color = {0.2f, 0.4f, 0.6f};
    // 8 ビットの出力の 1 段。
    constexpr float STEP = 1.0f / 255.0f;
    for (const float compensation : {0.0f, 3.0f})
    {
        uint32_t debug_messages = 0;
        const Tests::FloatImage image = RenderSolidBackground(color, compensation, debug_messages);
        CAPTURE(compensation);
        CHECK(debug_messages == 0);
        CHECK(std::abs(image.At(16, 16, 0) - EncodeSrgb(color.x)) <= STEP);
        CHECK(std::abs(image.At(16, 16, 1) - EncodeSrgb(color.y)) <= STEP);
        CHECK(std::abs(image.At(16, 16, 2) - EncodeSrgb(color.z)) <= STEP);
        CHECK(std::abs(image.At(0, 31, 0) - EncodeSrgb(color.x)) <= STEP);
    }
}
