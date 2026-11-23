#include "pch.h"

#include "RenderPipeline/EditorOverlay/GridRenderer.h"

#include <array>
#include <cstring>

#include "Core/Assert.h"
#include "Core/Log.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/EditorOverlay/EditorOverlayColors.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        namespace Rhi = RenderHardwareInterface;

        // EditorGrid.hlsl のルート定数の並び（24 個の 32 ビット値）。
        struct GridConstants
        {
            Matrix4x4 view_projection;
            Float3 camera_position;
            float fade_distance;
            std::array<float, 4> line_color;
        };
        static_assert(sizeof(GridConstants) == Rhi::RootSignature::CONSTANT_COUNT * 4);

        template <typename T> Result<T> Report(Result<T> result, std::string_view what)
        {
            if (!result)
            {
                LogError(std::format("{}: 0x{:08X}", what, static_cast<uint32_t>(result.error())));
            }
            return result;
        }
    }

    GridRenderer::GridRenderer(Rhi::DescriptorHeap& heap_, Rhi::FrameResources& frames_, Rhi::Format color_format_)
        : heap(heap_), frames(frames_), color_format(color_format_)
    {
    }

    GridRenderer::~GridRenderer() = default;

    Result<std::unique_ptr<GridRenderer>> GridRenderer::Create(Rhi::Device& device, Rhi::DescriptorHeap& heap,
                                                               Rhi::FrameResources& frames, Rhi::Format color_format)
    {
        std::unique_ptr<GridRenderer> renderer(new GridRenderer(heap, frames, color_format));
        const auto directory = Report(Rhi::GetShaderDirectory(), "シェーダの場所を取得できない");
        if (!directory)
        {
            return std::unexpected(directory.error());
        }
        Rhi::ShaderCompiler compiler;
        const auto vertex = compiler.Compile(*directory / "EditorGrid.hlsl", "VSMain", Rhi::ShaderStage::Vertex);
        const auto pixel = compiler.Compile(*directory / "EditorGrid.hlsl", "PSMain", Rhi::ShaderStage::Pixel);
        if (!vertex || !pixel)
        {
            LogError(vertex ? pixel.error().message : vertex.error().message);
            return std::unexpected(E_FAIL);
        }
        auto root = Report(Rhi::RootSignature::Create(device), "ルートシグネチャを作れない");
        if (!root)
        {
            return std::unexpected(root.error());
        }
        renderer->root = std::move(*root);

        Rhi::GraphicsPipelineOptions options;
        options.depth_format = Rhi::Format::D32FloatS8X24Uint;
        options.depth_write = false;
        options.double_sided = true;
        options.alpha_blend = true;
        auto pipeline =
            Report(Rhi::GraphicsPipelineState::Create(device, *renderer->root, *vertex, *pixel, color_format, options),
                   "グリッド用の PSO を作れない");
        if (!pipeline)
        {
            return std::unexpected(pipeline.error());
        }
        renderer->pipeline = std::move(*pipeline);
        return renderer;
    }

    void GridRenderer::Render(const RenderScene& scene, Rhi::Texture& target, Rhi::Texture& depth)
    {
        Check(target.GetWidth() == depth.GetWidth() && target.GetHeight() == depth.GetHeight(),
              "描画先と深度の大きさが違う");
        if (!scene.camera)
        {
            return;
        }
        const Camera& camera = scene.camera->camera;
        const float aspect = static_cast<float>(target.GetWidth()) / static_cast<float>(target.GetHeight());
        const GridConstants constants = {.view_projection = camera.GetViewProjectionMatrix(aspect),
                                         .camera_position = camera.position,
                                         .fade_distance = FADE_DISTANCE,
                                         .line_color = ToTargetColor(GRID_COLOR, this->color_format)};
        std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values;
        std::memcpy(values.data(), &constants, sizeof(constants));

        Rhi::CommandList& commands = this->frames.GetCommandList();
        commands.SetDescriptorHeaps(this->heap);
        commands.SetPipeline(*this->root, *this->pipeline, target, depth);
        commands.SetViewportAndScissor(target.GetWidth(), target.GetHeight());
        commands.SetRootConstants(std::span<const uint32_t>(values));
        commands.Draw(6);
    }
}
