#include "pch.h"

#include "RenderPipeline/DeferredPipelines.h"

#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderPipeline/GBuffer.h"
#include "RenderPipeline/Passes/DeferredPassData.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        namespace Rhi = RenderHardwareInterface;
    }

    Result<void> CreateDebugPipelines(Rhi::Device& device, DeferredPassData& data, Rhi::ShaderCompiler& compiler,
                                      const std::filesystem::path& directory, Rhi::Format output_format)
    {
        const auto debug_view = CompilePair(compiler, directory, "DebugView.hlsl");
        const auto debug_present = CompilePair(compiler, directory, "DebugView.hlsl", "VSMain", "PSPresent");
        const auto background_fill = CompilePair(compiler, directory, "DebugView.hlsl", "VSMain", "PSFill");
        const auto wireframe = CompilePair(compiler, directory, "Wireframe.hlsl");
        const auto motion_vector_debug = CompilePair(compiler, directory, "Debug/MotionVectors.hlsl");
        const auto taa_rejection_debug = CompilePair(compiler, directory, "Debug/TaaHistoryRejection.hlsl");
        const auto exposure_histogram_debug = CompilePair(compiler, directory, "Debug/ExposureHistogram.hlsl");
        if (!debug_view || !debug_present || !background_fill || !wireframe || !motion_vector_debug ||
            !taa_rejection_debug || !exposure_histogram_debug)
        {
            return std::unexpected(E_FAIL);
        }
        // フルスクリーンの三角形は、裏表を見ない。
        Rhi::GraphicsPipelineOptions fullscreen_options;
        fullscreen_options.double_sided = true;
        // デバッグ表示と Wireframe。
        auto debug_view_pso =
            Report(Rhi::GraphicsPipelineState::Create(device, *data.root, debug_view->vertex, debug_view->pixel,
                                                      DEBUG_VIEW_FORMAT, fullscreen_options),
                   "デバッグ表示の PSO を作れない");
        if (!debug_view_pso)
        {
            return std::unexpected(debug_view_pso.error());
        }
        data.debug_view_pso = std::move(*debug_view_pso);
        auto debug_present_pso =
            Report(Rhi::GraphicsPipelineState::Create(device, *data.root, debug_present->vertex, debug_present->pixel,
                                                      output_format, fullscreen_options),
                   "デバッグ表示の出力の PSO を作れない");
        if (!debug_present_pso)
        {
            return std::unexpected(debug_present_pso.error());
        }
        data.debug_present = std::move(*debug_present_pso);
        // Post / TAA の確認表示。ヒストグラムは出力に半透明で重ねる。
        auto histogram_options = fullscreen_options;
        histogram_options.alpha_blend = true;
        auto motion_vector_debug_pso =
            Report(Rhi::GraphicsPipelineState::Create(device, *data.root, motion_vector_debug->vertex,
                                                      motion_vector_debug->pixel, output_format, fullscreen_options),
                   "Motion Vectors の表示の PSO を作れない");
        auto taa_rejection_debug_pso =
            Report(Rhi::GraphicsPipelineState::Create(device, *data.root, taa_rejection_debug->vertex,
                                                      taa_rejection_debug->pixel, output_format, fullscreen_options),
                   "TAA の棄却の表示の PSO を作れない");
        auto exposure_histogram_debug_pso = Report(
            Rhi::GraphicsPipelineState::Create(device, *data.root, exposure_histogram_debug->vertex,
                                               exposure_histogram_debug->pixel, output_format, histogram_options),
            "露出のヒストグラムの PSO を作れない");
        if (!motion_vector_debug_pso || !taa_rejection_debug_pso || !exposure_histogram_debug_pso)
        {
            return std::unexpected(E_FAIL);
        }
        data.motion_vector_debug = std::move(*motion_vector_debug_pso);
        data.taa_rejection_debug = std::move(*taa_rejection_debug_pso);
        data.exposure_histogram_debug = std::move(*exposure_histogram_debug_pso);
        auto background_fill_pso =
            Report(Rhi::GraphicsPipelineState::Create(device, *data.root, background_fill->vertex,
                                                      background_fill->pixel, output_format, fullscreen_options),
                   "背景の塗りつぶしの PSO を作れない");
        if (!background_fill_pso)
        {
            return std::unexpected(background_fill_pso.error());
        }
        data.background_fill = std::move(*background_fill_pso);
        Rhi::GraphicsPipelineOptions wireframe_options;
        wireframe_options.double_sided = true;
        wireframe_options.fill_mode = Rhi::FillMode::Wireframe;
        auto wireframe_pso =
            Report(Rhi::GraphicsPipelineState::Create(device, *data.root, wireframe->vertex, wireframe->pixel,
                                                      output_format, wireframe_options),
                   "Wireframe の PSO を作れない");
        if (!wireframe_pso)
        {
            return std::unexpected(wireframe_pso.error());
        }
        data.wireframe = std::move(*wireframe_pso);
        return {};
    }
}
