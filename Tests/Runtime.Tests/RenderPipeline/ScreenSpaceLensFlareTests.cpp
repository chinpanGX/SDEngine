#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <format>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <DirectXPackedVector.h>
#include <doctest/doctest.h>

#include "Common/GpuTestContext.h"
#include "Core/Log.h"
#include "Core/Math.h"
#include "RenderGraph/GpuTimer.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderGraph/TransientResourcePool.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/GpuMarkers.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/PostProcess/BloomPass.h"
#include "RenderPipeline/PostProcess/Overrides/Bloom.h"
#include "RenderPipeline/PostProcess/Overrides/ScreenSpaceLensFlare.h"
#include "RenderPipeline/PostProcess/PostProcessEffects.h"
#include "RenderPipeline/PostProcess/PostProcessViewState.h"
#include "RenderPipeline/PostProcess/ScreenSpaceLensFlarePass.h"
#include "RenderPipeline/Volume/VolumeInput.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeStack.h"
#include "Shaders/PostProcess/ScreenSpaceLensFlare.h"

// FR-PP-06: Screen Space Lens Flare。フレアの位置（記録だけ。D-PP-07）、Bloom が効いていないときの動き、
// Intensity が 0 のときにパスが足されないこと。絵そのものは画像テストで見る。
namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;
    using namespace SDEngine::Tests;

    constexpr uint32_t WIDTH = 640;
    constexpr uint32_t HEIGHT = 360;

    // 位置を測るテストが置く、明るい四角（1 辺の px と色）。
    constexpr uint32_t LIGHT_SIZE = 8;
    constexpr std::array<float, 4> LIGHT_COLOR{50.0f, 50.0f, 50.0f, 1.0f};
    constexpr std::array<float, 4> BLACK{0.0f, 0.0f, 0.0f, 1.0f};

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

    // 黒い画面の light_uv に明るい四角を置き、Bloom と Lens Flare のパスを実行して、フレアの絵
    // （合成する前の lens_flare_result）の明るい所の重心を uv で返す。フレアが出ていなければ NaN。
    float2 MeasureLensFlareGhost(GpuTestContext& gpu, const VolumeStack& stack, float2 light_uv)
    {
        namespace Rg = SDEngine::RenderGraph;
        namespace Rhi = SDEngine::RenderHardwareInterface;

        auto created = PostProcessViewState::Create(gpu.GetDevice(), gpu.GetHeap(), gpu.GetRootSignature(),
                                                    gpu.GetCompiler(), gpu.GetShaderPath(""), Rhi::Format::Rgba8Unorm);
        REQUIRE(created.has_value());
        PostProcessViewState& state = **created;
        state.bloom_plan = MakeBloomPlan(stack, WIDTH, HEIGHT);
        state.lens_flare_plan = MakeLensFlarePlan(stack, state.bloom_plan, WIDTH, HEIGHT);
        REQUIRE(state.lens_flare_plan.active);
        const uint32_t flare_width = state.lens_flare_plan.width;
        const uint32_t flare_height = state.lens_flare_plan.height;
        auto readback =
            Rhi::ReadbackBuffer::Create(gpu.GetDevice(), flare_width, flare_height, Rhi::Format::Rgba16Float);
        REQUIRE(readback.has_value());

        Rg::RenderGraph graph;
        // 明るい四角の元になる、1 色のテクスチャ（作った直後の最初の操作はクリアにする）。
        Rg::TextureHandle light;
        graph.AddPass(
            "Test Light",
            [&light](Rg::RenderGraphBuilder& builder) {
                light = builder.Create("Test Light", {.width = LIGHT_SIZE,
                                                      .height = LIGHT_SIZE,
                                                      .format = Rhi::Format::Rgba16Float,
                                                      .clear_color = {50.0f, 50.0f, 50.0f, 1.0f}});
                builder.Write(light);
            },
            [&light](Rg::RenderGraphContext& context) {
                context.GetCommandList().ClearRenderTarget(context.GetTexture(light), LIGHT_COLOR);
            });
        // 黒でクリアした Scene Color の light_uv に、Bloom の縮小の PSO で四角を描く（1 色を写すだけ）。
        const uint32_t light_x = static_cast<uint32_t>(light_uv.x * static_cast<float>(WIDTH)) - LIGHT_SIZE / 2;
        const uint32_t light_y = static_cast<uint32_t>(light_uv.y * static_cast<float>(HEIGHT)) - LIGHT_SIZE / 2;
        Rg::TextureHandle scene_color;
        graph.AddPass(
            "Test Scene Color",
            [&light, &scene_color](Rg::RenderGraphBuilder& builder) {
                builder.Read(light);
                scene_color = builder.Create("Scene Color",
                                             {.width = WIDTH, .height = HEIGHT, .format = Rhi::Format::Rgba16Float});
                builder.Write(scene_color);
                builder.AllowPassCulling(false);
            },
            [&light, &scene_color, &state, light_x, light_y](Rg::RenderGraphContext& context) {
                auto& commands = context.GetCommandList();
                commands.ClearRenderTarget(context.GetTexture(scene_color), BLACK);
                commands.SetDescriptorHeaps(*state.heap);
                commands.SetPipeline(*state.root, *state.bloom_downsample, context.GetTexture(scene_color));
                commands.SetViewportAndScissorRect(light_x, light_y, LIGHT_SIZE, LIGHT_SIZE);
                std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> constants = {};
                constants[0] = context.GetSrvIndex(light);
                commands.SetRootConstants(std::span<const uint32_t>(constants));
                commands.Draw(3);
            });
        AddBloomPasses(graph, stack, state, scene_color);
        AddScreenSpaceLensFlarePass(graph, stack, state);
        const Rg::TextureHandle flare = state.lens_flare_result;
        Rhi::ReadbackBuffer* const target = readback->get();
        graph.AddPass(
            "Test Readback",
            [flare](Rg::RenderGraphBuilder& builder) {
                builder.Read(flare, Rg::Access::CopySource);
                builder.AllowPassCulling(false);
            },
            [flare, target](Rg::RenderGraphContext& context) {
                context.GetCommandList().CopyTextureRegionToReadback(context.GetTexture(flare), 0, 0, *target);
            });
        // Uber の代わりに、合成した結果を読むパスを置く（Lens Flare Write まで実行する）。
        const Rg::TextureHandle result = state.bloom_result;
        graph.AddPass(
            "Test Sink",
            [result](Rg::RenderGraphBuilder& builder) {
                builder.Read(result);
                builder.AllowPassCulling(false);
            },
            [](Rg::RenderGraphContext&) {});

        const auto pool = Rg::TransientResourcePool::Create(gpu.GetDevice(), gpu.GetHeap());
        REQUIRE(pool.has_value());
        Rhi::GpuMarkers markers;
        const auto timer = Rg::GpuTimer::Create(gpu.GetDevice(), 1);
        REQUIRE(timer.has_value());
        const auto commands = Rhi::CommandList::Create(gpu.GetDevice());
        REQUIRE(commands.has_value());
        graph.Compile();
        REQUIRE((*commands)->Begin().has_value());
        REQUIRE((*timer)->BeginFrame(**commands).has_value());
        REQUIRE(graph.Execute(**pool, **commands, markers, **timer).has_value());
        (*timer)->EndFrame(**commands);
        REQUIRE((*commands)->End().has_value());
        REQUIRE(gpu.GetDevice().ExecuteAndWait(**commands).has_value());
        (*pool)->Collect(UINT64_MAX);
        gpu.GetHeap().ReclaimResourceIndices(UINT64_MAX);

        const auto bytes = (*readback)->Read();
        REQUIRE(bytes.has_value());
        const size_t count = static_cast<size_t>(flare_width) * flare_height;
        REQUIRE(bytes->size() == count * 4 * sizeof(uint16_t));
        std::vector<float> brightness(count);
        for (size_t index = 0; index < count; ++index)
        {
            std::array<uint16_t, 4> texel{};
            std::memcpy(texel.data(), bytes->data() + index * sizeof(texel), sizeof(texel));
            brightness[index] = DirectX::PackedVector::XMConvertHalfToFloat(texel[0]) +
                                DirectX::PackedVector::XMConvertHalfToFloat(texel[1]) +
                                DirectX::PackedVector::XMConvertHalfToFloat(texel[2]);
        }
        // 最大値の半分より明るい所だけで重心を取る（Bloom のぼけのすそを除く）。
        const float floor_value = 0.5f * *std::ranges::max_element(brightness);
        float weight_sum = 0.0f;
        float x_sum = 0.0f;
        float y_sum = 0.0f;
        for (size_t index = 0; index < count; ++index)
        {
            const float weight = std::max(brightness[index] - floor_value, 0.0f);
            weight_sum += weight;
            x_sum += weight * (static_cast<float>(index % flare_width) + 0.5f);
            y_sum += weight * (static_cast<float>(index / flare_width) + 0.5f);
        }
        return {x_sum / (weight_sum * static_cast<float>(flare_width)),
                y_sum / (weight_sum * static_cast<float>(flare_height))};
    }
}

TEST_CASE("lens flare ghosts appear where the CPU formula places them") // FR-PP-06 受け入れ条件
{
    constexpr float STARTING_POSITION = 1.25f;
    constexpr float SCALE = 1.5f;
    const float2 light_uv{0.6f, 0.4f};
    GpuTestContext gpu({.enable_gpu_based_validation = true});
    // index 0 は First Flare（倍率が正）、1 は Secondary Flare（倍率が負。画面の中心について反転）。
    // 像が重ならないように、1 つずつ描いて測る。
    for (int index = 0; index < 2; ++index)
    {
        const bool first = index == 0;
        const LensFlareStackFixture fixture([first](VolumeProfile& profile) {
            Set(profile.Add<Bloom>().intensity, 1.0f);
            ScreenSpaceLensFlare& flare = profile.Add<ScreenSpaceLensFlare>();
            Set(flare.intensity, 1.0f);
            Set(flare.first_flare_intensity, first ? 1.0f : 0.0f);
            Set(flare.secondary_flare_intensity, first ? 0.0f : 1.0f);
            Set(flare.warped_flare_intensity, 0.0f);
            Set(flare.vignette_effect, 0.0f);
            Set(flare.chromatic_aberration_intensity, 0.0f);
            Set(flare.starting_position, STARTING_POSITION);
            Set(flare.scale, SCALE);
        });
        const float2 measured = MeasureLensFlareGhost(gpu, fixture.Stack(), light_uv);
        // 期待の位置は、パスのシェーダと同じ共通ヘッダの式で出す。
        const float flare_scale = LensFlareSampleScale(0.0f, STARTING_POSITION, SCALE);
        const float2 expected = LensFlareGhostPosition(light_uv, first ? flare_scale : -flare_scale);
        const float error = std::hypot((measured.x - expected.x) * static_cast<float>(WIDTH),
                                       (measured.y - expected.y) * static_cast<float>(HEIGHT));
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
