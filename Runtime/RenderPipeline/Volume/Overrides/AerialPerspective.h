#pragma once

#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"
#include "RenderPipeline/Volume/VolumeStack.h"

namespace SDEngine::RenderPipeline
{
    // 空気遠近（Aerial Perspective）の Volume のオーバーライド（FR-TOD-04。D-TOD-06）。
    // 距離と枚数は AerialPerspectiveSettings（AerialPerspectiveLut.h）の固定の値で、ここには置かない。
    struct AerialPerspective : VolumeComponent
    {
        BoolParameter enabled{true};
    };

    // 空気遠近の 2 つのパス（LUT の生成と適用）を RenderGraph に足すか。
    // Profile に Enabled のオーバーライドがあり、合成した値が true のときだけ true（無い Profile では足さない）。
    [[nodiscard]] bool ShouldAddAerialPerspectivePasses(const VolumeStack& stack);
}
