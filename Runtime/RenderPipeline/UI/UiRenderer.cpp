#include "pch.h"

#include "RenderPipeline/UI/UiRenderer.h"

#include <array>
#include <bit>
#include <cstring>
#include <format>

#include "Core/Assert.h"
#include "Core/Log.h"
#include "RenderPipeline/Camera.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Samplers.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderHardwareInterface/UploadRingBuffer.h"
#include "RenderPipeline/MaterialCache.h"
#include "RenderPipeline/PostProcess/UberPass.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    UiRenderer::UiRenderer(Rhi::DescriptorHeap& heap_, Rhi::FrameResources& frames_, const Rhi::RootSignature& root_)
        : heap(heap_), frames(frames_), root(root_)
    {
    }

    UiRenderer::~UiRenderer() = default;

    Result<std::unique_ptr<UiRenderer>> UiRenderer::Create(Rhi::Device& device, Rhi::DescriptorHeap& heap,
                                                           Rhi::FrameResources& frames, const Rhi::RootSignature& root,
                                                           Rhi::ShaderCompiler& compiler,
                                                           const std::filesystem::path& shader_directory)
    {
        std::unique_ptr<UiRenderer> renderer(new UiRenderer(heap, frames, root));
        const auto vertex = compiler.Compile(shader_directory / "UI.hlsl", "VSMain", Rhi::ShaderStage::Vertex);
        const auto pixel = compiler.Compile(shader_directory / "UI.hlsl", "PSMain", Rhi::ShaderStage::Pixel);
        const auto text_pixel = compiler.Compile(shader_directory / "UI.hlsl", "PSText", Rhi::ShaderStage::Pixel);
        if (!vertex || !pixel || !text_pixel)
        {
            LogError(!vertex ? vertex.error().message : !pixel ? pixel.error().message : text_pixel.error().message);
            return std::unexpected(E_FAIL);
        }
        Rhi::GraphicsPipelineOptions options;
        // 裏返した四角（負の Scale、回転）も描く。
        options.double_sided = true;
        options.alpha_blend = true;
        auto pipeline = Rhi::GraphicsPipelineState::Create(device, root, *vertex, *pixel, UBER_OUTPUT_FORMAT, options);
        if (!pipeline)
        {
            LogError(std::format("UI 用の PSO を作れない: 0x{:08X}", static_cast<uint32_t>(pipeline.error())));
            return std::unexpected(pipeline.error());
        }
        renderer->pipeline = std::move(*pipeline);
        auto text_pipeline =
            Rhi::GraphicsPipelineState::Create(device, root, *vertex, *text_pixel, UBER_OUTPUT_FORMAT, options);
        if (!text_pipeline)
        {
            LogError(
                std::format("UI の文字用の PSO を作れない: 0x{:08X}", static_cast<uint32_t>(text_pipeline.error())));
            return std::unexpected(text_pipeline.error());
        }
        renderer->text_pipeline = std::move(*text_pipeline);
        const auto ring_srv = frames.GetUploadRing().GetOrCreateSrv(heap);
        if (!ring_srv)
        {
            LogError(std::format("リングの SRV を作れない: 0x{:08X}", static_cast<uint32_t>(ring_srv.error())));
            return std::unexpected(ring_srv.error());
        }
        renderer->ring_srv_index = *ring_srv;
        auto glyphs = GlyphAtlas::Create(device, heap, frames);
        if (!glyphs)
        {
            LogError(std::format("字のアトラスを作れない: 0x{:08X}", static_cast<uint32_t>(glyphs.error())));
            return std::unexpected(glyphs.error());
        }
        renderer->glyphs = std::move(*glyphs);
        return renderer;
    }

    Result<void> UiRenderer::PrepareGlyphs(const UiDrawList& list, GlyphWait wait)
    {
        for (const UiTextItem& item : list.texts)
        {
            if (!item.layout)
            {
                continue;
            }
            for (const Asset::PositionedGlyph& glyph : item.layout->glyphs)
            {
                if (glyph.font_index < item.layout->fonts.size())
                {
                    this->glyphs->Request(item.layout->fonts[glyph.font_index], glyph.glyph_index);
                }
            }
        }
        auto result = this->glyphs->Update(wait);
        if (!result && !this->glyph_error_logged)
        {
            this->glyph_error_logged = true;
            LogError(
                std::format("UI の字を用意できない。文字を描かない: 0x{:08X}", static_cast<uint32_t>(result.error())));
        }
        return result;
    }

    void UiRenderer::ClearGlyphs()
    {
        this->glyphs->Clear();
    }

    void UiRenderer::AddPass(RenderGraph::RenderGraph& graph, const UiDrawList& list, MaterialCache& materials,
                             RenderGraph::TextureHandle target, uint32_t width, uint32_t height,
                             const Matrix4x4* pixel_to_clip)
    {
        if (const uint64_t frame = this->frames.GetFrameFenceValue(); frame != this->batch_frame)
        {
            this->batch_frame = frame;
            this->batches.clear();
            this->pass_matrices.clear();
        }
        this->vertices.clear();
        const auto first_batch = static_cast<uint32_t>(this->batches.size());
        const auto warn_limit = [this] {
            if (!this->limit_warned)
            {
                this->limit_warned = true;
                LogWarning("UI",
                           std::format("UI の頂点が上限の {} を超えた。超えた要素から先は描かない", MAX_VERTEX_COUNT));
            }
        };
        // 順番は入れ替えない。続く要素の画像（文字は、アトラス）が同じときだけ、まとめる。
        const auto add_batch = [this, first_batch](uint32_t texture_index, bool is_text, uint32_t before) {
            const uint32_t added = static_cast<uint32_t>(this->vertices.size()) - before;
            if (added == 0)
            {
                return;
            }
            if (this->batches.size() > first_batch && this->batches.back().texture_index == texture_index &&
                this->batches.back().is_text == is_text)
            {
                this->batches.back().vertex_count += added;
            }
            else
            {
                this->batches.push_back({.texture_index = texture_index,
                                         .is_text = is_text,
                                         .first_vertex = before,
                                         .vertex_count = added});
            }
        };
        for (const UiDrawItem& draw : list.order)
        {
            if (draw.kind == UiDrawKind::Text)
            {
                const UiTextItem& text = list.texts[draw.index];
                if (!text.layout)
                {
                    continue;
                }
                bool is_full = false;
                for (const Asset::PositionedGlyph& glyph : text.layout->glyphs)
                {
                    if (glyph.font_index >= text.layout->fonts.size())
                    {
                        continue;
                    }
                    // まだ用意できていない字と、形の無い字（空白）は、このフレームは描かない。
                    const GlyphAtlasEntry* entry = this->glyphs->Find(
                        {.font_id = text.layout->fonts[glyph.font_index]->GetId(), .glyph_index = glyph.glyph_index});
                    if (entry == nullptr)
                    {
                        continue;
                    }
                    const auto before = static_cast<uint32_t>(this->vertices.size());
                    AppendUiGlyph(text, glyph, *entry, this->vertices);
                    // 切り取った字は、頂点が 6 より多くなる。足す前には数が分からないので、足したあとで比べて戻す。
                    if (this->vertices.size() > MAX_VERTEX_COUNT)
                    {
                        this->vertices.resize(before);
                        is_full = true;
                        break;
                    }
                    add_batch(entry->srv_index, true, before);
                }
                if (is_full)
                {
                    warn_limit();
                    break;
                }
                continue;
            }
            const UiImageItem& item = list.images[draw.index];
            // 読めない画像は白が返り、情報は空になる。Color だけで塗る。
            const uint32_t texture_index = materials.LoadTexture(item.texture, true);
            const auto info = materials.GetTextureInfo(item.texture, true);
            const Float2 texture_size =
                info ? Float2{static_cast<float>(info->width), static_cast<float>(info->height)} : Float2{};
            const auto before = static_cast<uint32_t>(this->vertices.size());
            AppendUiImage(item, texture_size, this->vertices);
            if (this->vertices.size() > MAX_VERTEX_COUNT)
            {
                this->vertices.resize(before);
                warn_limit();
                break;
            }
            add_batch(texture_index, false, before);
        }
        if (this->vertices.empty())
        {
            return;
        }
        const size_t bytes = this->vertices.size() * sizeof(UiVertex);
        const auto allocation = this->frames.GetUploadRing().Allocate(bytes);
        Check(allocation.has_value(), "UI の頂点をリングから取れない");
        Check(allocation->offset + bytes <= UINT32_MAX, "リングのオフセットが 32 ビットに入らない");
        std::memcpy(allocation->data.data(), this->vertices.data(), bytes);

        const auto ring_offset = static_cast<uint32_t>(allocation->offset);
        const auto batch_count = static_cast<uint32_t>(this->batches.size()) - first_batch;
        const auto matrix_index = static_cast<uint32_t>(this->pass_matrices.size());
        if (pixel_to_clip != nullptr)
        {
            this->pass_matrices.push_back(*pixel_to_clip);
        }
        else
        {
            // px（左上が原点、Y は下向き）から、クリップ空間へ。
            Matrix4x4 screen;
            screen.m[0][0] = 2.0f / static_cast<float>(width);
            screen.m[1][1] = -2.0f / static_cast<float>(height);
            screen.m[3][0] = -1.0f;
            screen.m[3][1] = 1.0f;
            this->pass_matrices.push_back(screen);
        }
        graph.AddPass(
            "UI", [target](RenderGraph::RenderGraphBuilder& builder) { builder.Write(target); },
            [this, target, first_batch, batch_count, ring_offset, width, height,
             matrix_index](RenderGraph::RenderGraphContext& context) {
                Rhi::CommandList& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(this->heap);
                auto& render_target = context.GetTexture(target);
                // 最初の描画で、必ず PSO を設定する。
                bool is_first = true;
                bool is_text = false;
                std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> constants{};
                constants[0] = this->ring_srv_index;
                constants[3] = Rhi::LINEAR_SAMPLER_INDEX;
                static_assert(4 + sizeof(Matrix4x4) / sizeof(uint32_t) <= Rhi::RootSignature::CONSTANT_COUNT);
                std::memcpy(&constants[4], &this->pass_matrices[matrix_index], sizeof(Matrix4x4));
                for (uint32_t index = 0; index < batch_count; ++index)
                {
                    const Batch& batch = this->batches[first_batch + index];
                    if (is_first || batch.is_text != is_text)
                    {
                        is_first = false;
                        is_text = batch.is_text;
                        commands.SetPipeline(this->root, is_text ? *this->text_pipeline : *this->pipeline,
                                             render_target);
                        commands.SetViewportAndScissor(width, height);
                    }
                    constants[1] = ring_offset + batch.first_vertex * static_cast<uint32_t>(sizeof(UiVertex));
                    constants[2] = batch.texture_index;
                    commands.SetRootConstants(std::span<const uint32_t>(constants));
                    commands.Draw(batch.vertex_count);
                }
            });
    }

    Matrix4x4 MakeUiBoardMatrix(const Camera& camera, uint32_t width, uint32_t height, uint32_t ui_height)
    {
        constexpr float BOARD_FAR_PLANE = 100000.0f;
        Camera board_camera = camera;
        board_camera.far_plane = BOARD_FAR_PLANE;
        // px は左上が原点で Y が下向き。板は左下が原点で Y が上向き。
        Matrix4x4 pixel_to_world;
        pixel_to_world.m[1][1] = -1.0f;
        pixel_to_world.m[3][1] = static_cast<float>(ui_height);
        const float aspect = height == 0 ? 1.0f : static_cast<float>(width) / static_cast<float>(height);
        return Multiply(pixel_to_world, board_camera.GetViewProjectionMatrix(aspect));
    }
}
