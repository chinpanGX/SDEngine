#include "pch.h"

#include "EditorLink/ViewOptions.h"

namespace SDEngine::EditorLink
{
    void ViewOptions::Apply(const SetViewOptions& message) noexcept
    {
        this->show_grid = message.gizmos.grid;
        this->show_icons = message.gizmos.icons;
        this->show_volume = message.gizmos.volume;
    }

    void ViewOptions::Apply(const SetViewOptions& message, RenderPipeline::DebugViewSettings& settings)
    {
        this->Apply(message);
        settings.SetDrawMode(message.view_id, message.render_mode.draw_mode);
        settings.SetDebugViewMode(message.view_id, message.render_mode.debug_view_mode);
    }
}
