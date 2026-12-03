#include "pch.h"

#include "EditorLink/ViewOptions.h"

namespace SDEngine::EditorLink
{
    void ViewOptions::Apply(const SetViewOptions& message) noexcept
    {
        this->show_grid = message.gizmos.grid;
        this->show_icons = message.gizmos.icons;
        this->show_volume = message.gizmos.volume;
        this->show_stats = message.show_stats;
    }

    void ViewOptions::Apply(const SetViewOptions& message, RenderPipeline::DebugViewSettings& settings)
    {
        this->Apply(message);
        settings.SetDrawMode(message.view_id, message.render_mode.draw_mode);
        settings.SetDebugViewMode(message.view_id, message.render_mode.debug_view_mode);
    }

    RenderPipeline::EditorOverlayOptions MakeSceneOverlayOptions(const ViewOptions& view_options,
                                                                 const FrameStats& stats,
                                                                 RenderPipeline::IImGuiClient* imgui_client) noexcept
    {
        // Gizmos メニューの Grid、Icons、Volume と、ツールバーの Stats。オフなら描かない。
        return {.draw_grid = view_options.show_grid,
                .draw_icons = view_options.show_icons,
                .draw_volumes = view_options.show_volume,
                .stats = view_options.show_stats ? &stats : nullptr,
                .imgui_client = imgui_client};
    }
}
