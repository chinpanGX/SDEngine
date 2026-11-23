#pragma once

#include "EditorLink/Protocol/Messages.h"
#include "RenderPipeline/Debug/DebugViewSettings.h"

namespace SDEngine::EditorLink
{
    // ビューの表示の設定（FR-SV-06）。SetViewOptions の Gizmos の値を持つ。既定はすべてオン。
    // ViewCameraService が持ち、毎フレーム、グリッドとアイコンの描画（EditorOverlayOptions）と ID
    // バッファのアイコンに渡す。 Volume の値は、Local Volume のギズモ（FR-SV-07）が見る。
    struct ViewOptions
    {
        bool show_grid = true;
        bool show_icons = true;
        bool show_volume = true;

        // 本文の値で、Gizmos の設定を丸ごと置き換える。
        void Apply(const SetViewOptions& message) noexcept;

        // Gizmos に加えて、描画モードとデバッグ表示（renderMode）を、message.view_id
        // のビューの設定に入れる（FR-SV-08）。 値が変わったかは settings.GetRevision() で分かる。
        void Apply(const SetViewOptions& message, RenderPipeline::DebugViewSettings& settings);
    };
}
