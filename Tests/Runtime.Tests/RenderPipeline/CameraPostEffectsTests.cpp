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

#include "RenderPipeline/PostProcess/DepthOfFieldPass.h"
#include "RenderPipeline/PostProcess/MotionBlurPass.h"
#include "RenderPipeline/PostProcess/Overrides/DepthOfField.h"
#include "RenderPipeline/PostProcess/Overrides/MotionBlur.h"
#include "RenderPipeline/PostProcess/Overrides/PaniniProjection.h"
#include "RenderPipeline/PostProcess/PaniniProjectionPass.h"
#include "Shaders/PostProcess/PaniniProjection.h"

// 被写界深度、モーションブラー、パニーニ投影。パニーニ投影は既知の点の動き先を CPU の式と比べ、3 つとも
// 効いていないときにパスが足されないことを確かめる。ぼけ方の絵そのものは画像テストで見る。
namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;
    using namespace SDEngine::Tests;
    namespace Rg = SDEngine::RenderGraph;
    namespace Rhi = SDEngine::RenderHardwareInterface;

    constexpr uint32_t WIDTH = 640;
    constexpr uint32_t HEIGHT = 360;
    constexpr float FOV_Y = 1.0471976f; // 60 度
    constexpr uint32_t MARKER_SIZE = 6;
    constexpr std::array<float, 4> MARKER_COLOR{50.0f, 50.0f, 50.0f, 1.0f};
    constexpr std::array<float, 4> BLACK{0.0f, 0.0f, 0.0f, 1.0f};
    // 印の中心（px）。中心、左右、上下、斜めに置く。
    constexpr std::array<std::array<uint32_t, 2>, 7> MARKERS{
        {{200, 180}, {440, 180}, {320, 100}, {320, 260}, {230, 120}, {420, 250}, {320, 180}}};

    // グローバルの Volume 1 つで VolumeStack を作る（ScreenSpaceLensFlareTests.cpp と同じ形）。
    class CameraEffectsStackFixture
    {
      public:
        explicit CameraEffectsStackFixture(const std::function<void(VolumeProfile&)>& configure)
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

    std::unique_ptr<PostProcessViewState> MakeState(GpuTestContext& gpu)
    {
        auto created = PostProcessViewState::Create(gpu.GetDevice(), gpu.GetHeap(), gpu.GetRootSignature(),
                                                    gpu.GetCompiler(), gpu.GetShaderPath(""), Rhi::Format::Rgba8Unorm);
        REQUIRE(created.has_value());
        (*created)->width = WIDTH;
        (*created)->height = HEIGHT;
        (*created)->camera_fov_y = FOV_Y;
        return std::move(*created);
    }

    // 元の画像の source_uv を読む出力の uv を、反復で求める（読む位置の式の逆）。
    float2 FindOutputUv(float2 source_uv, float2 extents, float scale, float distance)
    {
        float2 uv = source_uv;
        for (int i = 0; i < 50; ++i)
        {
            const float2 read = PaniniSourceUv(uv, extents, scale, distance);
            uv.x += source_uv.x - read.x;
            uv.y += source_uv.y - read.y;
        }
        return uv;
    }

    // 3 つの効果を PostProcessPass と同じ順で足したグラフの、パスの名前（間引かれたものも含む）。パスは実行しない。
    std::vector<std::string> BuildPassNames(GpuTestContext& gpu, const VolumeStack& stack)
    {
        const std::unique_ptr<PostProcessViewState> state = MakeState(gpu);
        Rg::RenderGraph graph;
        Rg::TextureHandle scene_color;
        Rg::TextureHandle depth;
        graph.AddPass(
            "Test Scene Color",
            [&scene_color, &depth](Rg::RenderGraphBuilder& builder) {
                scene_color = builder.Create("Scene Color",
                                             {.width = WIDTH, .height = HEIGHT, .format = Rhi::Format::Rgba16Float});
                depth = builder.Create("Scene Depth",
                                       {.width = WIDTH, .height = HEIGHT, .format = Rhi::Format::Rgba16Float});
                builder.Write(scene_color);
                builder.Write(depth);
                builder.AllowPassCulling(false);
            },
            [](Rg::RenderGraphContext&) {});
        state->background_depth = depth;
        Rg::TextureHandle color = AddDepthOfFieldPasses(graph, stack, *state, scene_color);
        color = AddMotionBlurPass(graph, stack, *state, color);
        color = AddPaniniProjectionPass(graph, stack, *state, color);
        graph.AddPass(
            "Test Sink",
            [color](Rg::RenderGraphBuilder& builder) {
                builder.Read(color);
                builder.AllowPassCulling(false);
            },
            [](Rg::RenderGraphContext&) {});
        graph.Compile();
        std::vector<std::string> names;
        for (const auto& pass : graph.CaptureSnapshot().passes)
        {
            names.emplace_back(pass.name);
        }
        return names;
    }

    bool HasPass(const std::vector<std::string>& names, std::string_view part)
    {
        return std::ranges::any_of(names,
                                   [part](const std::string& name) { return name.find(part) != std::string::npos; });
    }
}

TEST_CASE("panini projection moves known points where the CPU formula says")
{
    GpuTestContext gpu({.enable_gpu_based_validation = true});
    constexpr float DISTANCE = 1.0f;
    const CameraEffectsStackFixture fixture([](VolumeProfile& profile) {
        auto& panini = profile.Add<PaniniProjection>();
        Set(panini.distance, DISTANCE);
        Set(panini.crop_to_fit, 1.0f);
    });
    const std::unique_ptr<PostProcessViewState> state = MakeState(gpu);
    auto readback = Rhi::ReadbackBuffer::Create(gpu.GetDevice(), WIDTH, HEIGHT, Rhi::Format::Rgba16Float);
    REQUIRE(readback.has_value());

    Rg::RenderGraph graph;
    // 印の元になる 1 色のテクスチャ（作った直後の最初の操作はクリアにする）。
    Rg::TextureHandle marker;
    graph.AddPass(
        "Test Marker",
        [&marker](Rg::RenderGraphBuilder& builder) {
            marker = builder.Create("Test Marker", {.width = MARKER_SIZE,
                                                    .height = MARKER_SIZE,
                                                    .format = Rhi::Format::Rgba16Float,
                                                    .clear_color = {50.0f, 50.0f, 50.0f, 1.0f}});
            builder.Write(marker);
        },
        [&marker](Rg::RenderGraphContext& context) {
            context.GetCommandList().ClearRenderTarget(context.GetTexture(marker), MARKER_COLOR);
        });
    // 黒い Scene Color に印を描く。パニーニ投影の PSO を、変えない設定（距離 0、広がり 1、倍率 1）で使う。
    Rg::TextureHandle scene_color;
    PostProcessViewState* const s = state.get();
    graph.AddPass(
        "Test Scene Color",
        [&marker, &scene_color](Rg::RenderGraphBuilder& builder) {
            builder.Read(marker);
            scene_color =
                builder.Create("Scene Color", {.width = WIDTH, .height = HEIGHT, .format = Rhi::Format::Rgba16Float});
            builder.Write(scene_color);
            builder.AllowPassCulling(false);
        },
        [&marker, &scene_color, s](Rg::RenderGraphContext& context) {
            auto& commands = context.GetCommandList();
            commands.ClearRenderTarget(context.GetTexture(scene_color), BLACK);
            commands.SetDescriptorHeaps(*s->heap);
            commands.SetPipeline(*s->root, *s->panini_projection, context.GetTexture(scene_color));
            std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> constants = {};
            constants[0] = context.GetSrvIndex(marker);
            constants[1] = std::bit_cast<uint32_t>(1.0f);
            constants[2] = std::bit_cast<uint32_t>(1.0f);
            constants[3] = std::bit_cast<uint32_t>(1.0f);
            commands.SetRootConstants(std::span<const uint32_t>(constants));
            for (const auto& center : MARKERS)
            {
                commands.SetViewportAndScissorRect(center[0] - MARKER_SIZE / 2, center[1] - MARKER_SIZE / 2,
                                                   MARKER_SIZE, MARKER_SIZE);
                commands.Draw(3);
            }
        });
    const Rg::TextureHandle output = AddPaniniProjectionPass(graph, fixture.Stack(), *state, scene_color);
    Rhi::ReadbackBuffer* const target = readback->get();
    graph.AddPass(
        "Test Readback",
        [output](Rg::RenderGraphBuilder& builder) {
            builder.Read(output, Rg::Access::CopySource);
            builder.AllowPassCulling(false);
        },
        [output, target](Rg::RenderGraphContext& context) {
            context.GetCommandList().CopyTextureRegionToReadback(context.GetTexture(output), 0, 0, *target);
        });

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

    const auto brightness = [&bytes](int x, int y) {
        std::array<uint16_t, 4> texel{};
        const size_t index = static_cast<size_t>(y) * WIDTH + static_cast<size_t>(x);
        std::memcpy(texel.data(), bytes->data() + index * sizeof(texel), sizeof(texel));
        return DirectX::PackedVector::XMConvertHalfToFloat(texel[0]);
    };
    const float2 extents = PaniniViewExtents(FOV_Y, static_cast<float>(WIDTH) / static_cast<float>(HEIGHT));
    const float scale = std::clamp(PaniniCropScale(extents, DISTANCE), 0.0f, 1.0f);
    constexpr int WINDOW = 12;
    for (size_t i = 0; i < MARKERS.size(); ++i)
    {
        const float2 source_uv = {static_cast<float>(MARKERS[i][0]) / static_cast<float>(WIDTH),
                                  static_cast<float>(MARKERS[i][1]) / static_cast<float>(HEIGHT)};
        const float2 expected_uv = FindOutputUv(source_uv, extents, scale, DISTANCE);
        const double expected_x = static_cast<double>(expected_uv.x) * WIDTH;
        const double expected_y = static_cast<double>(expected_uv.y) * HEIGHT;
        // 期待する位置のまわりの明るさの重心（画素の中心は +0.5）。
        double sum = 0.0;
        double sum_x = 0.0;
        double sum_y = 0.0;
        const int center_x = static_cast<int>(expected_x);
        const int center_y = static_cast<int>(expected_y);
        for (int y = std::max(0, center_y - WINDOW); y <= std::min(static_cast<int>(HEIGHT) - 1, center_y + WINDOW);
             ++y)
        {
            for (int x = std::max(0, center_x - WINDOW); x <= std::min(static_cast<int>(WIDTH) - 1, center_x + WINDOW);
                 ++x)
            {
                const double value = brightness(x, y);
                sum += value;
                sum_x += value * (x + 0.5);
                sum_y += value * (y + 0.5);
            }
        }
        const double error = sum > 0.0 ? std::hypot(sum_x / sum - expected_x, sum_y / sum - expected_y) : std::nan("");
        MESSAGE(std::format("panini marker {}: {:.3f} px", i, error));
        CHECK(std::isfinite(error));
        CHECK(error < 2.0);
    }
    CHECK(gpu.GetDevice().GetDebugMessageCount() == 0);
}

TEST_CASE("depth of field, motion blur and panini are skipped when inactive")
{
    GpuTestContext gpu({.enable_gpu_based_validation = true});
    const CameraEffectsStackFixture off([](VolumeProfile& profile) {
        profile.Add<DepthOfField>();
        profile.Add<MotionBlur>();
        profile.Add<PaniniProjection>();
    });
    const std::vector<std::string> none = BuildPassNames(gpu, off.Stack());
    CHECK_FALSE(HasPass(none, "Depth Of Field"));
    CHECK_FALSE(HasPass(none, "Motion Blur"));
    CHECK_FALSE(HasPass(none, "Panini Projection"));

    const CameraEffectsStackFixture gaussian(
        [](VolumeProfile& profile) { Set(profile.Add<DepthOfField>().mode, DepthOfFieldMode::Gaussian); });
    const std::vector<std::string> gaussian_names = BuildPassNames(gpu, gaussian.Stack());
    CHECK(HasPass(gaussian_names, "Depth Of Field Gaussian Prefilter"));
    CHECK(HasPass(gaussian_names, "Depth Of Field Gaussian Composite"));
    CHECK_FALSE(HasPass(gaussian_names, "Bokeh"));
    CHECK_FALSE(HasPass(gaussian_names, "Motion Blur"));
    CHECK_FALSE(HasPass(gaussian_names, "Panini Projection"));

    const CameraEffectsStackFixture bokeh(
        [](VolumeProfile& profile) { Set(profile.Add<DepthOfField>().mode, DepthOfFieldMode::Bokeh); });
    const std::vector<std::string> bokeh_names = BuildPassNames(gpu, bokeh.Stack());
    CHECK(HasPass(bokeh_names, "Depth Of Field Bokeh Blur"));
    CHECK(HasPass(bokeh_names, "Depth Of Field Bokeh Composite"));
    CHECK_FALSE(HasPass(bokeh_names, "Gaussian"));

    const CameraEffectsStackFixture motion(
        [](VolumeProfile& profile) { Set(profile.Add<MotionBlur>().intensity, 0.5f); });
    const std::vector<std::string> motion_names = BuildPassNames(gpu, motion.Stack());
    CHECK(HasPass(motion_names, "Motion Blur"));
    CHECK_FALSE(HasPass(motion_names, "Depth Of Field"));
    CHECK_FALSE(HasPass(motion_names, "Panini Projection"));

    const CameraEffectsStackFixture panini(
        [](VolumeProfile& profile) { Set(profile.Add<PaniniProjection>().distance, 0.5f); });
    const std::vector<std::string> panini_names = BuildPassNames(gpu, panini.Stack());
    CHECK(HasPass(panini_names, "Panini Projection"));
    CHECK_FALSE(HasPass(panini_names, "Depth Of Field"));
    CHECK_FALSE(HasPass(panini_names, "Motion Blur"));

    CHECK(gpu.GetDevice().GetDebugMessageCount() == 0);
}
