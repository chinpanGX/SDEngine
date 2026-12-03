#pragma once

#include "EditorLink/Protocol/Messages.h"
#include "RenderPipeline/Debug/DebugViewSettings.h"
#include "RenderPipeline/EditorOverlay/EditorOverlay.h"

namespace SDEngine::EditorLink
{
    // ビューの表示の設定。SetViewOptions の Gizmos と Stats の値を持つ。Gizmos は既定オン、Stats は既定オフ。
    // ViewCameraService が持ち、毎フレーム、グリッドとアイコンの描画（EditorOverlayOptions）と ID
    // バッファのアイコンに渡す。 Volume の値は、Local Volume のギズモが見る。
    struct ViewOptions
    {
        bool show_grid = true;
        bool show_icons = true;
        bool show_volume = true;
        bool show_stats = false;

        // 本文の値で、Gizmos の設定を丸ごと置き換える。
        void Apply(const SetViewOptions& message) noexcept;

        // Gizmos に加えて、描画モードとデバッグ表示（renderMode）を、message.view_id
        // のビューの設定に入れる。 値が変わったかは settings.GetRevision() で分かる。
        void Apply(const SetViewOptions& message, RenderPipeline::DebugViewSettings& settings);
    };

    // Scene View の Editor Overlay の指定を作る。Stats は show_stats が true のときだけ渡す。
    RenderPipeline::EditorOverlayOptions MakeSceneOverlayOptions(const ViewOptions& view_options,
                                                                 const FrameStats& stats,
                                                                 RenderPipeline::IImGuiClient* imgui_client) noexcept;
}
