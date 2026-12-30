#pragma once

#include <cstdint>
#include <optional>

#include <DirectXMath.h>

#include "Core/Guid.h"
#include "Core/Math.h"

namespace SDEngine::RenderPipeline
{
    struct Camera;
}

namespace SDEngine::Scene
{
    class Scene;
    struct UiLayoutResult;
}

namespace SDEngine::EditorLink
{
    // direction は正規化していない（視点の空間で z が 1）。
    struct ViewRay
    {
        Float3 origin;
        Float3 direction;
    };

    // ビューの px（左上が原点、Y が下）を通る光線。
    [[nodiscard]] ViewRay ComputeViewRay(const RenderPipeline::Camera& camera, uint32_t width, uint32_t height, float x,
                                         float y);

    // Canvas の板（z=0 の平面）との交点。Canvas の点は、左下が原点の px。
    // 光線が板と平行なときと、交点がカメラの後ろにあるときは空。
    [[nodiscard]] std::optional<Float2> IntersectCanvasPlane(const ViewRay& ray);

    // Canvas の点を、要素の局所座標（原点は Pivot、UI の単位）に直す。
    // 板の上で要素がつぶれて見えるとき（拡大が 0、板に垂直）は、逆に直せないので空。
    [[nodiscard]] std::optional<Float2> CanvasToLocal(const Scene::UiLayoutResult& result, const Float2& canvas_point);
    [[nodiscard]] Float2 LocalToCanvas(const Scene::UiLayoutResult& result, const Float2& local_point);

    // 根の Canvas の UiWorldCanvas::canvas_to_world。空なら画面の UI（Scene View の板の上）、入っていれば
    // World Space の UI（Canvas の実際の位置）。
    using CanvasToWorld = std::optional<DirectX::XMFLOAT4X4>;

    // layout の属する根の Canvas が World Space なら、その行列。画面の UI と、根が見つからないときは空。
    [[nodiscard]] CanvasToWorld FindCanvasToWorld(Scene::Scene& scene, const Scene::UiLayoutResult& layout);

    // ビューの px を、要素の局所座標（原点は Pivot、UI の単位）に直す。四角の中かは見ない。
    // 交点が無いとき（光線が面と平行、カメラの後ろ、つぶれた行列）は空。
    [[nodiscard]] std::optional<Float2> ScreenToUiLocal(const Scene::UiLayoutResult& layout,
                                                        const CanvasToWorld& canvas_to_world,
                                                        const RenderPipeline::Camera& camera, uint32_t width,
                                                        uint32_t height, float x, float y);

    // 要素の局所の点を、Scene View のワールドの点にする。画面の UI では、板の上の点（z = 0）。
    [[nodiscard]] Float3 UiLocalToWorld(const Scene::UiLayoutResult& layout, const CanvasToWorld& canvas_to_world,
                                        const Float2& local);

    // つぶれていて、つまみを出せないか。画面の UI では、板の上でつぶれて見えるとき。
    // World Space では、3D でつぶれているときだけ（Canvas に対して 90 度傾いた要素は、見えているので偽）。
    [[nodiscard]] bool IsUiFlat(const Scene::UiLayoutResult& layout, const CanvasToWorld& canvas_to_world);

    // ビューの px にある UI のうち、いちばん手前のもの。描かれている Image か Text だけを選ぶ。
    // 板の上の UI だけを調べる。World Space の UI は、3D の物との前後が要るので、ID バッファで選ぶ。
    [[nodiscard]] std::optional<Guid> PickUi(Scene::Scene& scene, const RenderPipeline::Camera& camera, uint32_t width,
                                             uint32_t height, float x, float y);
}
