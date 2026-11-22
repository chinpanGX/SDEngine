#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "RenderGraph/RenderGraphResources.h"

// トランジェントのリソースを、1 つのヒープの中のどこに置くかを決める。GPU を使わない（D-RG-03）。
namespace SDEngine::RenderGraph::Detail
{
    struct TransientRequest
    {
        uint64_t size = 0;
        // 0 にしない。ヒープの中のオフセットは、この値の倍数にする。
        uint64_t alignment = 1;
        TransientLifetime lifetime;
    };

    struct TransientLayout
    {
        // requests と同じ並び。ヒープの先頭からのバイト数。
        std::vector<uint64_t> offsets;
        // 最後のリソースの終わりを、heap_alignment の倍数に切り上げた大きさ。
        uint64_t heap_size = 0;
        // requests の揃えの最大。ヒープの先頭の揃えにする。
        uint64_t heap_alignment = 1;
    };

    // 寿命が重なるリソースどうしは、範囲を重ねない。大きい順に、すでに置いたもののうち寿命が重なるものを避けて、
    // いちばん前の空きに詰める。同じ大きさなら requests の並びが先の方を前に置く。
    [[nodiscard]] TransientLayout AssignTransientMemory(std::span<const TransientRequest> requests);
}
