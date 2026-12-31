#include "pch.h"

#include "RenderPipeline/PostProcess/PostProcessViewState.h"

#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/GBuffer.h"
#include "RenderPipeline/PostProcess/BloomPass.h"
#include "RenderPipeline/PostProcess/DepthOfFieldPasses.h"
#include "RenderPipeline/PostProcess/MotionBlurPass.h"
#include "RenderPipeline/PostProcess/PaniniProjectionPass.h"
#include "RenderPipeline/PostProcess/ScreenSpaceLensFlarePass.h"
#include "RenderPipeline/PostProcess/UberPass.h"
#include "RenderPipeline/Upscale/TaauUpscaler.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    Result<std::unique_ptr<Rhi::GraphicsPipelineState>> MakeFullscreenPipeline(
        Rhi::Device& device, const Rhi::RootSignature& root, Rhi::ShaderCompiler& compiler,
        const std::filesystem::path& directory, const char* file, Rhi::Format format, const char* pixel_entry)
    {
        const auto path = directory / "PostProcess" / file;
        auto vertex = compiler.Compile(path, "VSMain", Rhi::ShaderStage::Vertex);
        auto pixel = compiler.Compile(path, pixel_entry, Rhi::ShaderStage::Pixel);
        if (!vertex || !pixel)
        {
            return std::unexpected(E_FAIL); // 詳細はコンパイラのログ
        }
        Rhi::GraphicsPipelineOptions options;
        options.double_sided = true; // フルスクリーンの三角形は、裏表を見ない
        return Rhi::GraphicsPipelineState::Create(device, root, *vertex, *pixel, format, options);
    }

    PostProcessViewState::PostProcessViewState() = default;
    PostProcessViewState::~PostProcessViewState() = default;

    Result<std::unique_ptr<PostProcessViewState>> PostProcessViewState::Create(
        Rhi::Device& device, Rhi::DescriptorHeap& heap, const Rhi::RootSignature& root, Rhi::ShaderCompiler& compiler,
        const std::filesystem::path& shader_directory, Rhi::Format output_format)
    {
        std::unique_ptr<PostProcessViewState> state(new PostProcessViewState());
        state->heap = &heap;
        state->root = &root;
        auto lut = ColorGradingLut::Create(device, heap, root, compiler, shader_directory);
        if (!lut)
        {
            return std::unexpected(lut.error());
        }
        state->lut = std::move(*lut);
        auto exposure_state = ExposureState::Create(device, heap, root);
        if (!exposure_state)
        {
            return std::unexpected(exposure_state.error());
        }
        state->exposure_state = std::move(*exposure_state);
        auto uber = MakeFullscreenPipeline(device, root, compiler, shader_directory, "Uber.hlsl", UBER_OUTPUT_FORMAT);
        if (!uber)
        {
            return std::unexpected(uber.error());
        }
        state->uber = std::move(*uber);
        auto final_pass = MakeFullscreenPipeline(device, root, compiler, shader_directory, "Final.hlsl", output_format);
        if (!final_pass)
        {
            return std::unexpected(final_pass.error());
        }
        state->final_pass = std::move(*final_pass);
        auto final_fxaa_input =
            MakeFullscreenPipeline(device, root, compiler, shader_directory, "Final.hlsl", UBER_OUTPUT_FORMAT);
        if (!final_fxaa_input)
        {
            return std::unexpected(final_fxaa_input.error());
        }
        state->final_fxaa_input = std::move(*final_fxaa_input);
        auto final_fxaa =
            MakeFullscreenPipeline(device, root, compiler, shader_directory, "FinalFxaa.hlsl", output_format);
        if (!final_fxaa)
        {
            return std::unexpected(final_fxaa.error());
        }
        state->final_fxaa = std::move(*final_fxaa);
        auto final_fxaa_ui_target =
            MakeFullscreenPipeline(device, root, compiler, shader_directory, "FinalFxaa.hlsl", UBER_OUTPUT_FORMAT);
        if (!final_fxaa_ui_target)
        {
            return std::unexpected(final_fxaa_ui_target.error());
        }
        state->final_fxaa_ui_target = std::move(*final_fxaa_ui_target);
        auto color_lookup =
            MakeFullscreenPipeline(device, root, compiler, shader_directory, "ColorLookup.hlsl", UBER_OUTPUT_FORMAT);
        if (!color_lookup)
        {
            return std::unexpected(color_lookup.error());
        }
        state->color_lookup = std::move(*color_lookup);
        {
            const auto path = shader_directory / "PostProcess" / "BackgroundExposure.hlsl";
            const auto vertex = compiler.Compile(path, "VSMain", Rhi::ShaderStage::Vertex);
            const auto pixel = compiler.Compile(path, "PSMain", Rhi::ShaderStage::Pixel);
            if (!vertex || !pixel)
            {
                return std::unexpected(E_FAIL); // 詳細はコンパイラのログ
            }
            Rhi::GraphicsPipelineOptions options;
            options.double_sided = true; // フルスクリーンの三角形は、裏表を見ない
            options.destination_alpha_additive = true;
            auto background_exposure =
                Rhi::GraphicsPipelineState::Create(device, root, *vertex, *pixel, SCENE_COLOR_FORMAT, options);
            if (!background_exposure)
            {
                return std::unexpected(background_exposure.error());
            }
            state->background_exposure = std::move(*background_exposure);
        }
        if (auto flare = CreateScreenSpaceLensFlarePipelines(device, root, compiler, shader_directory, *state); !flare)
        {
            return std::unexpected(flare.error());
        }
        if (auto bloom = CreateBloomPipelines(device, root, compiler, shader_directory, *state); !bloom)
        {
            return std::unexpected(bloom.error());
        }
        state->device = &device;
        if (auto created = CreateDepthOfFieldPipelines(device, root, compiler, shader_directory, *state); !created)
        {
            return std::unexpected(created.error());
        }
        if (auto created = CreateMotionBlurPipeline(device, root, compiler, shader_directory, *state); !created)
        {
            return std::unexpected(created.error());
        }
        if (auto created = CreatePaniniProjectionPipeline(device, root, compiler, shader_directory, *state); !created)
        {
            return std::unexpected(created.error());
        }
        if (auto taa = CreateTemporalAntiAliasingPipeline(device, root, compiler, shader_directory, *state); !taa)
        {
            return std::unexpected(taa.error());
        }
        auto taau = TaauUpscaler::Create(device, root, compiler, shader_directory);
        if (!taau)
        {
            return std::unexpected(taau.error());
        }
        state->upscaler = std::move(*taau);
        return state;
    }

    OutputEncoding GetOutputEncoding(RenderHardwareInterface::Format output_format) noexcept
    {
        switch (output_format)
        {
        case RenderHardwareInterface::Format::Rgba8Unorm:
            return OutputEncoding::Srgb;
        case RenderHardwareInterface::Format::Rgb10A2Unorm:
            return OutputEncoding::Pq;
        case RenderHardwareInterface::Format::Rgba16Float:
            return OutputEncoding::ScRgb;
        default:
            return OutputEncoding::None;
        }
    }
}
