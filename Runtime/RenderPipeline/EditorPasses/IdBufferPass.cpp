#include "pch.h"

#include "RenderPipeline/EditorPasses/IdBufferPass.h"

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
#include "RenderPipeline/EditorOverlay/IconRenderer.h"
#include "RenderPipeline/EditorMeshRenderer.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        namespace Rhi = RenderHardwareInterface;

        // EditorId.hlsl のルート定数の並び（24 個の 32 ビット値）。
        struct IconConstants
        {
            float center[3];
            float half_width;
            float half_height;
            uint32_t entity_id;
            uint32_t unused[2];
            uint32_t padding[Rhi::RootSignature::CONSTANT_COUNT - 8];
        };
        static_assert(sizeof(IconConstants) == Rhi::RootSignature::CONSTANT_COUNT * 4);

        constexpr std::array<float, 4> ID_CLEAR_COLOR = {0.0f, 0.0f, 0.0f, 0.0f};
        // IconRenderer と同じ。視点からこれより近い点（ビュー空間の奥行き）は描かない。
        constexpr float MIN_DEPTH = 1e-4f;

        template <typename T> Result<T> Report(Result<T> result, std::string_view what)
        {
            if (!result)
            {
                LogError(std::format("{}: 0x{:08X}", what, static_cast<uint32_t>(result.error())));
            }
            return result;
        }
    }

    IdBufferPass::IdBufferPass(Rhi::Device& device_, Rhi::DescriptorHeap& heap_, Rhi::FrameResources& frames_)
        : device(device_), heap(heap_), frames(frames_)
    {
    }

    IdBufferPass::~IdBufferPass() = default;

    Result<std::unique_ptr<IdBufferPass>> IdBufferPass::Create(Rhi::Device& device, Rhi::DescriptorHeap& heap,
                                                               Rhi::FrameResources& frames)
    {
        std::unique_ptr<IdBufferPass> pass(new IdBufferPass(device, heap, frames));
        const auto directory = Report(Rhi::GetShaderDirectory(), "シェーダの場所を取得できない");
        if (!directory)
        {
            return std::unexpected(directory.error());
        }
        Rhi::ShaderCompiler compiler;
        const auto vertex = compiler.Compile(*directory / "EditorId.hlsl", "VSMain", Rhi::ShaderStage::Vertex);
        const auto pixel = compiler.Compile(*directory / "EditorId.hlsl", "PSMain", Rhi::ShaderStage::Pixel);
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
        options.depth_format = Rhi::Format::D32FloatS8X24Uint;
        auto pipeline = Report(
            Rhi::GraphicsPipelineState::Create(device, *pass->root, *vertex, *pixel, Rhi::Format::R32Uint, options),
            "ID バッファのアイコン用の PSO を作れない");
        if (!pipeline)
        {
            return std::unexpected(pipeline.error());
        }
        pass->icon_pipeline = std::move(*pipeline);
        return pass;
    }

    void IdBufferPass::Collect()
    {
        const uint64_t completed = this->frames.GetCompletedFenceValue();
        std::erase_if(this->pending_textures,
                      [completed](const PendingTexture& entry) { return entry.fence_value <= completed; });
    }

    bool IdBufferPass::EnsureTextures(uint32_t width, uint32_t height)
    {
        if (this->id_texture && this->id_texture->GetWidth() == width && this->id_texture->GetHeight() == height)
        {
            return true;
        }
        auto id =
            Report(Rhi::Texture::CreateRenderTarget(this->device, width, height, Rhi::Format::R32Uint, ID_CLEAR_COLOR),
                   "ID バッファを作れない");
        if (!id)
        {
            return false;
        }
        auto depth =
            Report(Rhi::Texture::CreateDepthStencil(this->device, width, height), "ID バッファの深度を作れない");
        if (!depth)
        {
            return false;
        }
        if (this->id_texture)
        {
            // 前のフレームのコマンドが使っているかもしれないので、GPU の完了まで待ってから解放する。
            this->pending_textures.push_back({.id = std::move(this->id_texture),
                                              .depth = std::move(this->depth_texture),
                                              .fence_value = this->frames.GetFrameFenceValue()});
        }
        this->id_texture = std::move(*id);
        this->depth_texture = std::move(*depth);
        return true;
    }

    bool IdBufferPass::ProjectToNdc(const RenderScene& scene, const Float3& world, uint32_t width, uint32_t height,
                                    Float3& ndc)
    {
        if (!scene.camera || width == 0 || height == 0)
        {
            return false;
        }
        const float aspect = static_cast<float>(width) / static_cast<float>(height);
        const Matrix4x4 view_projection = scene.camera->camera.GetViewProjectionMatrix(aspect);
        const auto& m = view_projection.m;
        // 行ベクトル: clip = (world, 1) * ViewProj。
        const float clip_x = world.x * m[0][0] + world.y * m[1][0] + world.z * m[2][0] + m[3][0];
        const float clip_y = world.x * m[0][1] + world.y * m[1][1] + world.z * m[2][1] + m[3][1];
        const float clip_z = world.x * m[0][2] + world.y * m[1][2] + world.z * m[2][2] + m[3][2];
        const float clip_w = world.x * m[0][3] + world.y * m[1][3] + world.z * m[2][3] + m[3][3];
        if (clip_w <= MIN_DEPTH)
        {
            return false;
        }
        ndc = {clip_x / clip_w, clip_y / clip_w, clip_z / clip_w};
        return true;
    }

    void IdBufferPass::DrawIcon(const RenderScene& scene, const Float3& position, uint32_t entity_index, uint32_t width,
                                uint32_t height)
    {
        Float3 ndc;
        if (entity_index == 0 || !ProjectToNdc(scene, position, width, height, ndc))
        {
            return;
        }
        IconConstants constants = {};
        constants.center[0] = ndc.x;
        constants.center[1] = ndc.y;
        constants.center[2] = ndc.z;
        // 四角の半分の大きさ（画素）を NDC にする（画面の幅が NDC の 2）。
        constants.half_width = IconRenderer::ICON_SIZE * 0.5f * 2.0f / static_cast<float>(width);
        constants.half_height = IconRenderer::ICON_SIZE * 0.5f * 2.0f / static_cast<float>(height);
        constants.entity_id = entity_index;
        std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values;
        std::memcpy(values.data(), &constants, sizeof(constants));
        Rhi::CommandList& commands = this->frames.GetCommandList();
        commands.SetRootConstants(std::span<const uint32_t>(values));
        commands.Draw(6);
    }

    bool IdBufferPass::Render(const RenderScene& scene, std::span<const GpuModel> models,
                              EditorMeshRenderer& mesh_renderer, uint32_t width, uint32_t height, bool draw_icons)
    {
        this->Collect();
        if (width == 0 || height == 0 || !this->EnsureTextures(width, height))
        {
            return false;
        }
        Rhi::CommandList& commands = this->frames.GetCommandList();
        commands.ClearRenderTarget(*this->id_texture, ID_CLEAR_COLOR);
        commands.ClearDepthStencil(*this->depth_texture);
        if (!scene.camera)
        {
            return true;
        }
        static_cast<void>(mesh_renderer.RenderIds(scene, models, *this->id_texture, *this->depth_texture));

        if (!draw_icons)
        {
            return true;
        }
        // アイコンの四角。メッシュと同じ深度で競う。
        commands.SetDescriptorHeaps(this->heap);
        commands.SetPipeline(*this->root, *this->icon_pipeline, *this->id_texture, *this->depth_texture);
        commands.SetViewportAndScissor(width, height);
        for (const RenderLight& light : scene.lights)
        {
            this->DrawIcon(scene, light.position, light.entity_index, width, height);
        }
        for (const RenderCameraEntry& entry : scene.cameras)
        {
            this->DrawIcon(scene, entry.position, entry.entity_index, width, height);
        }
        for (const VolumeInput& volume : scene.volumes)
        {
            this->DrawIcon(
                scene, {volume.local_to_world.m[3][0], volume.local_to_world.m[3][1], volume.local_to_world.m[3][2]},
                volume.entity_index, width, height);
        }
        return true;
    }
}
