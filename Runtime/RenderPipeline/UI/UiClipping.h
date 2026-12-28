#pragma once

#include <cstddef>
#include <vector>

#include "Core/Math.h"
#include "RenderPipeline/UI/UiDrawList.h"
#include "RenderPipeline/UI/UiGeometry.h"

namespace SDEngine::RenderPipeline
{
    // vertices は三角形の一覧（3 頂点ずつ）。[first, 終わり) を、clip で切った結果で置き換える。
    // clip.enabled は見ない（呼ぶ側が見る）。面積が 0 になった三角形は捨てる。
    // 途中で vertices の終わりに足すので、容量が足りなければ伸びる。同じ入れ物を使い回せば、確保しなくなる。
    void ClipUiTriangles(std::vector<UiVertex>& vertices, size_t first, const UiClip& clip);

    // min〜max（pivot が原点、UI の単位）を transform で移した四角と、clip が、面積のある重なりを持つか。
    // どちらかの幅か高さが 0 以下なら偽。辺が触れているだけでも偽。clip.enabled は見ない。
    [[nodiscard]] bool OverlapsUiClip(const UiPixelTransform& transform, Float2 min, Float2 max,
                                      const UiClip& clip) noexcept;
}
