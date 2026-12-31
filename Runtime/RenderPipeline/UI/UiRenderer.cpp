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
#include "RenderPipeline/GBuffer.h"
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
        const auto world_vertex =
            compiler.Compile(shader_directory / "UI.hlsl", "VSWorldMain", Rhi::ShaderStage::Vertex);
        if (!world_vertex)
        {
            LogError(world_vertex.error().message);
            return std::unexpected(E_FAIL);
        }
        // シーンの深度と比べて、手前の物に隠れた画素を描かない。深度は書かない（半透明のメッシュと同じ）。
        // 裏から見た Canvas も描くので、カリングはしない。
        Rhi::GraphicsPipelineOptions world_options = options;
        world_options.depth_format = DEPTH_FORMAT;
        world_options.depth_write = false;
        // Scene Color のアルファは、背景が残っている割合。重ねた分だけ減らす。
        world_options.attenuate_destination_alpha = true;
        auto world_pipeline =
            Rhi::GraphicsPipelineState::Create(device, root, *world_vertex, *pixel, SCENE_COLOR_FORMAT, world_options);
        auto world_text_pipeline = Rhi::GraphicsPipelineState::Create(device, root, *world_vertex, *text_pixel,
                                                                      SCENE_COLOR_FORMAT, world_options);
        if (!world_pipeline || !world_text_pipeline)
        {
            const HRESULT error = !world_pipeline ? world_pipeline.error() : world_text_pipeline.error();
            LogError(std::format("World Space の UI 用の PSO を作れない: 0x{:08X}", static_cast<uint32_t>(error)));
            return std::unexpected(error);
        }
        renderer->world_pipeline = std::move(*world_pipeline);
        renderer->world_text_pipeline = std::move(*world_text_pipeline);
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
        for (const std::vector<UiTextItem>* texts : {&list.texts, &list.world_texts})
        {
            for (const UiTextItem& item : *texts)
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

    bool UiRenderer::AppendItems(std::span<const UiDrawItem> order, std::span<const UiImageItem> images,
                                 std::span<const UiTextItem> texts, MaterialCache& materials,
                                 std::vector<Batch>& target, uint32_t first_batch, uint32_t max_vertex_count)
    {
        // 順番は入れ替えない。続く要素の画像（文字は、アトラス）が同じときだけ、まとめる。
        const auto add_batch = [this, &target, first_batch](uint32_t texture_index, bool is_text, uint32_t before) {
            const uint32_t added = static_cast<uint32_t>(this->vertices.size()) - before;
            if (added == 0)
            {
                return;
            }
            if (target.size() > first_batch && target.back().texture_index == texture_index &&
                target.back().is_text == is_text)
            {
                target.back().vertex_count += added;
            }
            else
            {
                target.push_back({.texture_index = texture_index,
                                  .is_text = is_text,
                                  .first_vertex = before,
                                  .vertex_count = added});
            }
        };
        for (const UiDrawItem& draw : order)
        {
            if (draw.kind == UiDrawKind::Text)
            {
                const UiTextItem& text = texts[draw.index];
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
                    if (this->vertices.size() > max_vertex_count)
                    {
                        this->vertices.resize(before);
                        is_full = true;
                        break;
                    }
                    add_batch(entry->srv_index, true, before);
                }
                if (is_full)
                {
                    return false;
                }
                continue;
            }
            const UiImageItem& item = images[draw.index];
            // 読めない画像は白が返り、情報は空になる。Color だけで塗る。
            const uint32_t texture_index = materials.LoadTexture(item.texture, true);
            const auto info = materials.GetTextureInfo(item.texture, true);
            const Float2 texture_size =
                info ? Float2{static_cast<float>(info->width), static_cast<float>(info->height)} : Float2{};
            const auto before = static_cast<uint32_t>(this->vertices.size());
            AppendUiImage(item, texture_size, this->vertices);
            if (this->vertices.size() > max_vertex_count)
            {
                this->vertices.resize(before);
                return false;
            }
            add_batch(texture_index, false, before);
        }
        return true;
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
        if (!this->AppendItems(list.order, list.images, list.texts, materials, this->batches, first_batch,
                               MAX_VERTEX_COUNT) &&
            !this->limit_warned)
        {
            this->limit_warned = true;
            LogWarning("UI",
                       std::format("UI の頂点が上限の {} を超えた。超えた要素から先は描かない", MAX_VERTEX_COUNT));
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

    uint32_t UiRenderer::PrepareWorldCanvases(const UiDrawList& list, MaterialCache& materials)
    {
        if (const uint64_t frame = this->frames.GetFrameFenceValue(); frame != this->world_frame)
        {
            this->world_frame = frame;
            this->world_batches.clear();
            this->world_canvases.clear();
        }
        const auto first_canvas = static_cast<uint32_t>(this->world_canvases.size());
        this->vertices.clear();
        bool is_full = false;
        for (const UiWorldCanvasItem& canvas : list.world_canvases)
        {
            WorldCanvasDraw draw{.pixel_to_world = canvas.pixel_to_world,
                                 .first_batch = static_cast<uint32_t>(this->world_batches.size())};
            const bool is_in_range = static_cast<uint64_t>(canvas.first) + canvas.count <= list.world_order.size();
            if (!is_full && is_in_range)
            {
                is_full = !this->AppendItems(std::span(list.world_order).subspan(canvas.first, canvas.count),
                                             list.world_images, list.world_texts, materials, this->world_batches,
                                             draw.first_batch, MAX_WORLD_VERTEX_COUNT);
            }
            draw.batch_count = static_cast<uint32_t>(this->world_batches.size()) - draw.first_batch;
            this->world_canvases.push_back(draw);
        }
        if (is_full && !this->world_limit_warned)
        {
            this->world_limit_warned = true;
            LogWarning("UI", std::format("World Space の UI の頂点が上限の {} を超えた。超えた要素から先は描かない",
                                         MAX_WORLD_VERTEX_COUNT));
        }
        if (this->vertices.empty())
        {
            return first_canvas;
        }
        const size_t bytes = this->vertices.size() * sizeof(UiVertex);
        const auto allocation = this->frames.GetUploadRing().Allocate(bytes);
        Check(allocation.has_value(), "World Space の UI の頂点をリングから取れない");
        Check(allocation->offset + bytes <= UINT32_MAX, "リングのオフセットが 32 ビットに入らない");
        std::memcpy(allocation->data.data(), this->vertices.data(), bytes);
        const auto canvas_count = static_cast<uint32_t>(this->world_canvases.size());
        for (uint32_t index = first_canvas; index < canvas_count; ++index)
        {
            this->world_canvases[index].ring_offset = static_cast<uint32_t>(allocation->offset);
        }
        return first_canvas;
    }

    bool UiRenderer::HasWorldDraws(uint32_t canvas) const noexcept
    {
        return canvas < this->world_canvases.size() && this->world_canvases[canvas].batch_count > 0;
    }

    void UiRenderer::DrawWorldCanvas(Rhi::CommandList& commands, uint32_t canvas, uint32_t frame_offset,
                                     Rhi::Texture& scene_color, Rhi::Texture& depth) const
    {
        Check(canvas < this->world_canvases.size(), "用意していない World Space の Canvas を描こうとした");
        const WorldCanvasDraw& draw = this->world_canvases[canvas];
        // 並びは画面の UI と同じ。行列の所に、px からワールドへの行列を入れる。カメラの行列は、シェーダーが
        // フレームの定数から読む（ジッターを、半透明のメッシュと同じにするため）。
        constexpr size_t FRAME_OFFSET_SLOT = 4 + sizeof(Matrix4x4) / sizeof(uint32_t);
        static_assert(FRAME_OFFSET_SLOT < Rhi::RootSignature::CONSTANT_COUNT);
        std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> constants{};
        constants[0] = this->ring_srv_index;
        constants[3] = Rhi::LINEAR_SAMPLER_INDEX;
        std::memcpy(&constants[4], &draw.pixel_to_world, sizeof(Matrix4x4));
        constants[FRAME_OFFSET_SLOT] = frame_offset;
        // 最初の描画で、必ず PSO を設定する。
        bool is_first = true;
        bool is_text = false;
        for (uint32_t index = 0; index < draw.batch_count; ++index)
        {
            const Batch& batch = this->world_batches[draw.first_batch + index];
            if (is_first || batch.is_text != is_text)
            {
                is_first = false;
                is_text = batch.is_text;
                commands.SetPipeline(this->root, is_text ? *this->world_text_pipeline : *this->world_pipeline,
                                     scene_color, depth);
            }
            constants[1] = draw.ring_offset + batch.first_vertex * static_cast<uint32_t>(sizeof(UiVertex));
            constants[2] = batch.texture_index;
            commands.SetRootConstants(std::span<const uint32_t>(constants));
            commands.Draw(batch.vertex_count);
        }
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
