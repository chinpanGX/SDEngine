#pragma once

#include <cstdint>

#include <DirectXMath.h>

#include "Core/Math.h"

// ギズモの部品（GizmoHitTest、GizmoTargets、GizmoDrag）が共有する行列の補助（NFR-14）。
// DirectX の型を使うので Core/Math.h には置かない。EditorLink の Gizmo*.cpp だけが include する。
namespace SDEngine::EditorLink
{
    // 長さがこれ以下のベクトルは、正規化せずに 0 にする。
    inline constexpr float NORMALIZE_EPSILON = 1e-12f;

    [[nodiscard]] DirectX::XMMATRIX Load(const Matrix4x4& matrix);
    [[nodiscard]] Matrix4x4 Store(DirectX::FXMMATRIX matrix);
    [[nodiscard]] Matrix4x4 Inverse(const Matrix4x4& matrix);
    [[nodiscard]] Matrix4x4 FromXm(const DirectX::XMFLOAT4X4& matrix);
    [[nodiscard]] Float3 Row(const Matrix4x4& matrix, int32_t row);
}
