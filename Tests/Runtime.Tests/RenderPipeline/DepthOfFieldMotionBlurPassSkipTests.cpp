#include <algorithm>
#include <array>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Common/GpuTestContext.h"
#include "Core/Math.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/PostProcess/DepthOfFieldPasses.h"
#include "RenderPipeline/PostProcess/MotionBlurPass.h"
#include "RenderPipeline/PostProcess/Overrides/DepthOfField.h"
#include "RenderPipeline/PostProcess/Overrides/MotionBlur.h"
#include "RenderPipeline/PostProcess/Overrides/PaniniProjection.h"
#include "RenderPipeline/PostProcess/PaniniProjectionPass.h"
#include "RenderPipeline/PostProcess/PostProcessViewState.h"
#include "RenderPipeline/Volume/VolumeInput.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeStack.h"

// 被写界深度、モーションブラー、パニーニ投影が効いていないときに、パスが足されないことを確かめる。
// ぼけ方の絵そのものは画像テストで見る。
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
