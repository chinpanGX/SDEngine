#include <cstddef>
#include <span>
#include <string>
#include <string_view>

#include <doctest/doctest.h>

#include "Core/Log.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/DeferredTestFixture.h"
#include "RenderPipeline/PostProcess/ColorGradingParameters.h"
#include "RenderPipeline/PostProcess/Overrides/Tonemapping.h"
#include "RenderPipeline/RenderScene.h"
#include "RenderPipeline/Volume/VolumeInput.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumePasses.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeStack.h"

// Tonemapping のモードの値と、パラメータの作り方（FR-PP-01、D-PP-06）。

namespace
{
    constexpr std::string_view LUT_PASS = "Color Grading LUT";

    template <typename Names> bool ContainsPass(const Names& names, std::string_view name)
    {
        for (const auto& entry : names)
        {
            if (entry == name)
            {
                return true;
            }
        }
        return false;
    }
}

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

// FR-VOL-04 の形: Tonemapping の IsActive()（Mode が None でないとき）が false なら、パスが入らない。
TEST_CASE("a pass gated by Tonemapping is not added while IsActive is false")
{
    using namespace SDEngine::RenderPipeline;
    // パスを 1 つ足そうとして、足せたかを返す。グラフのパスの数も合っていること。
    const auto add_pass = [](const VolumeStack& stack) {
        SDEngine::RenderGraph::RenderGraph graph;
        const bool added = AddVolumePass<Tonemapping>(
            graph, stack, "Tonemapping Probe",
            [](SDEngine::RenderGraph::RenderGraphBuilder& builder) { builder.AllowPassCulling(false); },
            [](SDEngine::RenderGraph::RenderGraphContext&) {});
        const size_t count = graph.GetPassCount();
        CHECK(count == (added ? size_t{1} : size_t{0}));
        return added;
    };

    const VolumeStack none_stack; // 既定の Mode は None
    CHECK_FALSE(none_stack.IsActive<Tonemapping>());
    CHECK_FALSE(add_pass(none_stack));

    VolumeProfile profile;
    Tonemapping& tonemapping = profile.Add<Tonemapping>();
    tonemapping.mode.value = TonemappingMode::Neutral;
    tonemapping.mode.override_state = true;
    VolumeInput input;
    input.mode = VolumeMode::Global;
    input.profile = &profile;
    VolumeManager manager;
    VolumeStack neutral_stack;
    manager.Update(neutral_stack, std::span<const VolumeInput>(&input, 1), SDEngine::Vector3{0.0f, 0.0f, 0.0f},
                   SDEngine::LayerMask{});
    CHECK(neutral_stack.IsActive<Tonemapping>());
    CHECK(add_pass(neutral_stack));
}

// FR-PP-01 受け入れ条件 3、D-PP-02: LUT を焼くパスは、VolumeStack のハッシュが変わったフレームだけ入る。
TEST_CASE("the LUT is rebuilt only when the volume stack hash changes")
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;

    Tests::DeferredFixture fixture(64, 64);
    RenderScene scene;
    scene.uniform_environment = Float3{0.5f, 0.5f, 0.5f};
    scene.camera = RenderCamera{.camera = Camera::LookAt({0, 0, -8}, {0, 0, 0}, {0, 1, 0})};
    VolumeProfile profile;
    Tonemapping& tonemapping = profile.Add<Tonemapping>();
    tonemapping.mode.value = TonemappingMode::Neutral;
    tonemapping.mode.override_state = true;
    VolumeInput input;
    input.mode = VolumeMode::Global;
    input.profile = &profile;
    VolumeStack stack;
    VolumeManager manager;
    manager.Update(stack, std::span<const VolumeInput>(&input, 1), Vector3{0.0f, 0.0f, 0.0f}, LayerMask{});
    fixture.volume_stack = &stack;

    // 1 フレーム目は焼く。
    (void)fixture.Render(scene);
    CHECK(ContainsPass(fixture.GetExecutedPassNames(), LUT_PASS));

    // 同じ VolumeStack の 2 フレーム目は、LUT のパスが無い。Uber は前に焼いた LUT を読む。
    (void)fixture.Render(scene);
    CHECK_FALSE(ContainsPass(fixture.GetExecutedPassNames(), LUT_PASS));
    CHECK(ContainsPass(fixture.GetExecutedPassNames(), "Uber"));

    // 値を変えると、また焼く。
    tonemapping.mode.value = TonemappingMode::ACES;
    manager.Update(stack, std::span<const VolumeInput>(&input, 1), Vector3{0.0f, 0.0f, 0.0f}, LayerMask{});
    (void)fixture.Render(scene);
    CHECK(ContainsPass(fixture.GetExecutedPassNames(), LUT_PASS));

    CHECK(fixture.GetDebugMessageCount() == 0);
}
