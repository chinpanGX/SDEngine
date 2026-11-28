#pragma once

#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/Passes/DeferredPassData.h"

namespace SDEngine::RenderPipeline
{
    // 空気遠近（FR-TOD-04）の 2 つのパス。Volume の Aerial Perspective が有効のときだけ、AddDeferredLightingPass の
    // あと、AddSkyPass の前に、この順で呼ぶ（ShouldAddAerialPerspectivePasses）。

    // カメラ空間の 3D LUT を作り直す（毎フレーム）。AddEnvironmentPass（大気の LUT）より後に呼ぶ。
    void AddAerialPerspectiveLutPass(RenderGraph::RenderGraph& graph, DeferredPassData& data);

    // 深度が 0 でない画素の Scene Color を、色 x 透過率 + 散乱光 にする。空の画素は書かない。
    void AddAerialPerspectivePass(RenderGraph::RenderGraph& graph, DeferredPassData& data);
}
