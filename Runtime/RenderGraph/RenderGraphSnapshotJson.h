#pragma once

#include <nlohmann/json.hpp>

#include "RenderGraph/RenderGraphSnapshot.h"

namespace SDEngine::RenderGraph
{
    // RenderGraphSnapshot イベントの本文にする JSON。passes、resources、accesses の 3 つの配列だけを持つ。
    //   passes:    [{"name", "order", "queue", "culled"}]
    //   resources: [{"name", "firstPass", "lastPass"}]
    //   accesses:  [{"pass", "resource", "kind": "R" | "W" | "RW"}]
    [[nodiscard]] nlohmann::json ToJson(const RenderGraphSnapshot& snapshot);
}
