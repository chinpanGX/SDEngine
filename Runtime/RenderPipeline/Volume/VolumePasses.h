#pragma once

#include <concepts>
#include <string_view>
#include <utility>

#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/Volume/VolumeStack.h"

namespace SDEngine::RenderPipeline
{
    // 効果のパスを足す入口（FR-VOL-04、D-VOL-08）。ブレンド後の T が無効（IsActive() が false）なら、AddPass を
    // 呼ばずに false を返す（カリングで消すのではなく、登録しない）。有効なら RenderGraph::AddPass に渡して
    // true を返す。効果のパスは、すべてこの関数で足す。
    template <typename T, typename Setup, typename Execute>
        requires std::derived_from<T, VolumeComponent> && std::invocable<Setup&, RenderGraph::RenderGraphBuilder&> &&
                 std::invocable<Execute&, RenderGraph::RenderGraphContext&>
    bool AddVolumePass(RenderGraph::RenderGraph& graph, const VolumeStack& stack, std::string_view name, Setup&& setup,
                       Execute&& execute)
    {
        if (!stack.IsActive<T>())
        {
            return false;
        }
        graph.AddPass(name, std::forward<Setup>(setup), std::forward<Execute>(execute));
        return true;
    }
}
