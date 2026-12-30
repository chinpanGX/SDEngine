#pragma once

#include <cstdint>
#include <optional>

#include "EditorLink/UiPicking.h"
#include "Core/Guid.h"
#include "Core/Input.h"
#include "Core/Math.h"
#include "EditorLink/GizmoDrag.h"
#include "EditorLink/Protocol/Messages.h"
#include "EditorLink/UiRectDrag.h"
#include "Scene/UI/RectTransform.h"
#include "Scene/UI/UiLayoutResult.h"

namespace SDEngine::RenderPipeline
{
    struct Camera;
}

namespace SDEngine::Scene
{
    class Scene;
}

namespace SDEngine::EditorLink
{
    // UI のつまみのドラッグの状態と送信（GizmoController の部品）。ImGuizmo は使わない。
    //
    // 入力（HandleInput）は状態を変えるだけで、Scene への書き込みと送信は、フレームに 1 回の Update で行う。
    // 押す、動かす、離すが 1 フレームに入っても、Released が Update まで残るので、開始と終了を 1 件ずつ送る。
    // 角と辺とアンカーの印は、押した時点でドラッグになる。内側は、クリックの選択と区別するために、
    // Picking::CLICK_TOLERANCE_PIXELS を超えて動いてからドラッグになる。
    struct UiHandleDrag
    {
        enum class Phase : uint8_t
        {
            Idle,
            // 内側を押して、まだドラッグになっていない。
            Pressed,
            Dragging,
            // 離したが、まだ終了を送っていない。
            Released,
        };

        // 入力 1 件。target は、つまみを出している UI（無ければ空）。クリックの選択（Picking）に渡さないなら true。
        [[nodiscard]] bool HandleInput(Scene::Scene& scene, const std::optional<Guid>& target, const InputEvent& event,
                                       const RenderPipeline::Camera& camera, uint32_t width, uint32_t height);
        // 1 フレームに 1 回。値を Scene に書き、GizmoBegin、GizmoUpdate、GizmoEnd、GizmoCancel を送る。
        // session は、ImGuizmo のドラッグと共有する連番。cancel なら、開始の値に戻す。
        void Update(Scene::Scene& scene, const RenderPipeline::Camera& camera, uint32_t width, uint32_t height,
                    bool cancel, int32_t& session, GizmoSpace space, const GizmoDrag::SendFunction& send);
        // Dragging か Released。
        [[nodiscard]] bool IsDragging() const noexcept
        {
            return this->phase == Phase::Dragging || this->phase == Phase::Released;
        }

        Phase phase = Phase::Idle;
        Guid target;
        UiHandle handle = UiHandle::None;
        // 押した点（ビューの px）。
        Float2 press;
        // 最後の点（ビューの px）。
        Float2 current;
        // 押した点の局所座標。押した時点のカメラと配置で求める。アンカーの印では親の、ほかでは要素の局所座標。
        Float2 press_local;
        // 押した時点の、根の Canvas の行列。離すまで使う（途中で Canvas が動いても、量が変わらないようにするため）。
        CanvasToWorld start_canvas_to_world;
        UiDragStart start;
        Scene::UiLayoutResult start_layout;
        std::optional<Scene::UiLayoutResult> start_parent_layout;
        Scene::RectTransform last_sent;
        // GizmoBegin を送ったか。
        bool begun = false;
        // 次の左の MouseUp を Picking に渡さない（取りやめたあとと、Released のあいだの押し）。
        bool swallow_release = false;

      private:
        void TrackPointer(const InputEvent& event);
    };
}
