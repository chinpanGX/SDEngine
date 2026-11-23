#include "pch.h"

#include "RenderPipeline/EditorOverlay/SelectionOutlinePass.h"

#include <array>
#include <cstring>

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
#include "RenderPipeline/SimpleMeshRenderer.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        namespace Rhi = RenderHardwareInterface;

        // EditorOutline.hlsl のルート定数の並び（24 個の 32 ビット値）。
        struct OutlineConstants
        {
            uint32_t mask_index;
            uint32_t unused[3];
            std::array<float, 4> outline_color;
            uint32_t padding[Rhi::RootSignature::CONSTANT_COUNT - 8];
        };
        static_assert(sizeof(OutlineConstants) == Rhi::RootSignature::CONSTANT_COUNT * 4);

        constexpr std::array<float, 4> MASK_CLEAR_COLOR = {0.0f, 0.0f, 0.0f, 0.0f};

        template <typename T> Result<T> Report(Result<T> result, std::string_view what)
        {
            if (!result)
            {
                LogError(std::format("{}: 0x{:08X}", what, static_cast<uint32_t>(result.error())));
            }
            return result;
        }
    }

    SelectionOutlinePass::SelectionOutlinePass(Rhi::DescriptorHeap& heap_, Rhi::FrameResources& frames_,
                                               Rhi::Device& device_, Rhi::Format color_format_)
        : heap(heap_), frames(frames_), device(device_), color_format(color_format_)
    {
    }

    SelectionOutlinePass::~SelectionOutlinePass() = default;

    Result<std::unique_ptr<SelectionOutlinePass>> SelectionOutlinePass::Create(Rhi::Device& device,
                                                                               Rhi::DescriptorHeap& heap,
                                                                               Rhi::FrameResources& frames,
                                                                               Rhi::Format color_format)
    {
        std::unique_ptr<SelectionOutlinePass> pass(new SelectionOutlinePass(heap, frames, device, color_format));
        const auto directory = Report(Rhi::GetShaderDirectory(), "シェーダの場所を取得できない");
        if (!directory)
        {
            return std::unexpected(directory.error());
        }
        Rhi::ShaderCompiler compiler;
        const auto vertex = compiler.Compile(*directory / "EditorOutline.hlsl", "VSMain", Rhi::ShaderStage::Vertex);
        const auto pixel = compiler.Compile(*directory / "EditorOutline.hlsl", "PSMain", Rhi::ShaderStage::Pixel);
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
        pass->root = std::move(*root);
        Rhi::GraphicsPipelineOptions options;
        options.double_sided = true;
        auto pipeline =
            Report(Rhi::GraphicsPipelineState::Create(device, *pass->root, *vertex, *pixel, color_format, options),
                   "選択アウトライン用の PSO を作れない");
        if (!pipeline)
        {
            return std::unexpected(pipeline.error());
        }
        pass->pipeline = std::move(*pipeline);
        return pass;
    }

    void SelectionOutlinePass::Collect()
    {
        const uint64_t completed = this->frames.GetCompletedFenceValue();
        std::erase_if(this->pending_masks, [this, completed](PendingMask& entry) {
            if (entry.fence_value > completed)
            {
                return false;
            }
            this->heap.FreeResourceIndex(entry.srv_index, entry.fence_value);
            return true;
        });
        this->heap.ReclaimResourceIndices(completed);
    }

    bool SelectionOutlinePass::EnsureMask(uint32_t width, uint32_t height)
    {
        if (this->mask && this->mask->GetWidth() == width && this->mask->GetHeight() == height)
        {
            return true;
        }
        auto created = Report(
            Rhi::Texture::CreateRenderTarget(this->device, width, height, Rhi::Format::Rgba8Unorm, MASK_CLEAR_COLOR),
            "選択マスクを作れない");
        if (!created)
        {
            return false;
        }
        if (const auto srv = Report(created.value()->CreateSrv(this->heap), "選択マスクの SRV を作れない"); !srv)
        {
            return false;
        }
        if (this->mask)
        {
            // 前のフレームのコマンドが使っているかもしれないので、GPU の完了まで待ってから解放する。
            const Rhi::DescriptorIndex index = this->mask->GetSrvIndex();
            this->pending_masks.push_back({.texture = std::move(this->mask),
                                           .srv_index = index,
                                           .fence_value = this->frames.GetFrameFenceValue()});
        }
        this->mask = std::move(*created);
        return true;
    }

    bool SelectionOutlinePass::Render(const RenderScene& scene, std::span<const GpuModel> models,
                                      SimpleMeshRenderer& mesh_renderer, Rhi::Texture& target)
    {
        this->Collect();
        if (!scene.camera ||
            std::ranges::none_of(scene.meshes, [](const RenderMeshItem& item) { return item.selected; }))
        {
            return false;
        }
        if (!this->EnsureMask(target.GetWidth(), target.GetHeight()))
        {
            return false;
        }
        if (!mesh_renderer.RenderSelectionMask(scene, models, *this->mask))
        {
            return false;
        }

        Rhi::CommandList& commands = this->frames.GetCommandList();
        commands.TransitionToShaderResource(*this->mask);
        const OutlineConstants constants = {.mask_index = this->mask->GetSrvIndex(),
                                            .unused = {},
                                            .outline_color = ToTargetColor(SELECTION_OUTLINE_COLOR, this->color_format),
                                            .padding = {}};
        std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values;
        std::memcpy(values.data(), &constants, sizeof(constants));
        commands.SetDescriptorHeaps(this->heap);
        commands.SetPipeline(*this->root, *this->pipeline, target);
        commands.SetViewportAndScissor(target.GetWidth(), target.GetHeight());
        commands.SetRootConstants(std::span<const uint32_t>(values));
        commands.Draw(3);
        return true;
    }
}
