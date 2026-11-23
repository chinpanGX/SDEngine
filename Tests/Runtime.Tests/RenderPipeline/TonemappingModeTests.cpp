#include <span>
#include <string>

#include <doctest/doctest.h>

#include "Core/Log.h"
#include "RenderPipeline/PostProcess/ColorGradingParameters.h"
#include "RenderPipeline/PostProcess/Overrides/Tonemapping.h"
#include "RenderPipeline/Volume/VolumeInput.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeStack.h"

// Tonemapping のモードの値と、パラメータの作り方（FR-PP-01、D-PP-06）。

TEST_CASE("Tonemapping mode enum values are fixed")
{
    using SDEngine::RenderPipeline::TonemappingMode;
    CHECK(static_cast<int>(TonemappingMode::None) == 0);
    CHECK(static_cast<int>(TonemappingMode::Neutral) == 1);
    CHECK(static_cast<int>(TonemappingMode::ACES) == 2);
    CHECK(static_cast<int>(TonemappingMode::AgX) == 3);
    CHECK(static_cast<int>(TonemappingMode::PbrNeutral) == 4);
}

TEST_CASE("Tonemapping default volume stack gives mode None and identical parameters each time")
{
    SDEngine::RenderPipeline::VolumeStack stack;
    bool flag = false;
    const auto first = SDEngine::RenderPipeline::MakeColorGradingParameters(stack, flag);
    const auto second = SDEngine::RenderPipeline::MakeColorGradingParameters(stack, flag);
    CHECK(first.tonemapping_mode == 0);
    CHECK(first == second);
}

TEST_CASE("AgX gives the same parameters as None and warns once until FR-PP-07")
{
    using namespace SDEngine::RenderPipeline;
    int warnings = 0;
    const auto handle = SDEngine::AddLogSink([&warnings](const SDEngine::LogEntry& entry) {
        if (entry.level == SDEngine::LogLevel::Warning && entry.message.find("AgX") != std::string::npos)
        {
            ++warnings;
        }
    });

    VolumeProfile profile;
    Tonemapping& tonemapping = profile.Add<Tonemapping>();
    tonemapping.mode.value = TonemappingMode::AgX;
    tonemapping.mode.override_state = true;
    VolumeInput input;
    input.mode = VolumeMode::Global;
    input.profile = &profile;
    VolumeManager manager;
    VolumeStack agx_stack;
    manager.Update(agx_stack, std::span<const VolumeInput>(&input, 1), SDEngine::Vector3{0.0f, 0.0f, 0.0f},
                   SDEngine::LayerMask{});
    const VolumeStack none_stack;
    // LUT は ColorGradingParameters だけから焼かれるので、同じなら同じ LUT になる。2 フレーム分を呼ぶ。
    bool warned_flag = false;
    const auto frame1 = MakeColorGradingParameters(agx_stack, warned_flag);
    const auto frame2 = MakeColorGradingParameters(agx_stack, warned_flag);
    SDEngine::RemoveLogSink(handle);

    CHECK(frame1 == MakeColorGradingParameters(none_stack, warned_flag));
    CHECK(frame2 == frame1);
    CHECK(warnings == 1);
}
