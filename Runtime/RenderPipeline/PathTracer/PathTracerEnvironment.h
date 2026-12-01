#pragma once

#include <vector>

#include "Core/Math.h"
#include "RenderPipeline/RenderScene.h"

namespace SDEngine::RenderPipeline
{
    // パストレーサが見る環境（FR-GI-02）。レイが何にも当たらなかったときの放射輝度と、光源の一覧。
    struct PathTracerEnvironment
    {
        // 背景の放射輝度（どの向きも同じ値）。
        Float3 background_radiance = {0, 0, 0};
        // Point、Spot、Directional。太陽も RenderScene::lights に入っているので、別には持たない。
        std::vector<RenderLight> lights;
    };

    // shortcut: 空のキューブと太陽の円盤は読まない（一様な環境だけ）、空のキューブの SRV を C++
    // から取れるようになったら足す
    [[nodiscard]] inline PathTracerEnvironment MakePathTracerEnvironment(const RenderScene& scene)
    {
        PathTracerEnvironment environment;
        if (scene.uniform_environment)
        {
            environment.background_radiance = *scene.uniform_environment;
        }
        environment.lights = scene.lights;
        return environment;
    }
}
