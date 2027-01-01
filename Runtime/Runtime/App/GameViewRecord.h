#pragma once

#include "RenderPipeline/EditorOverlay/EditorOverlay.h"

namespace SDEngine::App
{
    // Game View に足す表示の指定。Scene View 用の表示（グリッド、アイコン、選択アウトライン、Volume と Collider
    // の線、音の範囲の線、粒の出る形の線）は、どれも描かない。 stats は、Stats を出さないとき nullptr。
    // imgui_client は、デバッグ表示を出しているときだけ渡す。
    [[nodiscard]] inline RenderPipeline::EditorOverlayOptions MakeGameOverlayOptions(
        const FrameStats* stats, RenderPipeline::IImGuiClient* imgui_client, bool has_content) noexcept
    {
        return {.draw_grid = false,
                .draw_icons = false,
                .draw_selection_outline = false,
                .draw_volumes = false,
                .draw_colliders = false,
                .draw_audio_ranges = false,
                .draw_particle_shapes = false,
                .stats = stats,
                .imgui_client = imgui_client,
                .draw_no_camera = !has_content};
    }
}
