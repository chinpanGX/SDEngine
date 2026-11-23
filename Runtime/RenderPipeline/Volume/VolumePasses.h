#pragma once

#include <concepts>
#include <string_view>
#include <utility>

#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/Volume/VolumeStack.h"

namespace SDEngine::RenderPipeline
{
    // 効果が 0 のオーバーライドのパスは、RenderGraph に登録しない（D-VOL-08。FR-VOL-04）。足したら true、
    // 飛ばしたら false を返す。効果のパスは、すべてこの関数で足す。条件は RenderGraph::AddPass と同じ。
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
