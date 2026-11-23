#include "pch.h"

#include "RenderPipeline/Debug/DebugViewSettings.h"

namespace SDEngine::RenderPipeline
{
    DrawMode DebugViewSettings::GetDrawMode(int32_t view_id) const noexcept
    {
        const auto found = this->entries.find(view_id);
        return found == this->entries.end() ? DrawMode::Shaded : found->second.draw_mode;
    }

    DebugViewMode DebugViewSettings::GetDebugViewMode(int32_t view_id) const noexcept
    {
        const auto found = this->entries.find(view_id);
        return found == this->entries.end() ? DebugViewMode::None : found->second.debug_view_mode;
    }

    bool DebugViewSettings::SetDrawMode(int32_t view_id, DrawMode mode)
    {
        Entry& entry = this->entries[view_id];
        if (entry.draw_mode == mode)
        {
            return false;
        }
        entry.draw_mode = mode;
        ++this->revision;
        return true;
    }

    bool DebugViewSettings::SetDebugViewMode(int32_t view_id, DebugViewMode mode)
    {
        Entry& entry = this->entries[view_id];
        if (entry.debug_view_mode == mode)
        {
            return false;
        }
        entry.debug_view_mode = mode;
        ++this->revision;
        return true;
    }
}
