#include "pch.h"
#include "RenderPipeline/UI/GlyphAtlasCache.h"

#include <algorithm>

namespace SDEngine::RenderPipeline
{
    GlyphAtlasCache::GlyphAtlasCache(uint32_t capacity) : cells(capacity)
    {
    }

    bool GlyphAtlasCache::Request(const Asset::GlyphKey& key)
    {
        const auto found = this->cell_of.find(key);
        if (found != this->cell_of.end())
        {
            Cell& cell = this->cells[found->second];
            if (cell.last_used_frame == this->frame)
            {
                return false;
            }
            cell.last_used_frame = this->frame;
        }
        else
        {
            if (std::ranges::find(this->missing, key) != this->missing.end())
            {
                return false;
            }
            this->missing.push_back(key);
        }
        this->requested.push_back(key);
        return true;
    }

    std::optional<uint32_t> GlyphAtlasCache::TakeCell()
    {
        std::optional<uint32_t> oldest;
        for (uint32_t index = 0; index < this->cells.size(); ++index)
        {
            const Cell& cell = this->cells[index];
            if (cell.state == CellState::Free)
            {
                return index;
            }
            if (cell.state == CellState::Pending || cell.last_used_frame == this->frame)
            {
                continue;
            }
            if (!oldest || cell.last_used_frame < this->cells[*oldest].last_used_frame)
            {
                oldest = index;
            }
        }
        if (oldest)
        {
            this->cell_of.erase(this->cells[*oldest].key);
        }
        return oldest;
    }

    std::span<const GlyphAtlasCache::Assignment> GlyphAtlasCache::Assign()
    {
        this->assigned.clear();
        this->has_overflow = false;
        for (uint32_t index = 0; index < this->requested.size(); ++index)
        {
            const Asset::GlyphKey& key = this->requested[index];
            if (this->cell_of.contains(key))
            {
                continue;
            }
            const std::optional<uint32_t> taken = this->TakeCell();
            if (!taken)
            {
                this->has_overflow = true;
                continue;
            }
            this->cells[*taken] = {.key = key, .last_used_frame = this->frame, .state = CellState::Pending};
            this->cell_of.emplace(key, *taken);
            this->assigned.push_back(
                {.key = key, .cell = *taken, .generation = this->generation, .request_index = index});
        }
        return this->assigned;
    }

    bool GlyphAtlasCache::Complete(const Assignment& assignment, bool has_shape)
    {
        if (assignment.generation != this->generation)
        {
            return false;
        }
        this->cells[assignment.cell].state = has_shape ? CellState::Ready : CellState::Shapeless;
        return true;
    }

    std::optional<uint32_t> GlyphAtlasCache::Find(const Asset::GlyphKey& key) const
    {
        const auto found = this->cell_of.find(key);
        if (found == this->cell_of.end() || this->cells[found->second].state != CellState::Ready)
        {
            return std::nullopt;
        }
        return found->second;
    }

    bool GlyphAtlasCache::HasOverflow() const noexcept
    {
        return this->has_overflow;
    }

    void GlyphAtlasCache::EndFrame()
    {
        this->requested.clear();
        this->missing.clear();
        ++this->frame;
    }

    void GlyphAtlasCache::Clear()
    {
        std::ranges::fill(this->cells, Cell{});
        this->cell_of.clear();
        // マスが無くなったので、このフレームの字は、どれも「マスの無い字」になる。
        this->missing = this->requested;
        ++this->generation;
        this->has_overflow = false;
    }
}
