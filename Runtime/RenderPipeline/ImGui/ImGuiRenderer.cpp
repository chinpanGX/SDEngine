#include "pch.h"

#include "RenderPipeline/ImGui/ImGuiRenderer.h"

#include <array>
#include <cstdlib>
#include <cstring>

#include <imgui.h>

#include "Asset/TextureImage.h"
#include "Core/AllocationCounting.h"
#include "Core/Assert.h"
#include "Core/Log.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Samplers.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderHardwareInterface/UploadRingBuffer.h"
#include "RenderPipeline/TextureUploader.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        namespace Rhi = RenderHardwareInterface;

        // ImGui の確保も、operator new と同じ区間で数える（NFR-11）。
        void* AllocateCounted(size_t size, void*)
        {
            AllocationCounting::RecordAllocation();
            return std::malloc(size);
        }

        void FreeCounted(void* pointer, void*)
        {
            std::free(pointer);
        }

        // ImGui.hlsl のルート定数の並び（24 個の 32 ビット値）。
        struct ImGuiConstants
        {
            uint32_t ring_index;
            uint32_t vertex_offset;
            uint32_t index_offset;
            uint32_t texture_index;
            uint32_t sampler_index;
            uint32_t first_index;
            uint32_t base_vertex;
            uint32_t unused;
            float scale[2];
            float translate[2];
            uint32_t padding[Rhi::RootSignature::CONSTANT_COUNT - 12];
        };
        static_assert(sizeof(ImGuiConstants) == Rhi::RootSignature::CONSTANT_COUNT * 4);
        static_assert(sizeof(ImDrawVert) == 20, "ImGui.hlsl は頂点を 20 バイトで読む");
        static_assert(sizeof(ImDrawIdx) == 2, "ImGui.hlsl はインデックスを 16 ビットで読む");

        // ImTextureData に持たせる、GPU のテクスチャ。
        struct BackendTexture
        {
            GpuTexture texture;
        };

        template <typename T> Result<T> Report(Result<T> result, std::string_view what)
        {
            if (!result)
            {
                LogError(std::format("{}: 0x{:08X}", what, static_cast<uint32_t>(result.error())));
            }
            return result;
        }
    }

    ImGuiRenderer::ImGuiRenderer(Rhi::DescriptorHeap& heap_, Rhi::FrameResources& frames_, TextureUploader& textures_)
        : heap(heap_), frames(frames_), textures(textures_)
    {
    }

    ImGuiRenderer::~ImGuiRenderer()
    {
        if (this->context == nullptr)
        {
            return;
        }
        ImGui::SetCurrentContext(this->context);
        // GPU のテクスチャを、GPU の完了を待つ列に入れる。
        for (ImTextureData* texture : ImGui::GetPlatformIO().Textures)
        {
            if (texture->BackendUserData != nullptr)
            {
                auto* backend = static_cast<BackendTexture*>(texture->BackendUserData);
                this->textures.Release(std::move(backend->texture));
                delete backend;
                texture->BackendUserData = nullptr;
            }
        }
        ImGui::DestroyContext(this->context);
        ImGui::SetCurrentContext(nullptr);
    }

    Result<std::unique_ptr<ImGuiRenderer>> ImGuiRenderer::Create(Rhi::Device& device, Rhi::DescriptorHeap& heap,
                                                                 Rhi::FrameResources& frames, TextureUploader& textures,
                                                                 Rhi::Format color_format)
    {
        std::unique_ptr<ImGuiRenderer> renderer(new ImGuiRenderer(heap, frames, textures));

        const auto directory = Report(Rhi::GetShaderDirectory(), "シェーダの場所を取得できない");
        if (!directory)
        {
            return std::unexpected(directory.error());
        }
        Rhi::ShaderCompiler compiler;
        const auto vertex = compiler.Compile(*directory / "ImGui.hlsl", "VSMain", Rhi::ShaderStage::Vertex);
        const auto pixel = compiler.Compile(*directory / "ImGui.hlsl", "PSMain", Rhi::ShaderStage::Pixel);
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
        options.double_sided = true;
        options.alpha_blend = true;
        auto pipeline =
            Report(Rhi::GraphicsPipelineState::Create(device, *renderer->root, *vertex, *pixel, color_format, options),
                   "ImGui 用の PSO を作れない");
        if (!pipeline)
        {
            return std::unexpected(pipeline.error());
        }
        renderer->pipeline = std::move(*pipeline);
        const auto ring_srv = Report(frames.GetUploadRing().GetOrCreateSrv(heap), "リングの SRV を作れない");
        if (!ring_srv)
        {
            return std::unexpected(ring_srv.error());
        }
        renderer->ring_srv_index = *ring_srv;

        // ImGui のコンテキスト。設定ファイルは読み書きしない。入力は受けない。
        IMGUI_CHECKVERSION();
        ImGui::SetAllocatorFunctions(AllocateCounted, FreeCounted);
        renderer->context = ImGui::CreateContext();
        ImGui::SetCurrentContext(renderer->context);
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
        io.BackendRendererName = "SDEngine";
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;
        // 最初のフォントが既定のフォントになる。アイコンのフォント（IconRenderer）は、これのあとに足す。
        io.Fonts->AddFontDefault();
        return renderer;
    }

    void ImGuiRenderer::BeginFrame(uint32_t width, uint32_t height, float delta_seconds)
    {
        ImGui::SetCurrentContext(this->context);
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = ImVec2(static_cast<float>(width), static_cast<float>(height));
        io.DeltaTime = delta_seconds;
        ImGui::NewFrame();
    }

    void ImGuiRenderer::UpdateTexture(ImTextureData& texture)
    {
        if (texture.Status == ImTextureStatus_WantCreate || texture.Status == ImTextureStatus_WantUpdates)
        {
            Check(texture.Format == ImTextureFormat_RGBA32, "ImGui のテクスチャが RGBA32 でない");
            // 更新は、全体を載せ直す（古いテクスチャは、GPU が使い終えてから解放される）。
            Asset::TextureImage image;
            image.format = Asset::TextureFormat::Rgba8Unorm;
            image.width = static_cast<uint32_t>(texture.Width);
            image.height = static_cast<uint32_t>(texture.Height);
            const auto* pixels = static_cast<const uint8_t*>(texture.GetPixels());
            image.mips.push_back(
                {.width = image.width,
                 .height = image.height,
                 .pixels = std::vector<uint8_t>(pixels, pixels + static_cast<size_t>(image.width) * image.height * 4)});
            auto uploaded = Report(this->textures.Upload(image), "ImGui のテクスチャを載せられない");
            if (!uploaded)
            {
                return;
            }
            auto* backend = static_cast<BackendTexture*>(texture.BackendUserData);
            if (backend == nullptr)
            {
                backend = new BackendTexture();
                texture.BackendUserData = backend;
            }
            else
            {
                this->textures.Release(std::move(backend->texture));
            }
            backend->texture = std::move(*uploaded);
            texture.SetTexID(static_cast<ImTextureID>(backend->texture.GetSrvIndex()));
            texture.SetStatus(ImTextureStatus_OK);
        }
        else if (texture.Status == ImTextureStatus_WantDestroy && texture.UnusedFrames > 0)
        {
            auto* backend = static_cast<BackendTexture*>(texture.BackendUserData);
            if (backend != nullptr)
            {
                this->textures.Release(std::move(backend->texture));
                delete backend;
            }
            texture.SetTexID(ImTextureID_Invalid);
            texture.BackendUserData = nullptr;
            texture.SetStatus(ImTextureStatus_Destroyed);
        }
    }

    void ImGuiRenderer::Render(Rhi::Texture& target)
    {
        ImGui::SetCurrentContext(this->context);
        ImGui::Render();
        const ImDrawData* draw_data = ImGui::GetDrawData();
        this->last_vertex_count = 0;
        this->last_draw_count = 0;
        if (draw_data == nullptr)
        {
            return;
        }
        // テクスチャの要求は、描画の前に処理する。
        if (draw_data->Textures != nullptr)
        {
            for (ImTextureData* texture : *draw_data->Textures)
            {
                if (texture->Status != ImTextureStatus_OK)
                {
                    this->UpdateTexture(*texture);
                }
            }
        }
        if (draw_data->TotalVtxCount == 0 || draw_data->DisplaySize.x <= 0.0f || draw_data->DisplaySize.y <= 0.0f)
        {
            return;
        }

        Rhi::CommandList& commands = this->frames.GetCommandList();
        commands.SetDescriptorHeaps(this->heap);
        commands.SetPipeline(*this->root, *this->pipeline, target);
        commands.SetViewportAndScissor(target.GetWidth(), target.GetHeight());

        const float display_left = draw_data->DisplayPos.x;
        const float display_top = draw_data->DisplayPos.y;
        const float scale_x = 2.0f / draw_data->DisplaySize.x;
        const float scale_y = -2.0f / draw_data->DisplaySize.y;
        const auto width = static_cast<float>(target.GetWidth());
        const auto height = static_cast<float>(target.GetHeight());

        for (const ImDrawList* list : draw_data->CmdLists)
        {
            const uint64_t vertex_bytes = static_cast<uint64_t>(list->VtxBuffer.Size) * sizeof(ImDrawVert);
            const uint64_t index_bytes = static_cast<uint64_t>(list->IdxBuffer.Size) * sizeof(ImDrawIdx);
            // 奇数個の 16 ビットのインデックスの最後は、4 バイト境目の読み込みで隣の 2 バイトも読むので、2 バイト足す。
            const auto vertices = this->frames.GetUploadRing().Allocate(vertex_bytes);
            const auto indices = this->frames.GetUploadRing().Allocate(index_bytes + 4);
            Check(vertices.has_value() && indices.has_value(), "ImGui の頂点をリングから取れない");
            Check(vertices->offset <= UINT32_MAX && indices->offset <= UINT32_MAX,
                  "リングのオフセットが 32 ビットに入らない");
            std::memcpy(vertices->data.data(), list->VtxBuffer.Data, vertex_bytes);
            std::memcpy(indices->data.data(), list->IdxBuffer.Data, index_bytes);
            this->last_vertex_count += static_cast<uint32_t>(list->VtxBuffer.Size);

            for (const ImDrawCmd& command : list->CmdBuffer)
            {
                if (command.UserCallback != nullptr)
                {
                    continue;
                }
                // 描く先からはみ出す部分を切って、シザー矩形にする。
                const float clip_left = std::max(command.ClipRect.x - display_left, 0.0f);
                const float clip_top = std::max(command.ClipRect.y - display_top, 0.0f);
                const float clip_right = std::min(command.ClipRect.z - display_left, width);
                const float clip_bottom = std::min(command.ClipRect.w - display_top, height);
                if (clip_right <= clip_left || clip_bottom <= clip_top)
                {
                    continue;
                }
                commands.SetScissor(static_cast<uint32_t>(clip_left), static_cast<uint32_t>(clip_top),
                                    static_cast<uint32_t>(clip_right), static_cast<uint32_t>(clip_bottom));
                const ImGuiConstants constants = {
                    .ring_index = this->ring_srv_index,
                    .vertex_offset = static_cast<uint32_t>(vertices->offset),
                    .index_offset = static_cast<uint32_t>(indices->offset),
                    .texture_index = static_cast<uint32_t>(command.GetTexID()),
                    .sampler_index = Rhi::LINEAR_WRAP_SAMPLER_INDEX,
                    .first_index = command.IdxOffset,
                    .base_vertex = command.VtxOffset,
                    .unused = 0,
                    .scale = {scale_x, scale_y},
                    .translate = {-1.0f - display_left * scale_x, 1.0f - display_top * scale_y},
                    .padding = {},
                };
                std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values;
                std::memcpy(values.data(), &constants, sizeof(constants));
                commands.SetRootConstants(std::span<const uint32_t>(values));
                commands.Draw(command.ElemCount);
                ++this->last_draw_count;
            }
        }
    }
}
