#include "pch.h"

#include "RenderPipeline/DeferredPipelines.h"

#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/AerialPerspectiveLut.h"
#include "RenderPipeline/AtmosphereLuts.h"
#include "RenderPipeline/GBuffer.h"
#include "RenderPipeline/Passes/DeferredPassData.h"
#include "RenderPipeline/ScreenSpace/ContactShadowsPass.h"
#include "RenderPipeline/ScreenSpace/DepthPyramidPass.h"
#include "RenderPipeline/ScreenSpace/GtaoPass.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        namespace Rhi = RenderHardwareInterface;
    }

    Result<void> CreateAtmosphereResources(Rhi::Device& device, Rhi::DescriptorHeap& heap, DeferredPassData& data,
                                           Rhi::ShaderCompiler& compiler, const std::filesystem::path& directory)
    {
        // フルスクリーンの三角形は、裏表を見ない。
        Rhi::GraphicsPipelineOptions fullscreen_options;
        fullscreen_options.double_sided = true;
        const auto sky = CompilePair(compiler, directory, "Sky.hlsl");
        if (!sky)
        {
            return std::unexpected(E_FAIL);
        }
        auto sky_pso = Report(Rhi::GraphicsPipelineState::Create(device, *data.root, sky->vertex, sky->pixel,
                                                                 SCENE_COLOR_FORMAT, fullscreen_options),
                              "Sky の PSO を作れない");
        if (!sky_pso)
        {
            return std::unexpected(sky_pso.error());
        }
        data.sky = std::move(*sky_pso);
        auto luts =
            Report(AtmosphereLuts::Create(device, heap, *data.root, compiler, directory), "大気の LUT を作れない");
        if (!luts)
        {
            return std::unexpected(luts.error());
        }
        data.atmosphere_luts = std::move(*luts);
        // 空気遠近。LUT と、不透明へ重ねる PSO（Premultiplied Alpha）。
        auto aerial_lut = Report(AerialPerspectiveLut::Create(device, heap, *data.root, compiler, directory),
                                 "空気遠近の LUT を作れない");
        if (!aerial_lut)
        {
            return std::unexpected(aerial_lut.error());
        }
        data.aerial_perspective_lut = std::move(*aerial_lut);
        const auto aerial = CompilePair(compiler, directory, "AerialPerspective.hlsl");
        if (!aerial)
        {
            return std::unexpected(E_FAIL);
        }
        auto aerial_options = fullscreen_options;
        aerial_options.premultiplied_alpha = true;
        auto aerial_pso = Report(Rhi::GraphicsPipelineState::Create(device, *data.root, aerial->vertex, aerial->pixel,
                                                                    SCENE_COLOR_FORMAT, aerial_options),
                                 "空気遠近の PSO を作れない");
        if (!aerial_pso)
        {
            return std::unexpected(aerial_pso.error());
        }
        data.aerial_perspective = std::move(*aerial_pso);
        const auto particle_depth = CompilePair(compiler, directory, "ParticleDepth.hlsl");
        if (!particle_depth)
        {
            return std::unexpected(E_FAIL);
        }
        auto particle_depth_pso =
            Report(Rhi::GraphicsPipelineState::Create(device, *data.root, particle_depth->vertex, particle_depth->pixel,
                                                      Rhi::Format::R32Float, fullscreen_options),
                   "粒が読む深度を写す PSO を作れない");
        if (!particle_depth_pso)
        {
            return std::unexpected(particle_depth_pso.error());
        }
        data.particle_depth_copy = std::move(*particle_depth_pso);
        return {};
    }

    Result<void> CreateScreenSpacePipelines(Rhi::Device& device, DeferredPassData& data, Rhi::ShaderCompiler& compiler,
                                            const std::filesystem::path& directory)
    {
        auto depth_pyramid_pso = Report(CreateDepthPyramidPipeline(device, *data.root, compiler, directory),
                                        "深度のピラミッドの PSO を作れない");
        auto gtao_pso = Report(CreateGtaoPipeline(device, *data.root, compiler, directory), "GTAO の PSO を作れない");
        auto gtao_upsample_pso = Report(CreateGtaoUpsamplePipeline(device, *data.root, compiler, directory),
                                        "GTAO の upsample の PSO を作れない");
        auto ssr_pso = Report(CreateSsrPipeline(device, *data.root, compiler, directory), "SSR の PSO を作れない");
        auto ssr_composite_pso =
            Report(CreateSsrCompositePipeline(device, *data.root, compiler, directory), "SSR の合成の PSO を作れない");
        auto ssr_history_copy_pso = Report(CreateSsrHistoryCopyPipeline(device, *data.root, compiler, directory),
                                           "SSR の履歴のコピーの PSO を作れない");
        auto contact_shadows_pso = Report(CreateContactShadowsPipeline(device, *data.root, compiler, directory),
                                          "Contact Shadows の PSO を作れない");
        if (!depth_pyramid_pso || !gtao_pso || !gtao_upsample_pso || !ssr_pso || !ssr_composite_pso ||
            !ssr_history_copy_pso || !contact_shadows_pso)
        {
            return std::unexpected(E_FAIL);
        }
        data.contact_shadows = std::move(*contact_shadows_pso);
        data.contact_shadows_resources = {data.heap, data.root.get(), data.contact_shadows.get()};
        data.depth_pyramid = std::move(*depth_pyramid_pso);
        data.gtao = std::move(*gtao_pso);
        data.gtao_upsample = std::move(*gtao_upsample_pso);
        data.ssr = std::move(*ssr_pso);
        data.ssr_composite = std::move(*ssr_composite_pso);
        data.ssr_history_copy = std::move(*ssr_history_copy_pso);
        data.depth_pyramid_resources = {data.heap, data.root.get(), data.depth_pyramid.get()};
        data.gtao_resources = {data.heap, data.root.get(), data.gtao.get(), data.gtao_upsample.get(), &device};
        data.ssr_resources = {data.heap, data.root.get(), data.ssr.get(), data.ssr_composite.get(),
                              data.ssr_history_copy.get()};
        return {};
    }
}
