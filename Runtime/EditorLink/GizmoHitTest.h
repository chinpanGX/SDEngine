#pragma once

#include <cstdint>

#include "EditorLink/GizmoController.h"

// ギズモの画面上の当たり判定（GizmoController の部品。NFR-14）。状態を持たない。
// ギズモの行列（gizmo）と、軸の向き（local_axes。GizmoController::UsesLocalAxes）は、窓口が渡す。
namespace SDEngine::EditorLink
{
    // GizmoController::ComputeScreenFactor の本体。
    [[nodiscard]] float ComputeGizmoScreenFactor(const RenderPipeline::Camera& camera, uint32_t width, uint32_t height,
                                                 const Float3& position);

    // GizmoController::GetScreenPoints の本体。width と height は 0 でないこと。
    [[nodiscard]] GizmoScreenPoints ComputeGizmoScreenPoints(const Matrix4x4& gizmo, bool local_axes,
                                                             const RenderPipeline::Camera& camera, uint32_t width,
                                                             uint32_t height);

    // GizmoController::IsOverHandle の本体。width と height は 0 でないこと。
    [[nodiscard]] bool IsOverGizmoHandle(const Matrix4x4& gizmo, GizmoTool tool, bool local_axes,
                                         const RenderPipeline::Camera& camera, uint32_t width, uint32_t height, float x,
                                         float y);
}
