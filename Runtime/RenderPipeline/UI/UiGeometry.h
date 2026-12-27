#pragma once

#include <vector>

#include "Core/Math.h"
#include "RenderPipeline/UI/UiDrawList.h"

namespace SDEngine::RenderPipeline
{
    // UI.hlsl が 32 バイトで読む。position は描く大きさの px。
    struct UiVertex
    {
        Float2 position;
        Float2 uv;
        Float4 color;
    };
    static_assert(sizeof(UiVertex) == 32, "UI.hlsl は頂点を 32 バイトで読む");

    // item の三角形（3 頂点ずつ）を vertices の終わりに足す。GPU を使わない。
    // texture_size は画像の大きさ（px）。0 なら、画像なしとして扱う（Preserve Aspect と Sliced が効かない）。
    // 幅か高さが 0 以下か有限でない四角、アルファ 0 の色、fill_amount が 0 か NaN の Filled は、何も足さない。
    void AppendUiImage(const UiImageItem& item, Float2 texture_size, std::vector<UiVertex>& vertices);
}
