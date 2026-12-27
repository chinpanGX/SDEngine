#pragma once

#include <cstdint>
#include <optional>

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

    // ビューの px にある UI のうち、いちばん手前のもの。描かれている Image か Text だけを選ぶ。
    [[nodiscard]] std::optional<Guid> PickUi(Scene::Scene& scene, const RenderPipeline::Camera& camera, uint32_t width,
                                             uint32_t height, float x, float y);
}
