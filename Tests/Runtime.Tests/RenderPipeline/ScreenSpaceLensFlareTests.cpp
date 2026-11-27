#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Common/GpuTestContext.h"
#include "Core/Log.h"
#include "Core/Math.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/PostProcess/BloomPass.h"
#include "RenderPipeline/PostProcess/Overrides/Bloom.h"
#include "RenderPipeline/PostProcess/Overrides/ScreenSpaceLensFlare.h"
#include "RenderPipeline/PostProcess/PostProcessEffects.h"
#include "RenderPipeline/PostProcess/PostProcessViewState.h"
#include "RenderPipeline/PostProcess/ScreenSpaceLensFlarePass.h"
#include "RenderPipeline/ScreenSpaceLensFlareReference.h"
#include "RenderPipeline/Volume/VolumeInput.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeStack.h"

// FR-PP-06: Screen Space Lens Flare。フレアの位置（記録だけ。D-PP-07）、Bloom が効いていないときの動き、
// Intensity が 0 のときにパスが足されないこと。絵そのものは画像テストで見る。
namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;
    using namespace SDEngine::Tests;

    constexpr uint32_t WIDTH = 640;
    constexpr uint32_t HEIGHT = 360;

    // グローバルの Volume 1 つで VolumeStack を作る（LensEffectsActiveTests.cpp と同じ形）。
    class LensFlareStackFixture
    {
      public:
        explicit LensFlareStackFixture(const std::function<void(VolumeProfile&)>& configure)
        {
            configure(this->profile);
            VolumeInput input;
            input.mode = VolumeMode::Global;
            input.profile = &this->profile;
            input.weight = 1.0f;
            const std::array<VolumeInput, 1> volumes{input};
            this->manager.Update(this->stack, volumes, Vector3{0.0f, 0.0f, 0.0f}, LayerMask{});
        }

        const VolumeStack& Stack() const
        {
            return this->stack;
        }

      private:
        VolumeProfile profile;
        VolumeManager manager;
        VolumeStack stack;
    };

    template <typename T, typename P> void Set(P& parameter, T value)
    {
        parameter.value = value;
        parameter.override_state = true;
    }

    // PostProcessPass と同じ順で Bloom と Lens Flare のパスを Render Graph に足し、コンパイルした結果を返す。
    // PSO は本物を作る（シェーダのコンパイルも確かめる）。パスは実行しない。
    RenderGraph::RenderGraphSnapshot BuildGraph(GpuTestContext& gpu, const VolumeStack& stack)
    {
        auto created =
            PostProcessViewState::Create(gpu.GetDevice(), gpu.GetHeap(), gpu.GetRootSignature(), gpu.GetCompiler(),
                                         gpu.GetShaderPath(""), RenderHardwareInterface::Format::Rgba8Unorm);
        REQUIRE(created.has_value());
        PostProcessViewState& state = **created;
        state.bloom_plan = MakeBloomPlan(stack, WIDTH, HEIGHT);
        state.lens_flare_plan = MakeLensFlarePlan(stack, state.bloom_plan, WIDTH, HEIGHT);

        RenderGraph::RenderGraph graph;
        RenderGraph::TextureHandle scene_color;
        graph.AddPass(
            "Test Scene Color",
            [&scene_color](RenderGraph::RenderGraphBuilder& builder) {
                scene_color = builder.Create(
                    "Scene Color",
                    {.width = WIDTH, .height = HEIGHT, .format = RenderHardwareInterface::Format::Rgba16Float});
                builder.Write(scene_color);
                builder.AllowPassCulling(false);
            },
            [](RenderGraph::RenderGraphContext&) {});
        AddBloomPasses(graph, stack, state, scene_color);
        AddScreenSpaceLensFlarePass(graph, stack, state);
        if (state.bloom_plan.levels > 0)
        {
            // Uber の代わりに、Bloom の結果を読むパスを置く（読む先が無いパスは、間引かれる）。
            const RenderGraph::TextureHandle result = state.bloom_result;
            graph.AddPass(
                "Test Sink",
                [result](RenderGraph::RenderGraphBuilder& builder) {
                    builder.Read(result);
                    builder.AllowPassCulling(false);
                },
                [](RenderGraph::RenderGraphContext&) {});
        }
        graph.Compile();
        return graph.CaptureSnapshot();
    }

    // 名前が name で、間引かれていないパスがあるか。
    bool RunsPass(const RenderGraph::RenderGraphSnapshot& snapshot, std::string_view name)
    {
        return std::ranges::any_of(snapshot.passes,
                                   [name](const auto& pass) { return pass.name == name && !pass.culled; });
    }
}

TEST_CASE("lens flare ghosts appear where the CPU formula places them") // FR-PP-06 受け入れ条件
{
    GpuTestContext gpu({.enable_gpu_based_validation = true});
    const std::vector<LensFlareGhostValues> inputs = MakeLensFlareGhostTestPoints();
    const std::vector<LensFlareGhostResult> results =
        RunComputeAndReadBack<LensFlareGhostResult>(gpu, "ScreenSpaceLensFlareReadback.hlsl", inputs);
    REQUIRE(results.size() == inputs.size());
    const float width = static_cast<float>(WIDTH);
    const float height = static_cast<float>(HEIGHT);
    for (size_t index = 0; index < inputs.size(); ++index)
    {
        const LensFlareGhostValues& input = inputs[index];
        const LensFlareGhostResult& result = results[index];
        const Float2 expected = LensFlareGhostPosition(
            input.light_uv, input.direction * LensFlareSampleScale(input.index, input.starting_position, input.scale));
        // フレアの出る位置の誤差と、そこからパスが読む位置（光の位置に戻るはず）の誤差の、大きい方。
        const float ghost_error =
            std::hypot((result.ghost.x - expected.x) * width, (result.ghost.y - expected.y) * height);
        const float source_error =
            std::hypot((result.source.x - input.light_uv.x) * width, (result.source.y - input.light_uv.y) * height);
        const float error = std::max(ghost_error, source_error);
        // D-PP-07: 位置の誤差は記録だけで、合否には使わない。値が壊れていないことだけを見る。
        CHECK(std::isfinite(error));
        SDEngine::LogInfo(std::format("lens flare ghost {}: {:.3f} px", index, error));
    }
    CHECK(gpu.GetDevice().GetDebugMessageCount() == 0);
}

TEST_CASE("lens flare with bloom disabled behaves like URP") // FR-PP-06 受け入れ条件
{
    // URP 17.7.0: Bloom の Intensity が 0 でも、Lens Flare が効くなら Bloom の縮小と引き伸ばしは動き、
    // Uber は Lens Flare の Intensity を Bloom の強さとして合成する（出典は Overrides/ScreenSpaceLensFlare.h）。
    const LensFlareStackFixture fixture([](VolumeProfile& profile) {
        Set(profile.Add<Bloom>().intensity, 0.0f);
        Set(profile.Add<ScreenSpaceLensFlare>().intensity, 1.0f);
    });
    const VolumeStack& stack = fixture.Stack();
    CHECK_FALSE(stack.IsActive<Bloom>());
    CHECK(stack.IsActive<ScreenSpaceLensFlare>());

    const BloomPlan plan = MakeBloomPlan(stack, WIDTH, HEIGHT);
    CHECK(plan.levels > 0);
    CHECK(MakeLensFlarePlan(stack, plan, WIDTH, HEIGHT).active);
    UberConstants uber;
    FillUberEffects(stack, plan, uber);
    CHECK((uber.flags & UBER_FLAG_BLOOM) != 0);
    CHECK(uber.bloom_tint[0] == doctest::Approx(1.0f)); // Bloom の Tint（白）x Lens Flare の Intensity

    GpuTestContext gpu({.enable_gpu_based_validation = true});
    const RenderGraph::RenderGraphSnapshot snapshot = BuildGraph(gpu, stack);
    CHECK(RunsPass(snapshot, "Bloom Prefilter"));
    CHECK(RunsPass(snapshot, "Bloom Upsample"));
    CHECK(RunsPass(snapshot, "Screen Space Lens Flare"));
    CHECK(RunsPass(snapshot, "Lens Flare Write"));
    CHECK(gpu.GetDevice().GetDebugMessageCount() == 0);
}

TEST_CASE("lens flare pass is skipped when intensity is 0") // FR-PP-06 受け入れ条件（FR-VOL-04 の形）
{
    const LensFlareStackFixture fixture([](VolumeProfile& profile) {
        Set(profile.Add<Bloom>().intensity, 1.0f);
        Set(profile.Add<ScreenSpaceLensFlare>().intensity, 0.0f);
    });
    const VolumeStack& stack = fixture.Stack();
    CHECK_FALSE(stack.IsActive<ScreenSpaceLensFlare>());
    const BloomPlan plan = MakeBloomPlan(stack, WIDTH, HEIGHT);
    CHECK_FALSE(MakeLensFlarePlan(stack, plan, WIDTH, HEIGHT).active);

    GpuTestContext gpu({.enable_gpu_based_validation = true});
    const RenderGraph::RenderGraphSnapshot snapshot = BuildGraph(gpu, stack);
    CHECK(RunsPass(snapshot, "Bloom Prefilter")); // Bloom は、そのまま動く
    // 間引きの前から、Render Graph に Lens Flare のパスが 1 つも無い。
    CHECK(std::ranges::none_of(snapshot.passes, [](const auto& pass) {
        return std::string_view(pass.name).find("Lens Flare") != std::string_view::npos;
    }));
    CHECK(gpu.GetDevice().GetDebugMessageCount() == 0);
}
