#pragma once

#include <array>
#include <optional>

#include <DirectXMath.h>

#include "Core/Reflection/ValueTypes.h"
#include "Scene/Entity.h"
#include "Scene/UI/UiLayoutResult.h"

namespace SDEngine::Scene
{
    class Scene;

    // World Space の Canvas を 3D 空間に置いた結果（ランタイム専用。保存しない）。
    // UiLayoutSystem が、根の World Space の Canvas にだけ付ける。
    struct UiWorldCanvas
    {
        static constexpr bool DIGEST_UNTRACKED = true;

        // Canvas の点（左下が原点、Y が上）からワールドへ。行ベクトル。
        DirectX::XMFLOAT4X4 canvas_to_world{1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
                                            0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
        // Rect Transform の Width と Height。
        Vector2 size;
        // 四角の中心のワールド座標。Sort Order が同じ Canvas を、カメラから遠い順に並べるために使う。
        Vector3 center;
    };

    // 要素の局所の点（原点は Pivot、UI の単位）のワールド座標。
    // canvas_to_world は、layout の属する根の Canvas の UiWorldCanvas の値。
    [[nodiscard]] Vector3 UiLocalToWorld(const UiLayoutResult& layout, const DirectX::XMFLOAT4X4& canvas_to_world,
                                         Vector2 local) noexcept;

    // 要素の四角の四隅のワールド座標。左下、左上、右上、右下の順。
    // canvas_to_world は、layout の属する根の Canvas の UiWorldCanvas の値。
    [[nodiscard]] std::array<Vector3, 4> ComputeUiWorldCorners(const UiLayoutResult& layout,
                                                               const DirectX::XMFLOAT4X4& canvas_to_world) noexcept;

    // layout の属する根の Canvas（UiLayoutResult::canvas）が UiWorldCanvas を持てば、その Canvas。
    // 画面の UI と、根が見つからないときは空。
    [[nodiscard]] std::optional<Entity> FindWorldCanvas(Scene& scene, const UiLayoutResult& layout);

    // layout の属する根の Canvas（UiLayoutResult::canvas）が UiWorldCanvas を持つか。根が見つからなければ偽。
    // 真の要素の UiLayoutResult::world は画面の点への行列ではないので、画面の UI として調べてはいけない。
    [[nodiscard]] bool IsWorldSpaceUi(Scene& scene, const UiLayoutResult& layout);
}
