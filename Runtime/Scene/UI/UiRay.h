#pragma once

#include <optional>

#include <DirectXMath.h>

#include "Core/Reflection/ValueTypes.h"
#include "Scene/UI/UiLayoutResult.h"

// Main Camera を通るレイと、World Space の UI の面との交点。どれもヒープを確保しない。
// 画面の点は、描画の解像度の px（左上が原点、Y が下）。レンズのゆがみの効果の分は直さない。
namespace SDEngine::Scene
{
    class Scene;

    struct UiRay
    {
        Vector3 origin;
        // 正規化しない。視点の奥行き（カメラの +Z）の成分が 1 になる長さ。
        Vector3 direction;
        // 当たりにする奥行きの範囲。カメラの near と far。
        float near_depth = 0.0f;
        float far_depth = 0.0f;
    };

    struct UiPlaneHit
    {
        // 要素の局所座標（pivot が原点）。
        Vector2 local;
        // カメラからの奥行き。
        float depth = 0.0f;
        // UI の表（-Z の側）から見ているか。
        bool is_front = false;
    };

    // Main Camera を通るレイ。Main Camera が無いか、画面の大きさが 0 なら空。画面の外の点でも値を返す。
    [[nodiscard]] std::optional<UiRay> ScreenToRay(Scene& scene, Vector2 screen_point);

    // ScreenToRay の逆。ワールドの点が出る画面の px。Main Camera が無い、画面の大きさが 0、
    // 奥行きが near から far の外、px が有限でないときは空。
    [[nodiscard]] std::optional<Vector2> WorldToScreen(Scene& scene, const Vector3& world_point);

    // 要素の面との交点。平行、つぶれた行列、奥行きが範囲の外なら空。
    [[nodiscard]] std::optional<UiPlaneHit> IntersectUiPlane(const UiLayoutResult& layout,
                                                             const DirectX::XMFLOAT4X4& canvas_to_world,
                                                             const UiRay& ray) noexcept;
}
