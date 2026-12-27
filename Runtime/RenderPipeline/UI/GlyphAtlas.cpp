#include "pch.h"
#include "RenderPipeline/UI/GlyphAtlas.h"

#include <algorithm>
#include <condition_variable>
#include <cstring>
#include <exception>
#include <format>
#include <iterator>
#include <limits>
#include <mutex>
#include <new>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Core/Async.h"
#include "Core/Log.h"
#include "Core/TaskVoid.h"
#include "Core/TerminateHandler.h"
#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderHardwareInterface/UploadRingBuffer.h"
#include "RenderPipeline/UI/GlyphAtlasCache.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        namespace Rhi = RenderHardwareInterface;

        // テクスチャの置き場の揃えと、行の揃え（D3D12 の決まり）。
        constexpr uint64_t PLACEMENT_ALIGNMENT = 512;
        constexpr uint64_t PITCH_ALIGNMENT = 256;
        // 待たないフレームで受け取る結果の上限。1 フレームの転送が、リングを使い切らないようにする。
        constexpr uint32_t MAX_RESULTS_PER_FRAME = 256;
        constexpr std::string_view LOG_CATEGORY = "UI";

        struct GlyphResult
        {
            GlyphAtlasCache::Assignment assignment;
            Asset::GlyphSdf sdf;
            bool failed = false;
            std::string message;
        };

        // ワーカーとアトラスが共有する。アトラスを先に壊しても、ワーカーが壊れたものに触らないようにする。
        struct ResultQueue
        {
            std::mutex mutex;
            std::condition_variable changed;
            std::vector<GlyphResult> results;
        };

        [[nodiscard]] uint64_t AlignUp(uint64_t value, uint64_t alignment) noexcept
        {
            return (value + alignment - 1) / alignment * alignment;
        }

        [[nodiscard]] uint64_t GetRowPitch(const Asset::GlyphSdf& sdf) noexcept
        {
            return AlignUp(sdf.width, PITCH_ALIGNMENT);
        }

        [[nodiscard]] uint64_t GetUploadSize(const Asset::GlyphSdf& sdf) noexcept
        {
            return AlignUp(GetRowPitch(sdf) * sdf.height, PLACEMENT_ALIGNMENT);
        }

        void WriteRows(const Asset::GlyphSdf& sdf, std::byte* destination) noexcept
        {
            const uint64_t row_pitch = GetRowPitch(sdf);
            for (uint32_t y = 0; y < sdf.height; ++y)
            {
                std::memcpy(destination + row_pitch * y, sdf.pixels.data() + static_cast<size_t>(y) * sdf.width,
                            sdf.width);
            }
        }

        [[nodiscard]] GlyphResult MakeGlyph(const Asset::FontFace& font, const GlyphAtlasCache::Assignment& assignment)
        {
            GlyphResult result;
            result.assignment = assignment;
            try
            {
                const auto outline = Asset::LoadGlyphOutline(font, assignment.key.glyph_index);
                if (outline)
                {
                    result.sdf = Asset::CreateGlyphSdf(*outline);
                }
                else
                {
                    result.failed = true;
                    result.message = std::format("0x{:08X}", static_cast<uint32_t>(outline.error()));
                }
            }
            catch (const std::bad_alloc&)
            {
                // メモリ不足は回復できない。作れなかった字に変えずに、プロセスを終わらせる。
                throw;
            }
            catch (...)
            {
                // 結果を返さないと、そろうのを待つ側が止まる。握りつぶさずに、警告の文にして返す。
                result.failed = true;
                result.sdf = {};
                result.message = DescribeException(std::current_exception());
            }
            return result;
        }

        // 引数は、持ち主になる型で受ける。ワーカーに移ったあとは、呼んだ側が無くなっていてもよい。
        TaskVoid Generate(std::shared_ptr<ResultQueue> queue, std::shared_ptr<const Asset::FontFace> font,
                          GlyphAtlasCache::Assignment assignment)
        {
            co_await Async::SwitchToThreadPool();
            GlyphResult result = MakeGlyph(*font, assignment);
            {
                const std::scoped_lock lock(queue->mutex);
                queue->results.push_back(std::move(result));
            }
            queue->changed.notify_all();
        }
    }

    struct GlyphAtlas::State
    {
        struct Page
        {
            std::unique_ptr<Rhi::Texture> texture;
            // このフレームで写したので、シェーダで読む状態に戻す必要がある。
            bool is_copy_destination = false;
        };

        struct PendingBuffer
        {
            std::unique_ptr<Rhi::Buffer> buffer;
            uint64_t fence_value = 0;
        };

        State(Rhi::Device& device_in, Rhi::DescriptorHeap& heap_in, Rhi::FrameResources& frames_in,
              const GlyphAtlasOptions& options_in, uint32_t cells_per_side_in)
            : device(device_in), heap(heap_in), frames(frames_in), options(options_in),
              cells_per_side(cells_per_side_in), cells_per_page(cells_per_side_in * cells_per_side_in),
              cache(cells_per_side_in * cells_per_side_in * options_in.max_pages),
              entries(static_cast<size_t>(cells_per_side_in) * cells_per_side_in * options_in.max_pages),
              queue(std::make_shared<ResultQueue>())
        {
        }

        // 列の先頭から limit 個までを received に移す。block なら、1 つ来るまで待つ。
        void Take(bool block, uint32_t limit)
        {
            this->received.clear();
            std::unique_lock lock(this->queue->mutex);
            if (block)
            {
                this->queue->changed.wait(lock, [this] { return !this->queue->results.empty(); });
            }
            std::vector<GlyphResult>& results = this->queue->results;
            const auto count = static_cast<std::ptrdiff_t>(std::min<uint64_t>(limit, results.size()));
            if (count == 0)
            {
                return;
            }
            this->received.assign(std::make_move_iterator(results.begin()),
                                  std::make_move_iterator(results.begin() + count));
            results.erase(results.begin(), results.begin() + count);
        }

        // received の結果を記録し、形のある字を GPU に送る。
        [[nodiscard]] Result<void> Receive(bool use_ring)
        {
            this->uploads.clear();
            uint64_t total_bytes = 0;
            for (const GlyphResult& result : this->received)
            {
                const bool has_shape = !result.failed && result.sdf.width > 0 && result.sdf.height > 0;
                if (!this->cache.Complete(result.assignment, has_shape))
                {
                    continue;
                }
                --this->pending_count;
                if (result.failed)
                {
                    LogWarning(LOG_CATEGORY, std::format("字を作れなかった（フォント {}、字の番号 {}）: {}",
                                                         result.assignment.key.font_id,
                                                         result.assignment.key.glyph_index, result.message));
                }
                if (has_shape)
                {
                    this->uploads.push_back(&result);
                    total_bytes += GetUploadSize(result.sdf);
                }
            }
            if (this->uploads.empty())
            {
                return {};
            }

            // そろうまで待つときは字が多く、リングを使い切ると止まる。その場で作るバッファから送る。
            std::unique_ptr<Rhi::Buffer> buffer;
            if (!use_ring)
            {
                auto created =
                    Rhi::Buffer::Create(this->device, {.size_bytes = total_bytes, .heap = Rhi::BufferHeap::Upload});
                if (!created)
                {
                    return std::unexpected(created.error());
                }
                buffer = std::move(*created);
            }
            Rhi::CommandList& commands = this->frames.GetCommandList();
            Rhi::UploadRingBuffer& ring = this->frames.GetUploadRing();
            uint64_t offset = 0;
            for (const GlyphResult* result : this->uploads)
            {
                const Asset::GlyphSdf& sdf = result->sdf;
                const uint32_t cell = result->assignment.cell;
                Page& page = this->pages[cell / this->cells_per_page];
                const uint32_t cell_in_page = cell % this->cells_per_page;
                const uint32_t x = cell_in_page % this->cells_per_side * Asset::GlyphSdf::MAX_SIZE;
                const uint32_t y = cell_in_page / this->cells_per_side * Asset::GlyphSdf::MAX_SIZE;
                const Rhi::SubresourceFootprint footprint = {.offset = 0,
                                                             .width = sdf.width,
                                                             .height = sdf.height,
                                                             .row_pitch = static_cast<uint32_t>(GetRowPitch(sdf)),
                                                             .row_count = sdf.height,
                                                             .row_bytes = sdf.width};
                if (use_ring)
                {
                    const auto allocation = ring.Allocate(GetUploadSize(sdf), PLACEMENT_ALIGNMENT);
                    if (!allocation)
                    {
                        return std::unexpected(allocation.error());
                    }
                    WriteRows(sdf, allocation->data.data());
                    commands.CopyUploadToTexture(ring, *allocation, *page.texture, 0, footprint, x, y);
                }
                else
                {
                    WriteRows(sdf, buffer->Map().data() + offset);
                    commands.CopyBufferToTexture(*buffer, offset, *page.texture, 0, footprint, x, y);
                    offset += GetUploadSize(sdf);
                }
                page.is_copy_destination = true;
                this->entries[cell] = {.srv_index = page.texture->GetSrvIndex(),
                                       .x = x,
                                       .y = y,
                                       .width = sdf.width,
                                       .height = sdf.height,
                                       .texels_per_em = sdf.texels_per_em,
                                       .top_left = sdf.top_left};
            }
            if (buffer)
            {
                this->pending_buffers.push_back(
                    {.buffer = std::move(buffer), .fence_value = this->frames.GetFrameFenceValue()});
            }
            return {};
        }

        // マスの無い字にマスを割り当て、要るページを作ってから、生成を始める。
        [[nodiscard]] Result<void> StartMissing()
        {
            const std::span<const GlyphAtlasCache::Assignment> assignments = this->cache.Assign();
            if (this->cache.HasOverflow() && !this->has_warned_overflow)
            {
                this->has_warned_overflow = true;
                LogWarning(LOG_CATEGORY, std::format("字のアトラスがいっぱいで、入らない字は描かない（上限 {} 字）",
                                                     this->entries.size()));
            }
            for (const GlyphAtlasCache::Assignment& assignment : assignments)
            {
                while (this->pages.size() <= assignment.cell / this->cells_per_page)
                {
                    auto created = Rhi::Texture::Create(this->device, {.width = this->options.page_size,
                                                                       .height = this->options.page_size,
                                                                       .format = Rhi::Format::R8Unorm});
                    if (!created)
                    {
                        return std::unexpected(created.error());
                    }
                    const auto view = (*created)->CreateSrv(this->heap);
                    if (!view)
                    {
                        return std::unexpected(view.error());
                    }
                    this->pages.push_back({.texture = std::move(*created)});
                }
            }
            for (const GlyphAtlasCache::Assignment& assignment : assignments)
            {
                ++this->generated_count;
                ++this->pending_count;
                Generate(this->queue, this->frame_fonts[assignment.request_index], assignment).Forget();
            }
            return {};
        }

        [[nodiscard]] Result<void> Run(GlyphWait wait)
        {
            if (wait == GlyphWait::None)
            {
                this->Take(false, MAX_RESULTS_PER_FRAME);
                if (const auto received_result = this->Receive(true); !received_result)
                {
                    return received_result;
                }
            }
            if (const auto started = this->StartMissing(); !started)
            {
                return started;
            }
            if (wait == GlyphWait::All)
            {
                for (;;)
                {
                    this->Take(this->pending_count > 0, std::numeric_limits<uint32_t>::max());
                    if (this->received.empty())
                    {
                        break;
                    }
                    if (const auto received_result = this->Receive(false); !received_result)
                    {
                        return received_result;
                    }
                }
            }
            return {};
        }

        [[nodiscard]] Result<void> Update(GlyphWait wait)
        {
            const Result<void> result = this->Run(wait);
            for (Page& page : this->pages)
            {
                if (page.is_copy_destination)
                {
                    this->frames.GetCommandList().TransitionToShaderResource(*page.texture);
                    page.is_copy_destination = false;
                }
            }
            if (!result)
            {
                // どこで失敗しても、割り当てだけが残る字や、途中まで送った字を残さない。
                // 動いているワーカーの結果は、世代の違いで捨てる。
                this->DiscardGlyphs();
            }
            this->cache.EndFrame();
            this->frame_fonts.clear();
            const uint64_t completed = this->frames.GetCompletedFenceValue();
            std::erase_if(this->pending_buffers,
                          [completed](const PendingBuffer& entry) { return entry.fence_value <= completed; });
            return result;
        }

        void DiscardGlyphs()
        {
            this->cache.Clear();
            this->pending_count = 0;
        }

        Rhi::Device& device;
        Rhi::DescriptorHeap& heap;
        Rhi::FrameResources& frames;
        GlyphAtlasOptions options;
        uint32_t cells_per_side = 0;
        uint32_t cells_per_page = 0;
        GlyphAtlasCache cache;
        // マスの番号で引く。
        std::vector<GlyphAtlasEntry> entries;
        std::vector<Page> pages;
        // このフレームで Request した字のフォント。GlyphAtlasCache の request_index で引く。
        std::vector<std::shared_ptr<const Asset::FontFace>> frame_fonts;
        std::shared_ptr<ResultQueue> queue;
        std::vector<GlyphResult> received;
        std::vector<const GlyphResult*> uploads;
        std::vector<PendingBuffer> pending_buffers;
        // 生成を始めて、まだ結果を受け取っていない、今の世代の字の数。
        uint32_t pending_count = 0;
        uint32_t generated_count = 0;
        bool has_warned_overflow = false;
    };

    Result<std::unique_ptr<GlyphAtlas>> GlyphAtlas::Create(Rhi::Device& device, Rhi::DescriptorHeap& heap,
                                                           Rhi::FrameResources& frames,
                                                           const GlyphAtlasOptions& options)
    {
        const uint32_t cells_per_side = options.page_size / Asset::GlyphSdf::MAX_SIZE;
        if (cells_per_side == 0 || options.max_pages == 0)
        {
            return std::unexpected(E_INVALIDARG);
        }
        return std::unique_ptr<GlyphAtlas>(
            new GlyphAtlas(std::make_unique<State>(device, heap, frames, options, cells_per_side)));
    }

    GlyphAtlas::GlyphAtlas(std::unique_ptr<State> state_in) : state(std::move(state_in))
    {
    }

    GlyphAtlas::~GlyphAtlas()
    {
        for (const State::Page& page : this->state->pages)
        {
            this->state->heap.FreeResourceIndex(page.texture->GetSrvIndex(), this->state->frames.GetFrameFenceValue());
        }
    }

    void GlyphAtlas::Request(const std::shared_ptr<const Asset::FontFace>& font, uint32_t glyph_index)
    {
        if (font && this->state->cache.Request({.font_id = font->GetId(), .glyph_index = glyph_index}))
        {
            this->state->frame_fonts.push_back(font);
        }
    }

    Result<void> GlyphAtlas::Update(GlyphWait wait)
    {
        return this->state->Update(wait);
    }

    const GlyphAtlasEntry* GlyphAtlas::Find(const Asset::GlyphKey& key) const
    {
        const std::optional<uint32_t> cell = this->state->cache.Find(key);
        return cell ? &this->state->entries[*cell] : nullptr;
    }

    void GlyphAtlas::Clear()
    {
        this->state->DiscardGlyphs();
        this->state->has_warned_overflow = false;
    }

    uint32_t GlyphAtlas::GetGeneratedCount() const noexcept
    {
        return this->state->generated_count;
    }

    uint32_t GlyphAtlas::GetReadyCount() const
    {
        const std::scoped_lock lock(this->state->queue->mutex);
        return static_cast<uint32_t>(this->state->queue->results.size());
    }
}
