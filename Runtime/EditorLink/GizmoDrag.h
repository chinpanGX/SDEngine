#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "Core/Math.h"
#include "EditorLink/GizmoTargets.h"
#include "EditorLink/Protocol/Envelope.h"
#include "EditorLink/Protocol/Messages.h"

namespace SDEngine::EditorLink
{
    // ギズモのドラッグと送信（GizmoController の部品。NFR-14）。
    // 対象（targets）、道具、送信の関数（空なら送らない）は、GizmoController が引数で渡す。
    struct GizmoDrag
    {
        using SendFunction = std::function<void(const Envelope&)>;

        // ドラッグを始める。対象の開始のローカル Transform を覚え、GizmoBegin を送る。
        void BeginDrag(Scene::Scene& scene, std::vector<GizmoTarget>& targets, const Matrix4x4& gizmo_start_matrix,
                       GizmoTool tool, GizmoSpace space, const SendFunction& send);
        // 開始のギズモから今のギズモ（gizmo_current）への変換を、対象に掛けて Scene に書く。
        void ApplyDrag(Scene::Scene& scene, std::vector<GizmoTarget>& targets, GizmoTool tool) const;
        // 値が変わっていれば GizmoUpdate、end なら GizmoEnd を送る。
        void SendState(std::vector<GizmoTarget>& targets, bool end, const SendFunction& send) const;
        // 開始の値に戻して GizmoCancel を送り、対象を空にする。
        void CancelDrag(Scene::Scene& scene, std::vector<GizmoTarget>& targets, const SendFunction& send);

        bool dragging = false;
        int32_t session = 0;
        Matrix4x4 gizmo_start;
        Matrix4x4 gizmo_start_inverse;
        Matrix4x4 gizmo_current;
    };
}
