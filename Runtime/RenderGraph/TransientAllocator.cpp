#include "pch.h"

#include <numeric>

#include "RenderGraph/TransientAllocator.h"

#include "Core/Assert.h"

namespace SDEngine::RenderGraph::Detail
{
    namespace
    {
        struct PlacedRange
        {
            uint64_t begin = 0;
            uint64_t end = 0;
        };

        uint64_t AlignUp(uint64_t value, uint64_t alignment)
        {
            return (value + alignment - 1) / alignment * alignment;
        }
    }

    TransientLayout AssignTransientMemory(std::span<const TransientRequest> requests)
    {
        TransientLayout layout;
        layout.offsets.assign(requests.size(), 0);
        for (const TransientRequest& request : requests)
        {
            Check(request.alignment > 0, "メモリの揃えが 0");
            layout.heap_alignment = std::max(layout.heap_alignment, request.alignment);
        }

        // 大きいものほど空きを見つけにくいので先に置く。同じ大きさは並びの順を保つ。
        std::vector<uint32_t> order(requests.size());
        std::iota(order.begin(), order.end(), 0u);
        std::ranges::stable_sort(order, std::greater<>{}, [requests](uint32_t index) { return requests[index].size; });

        std::vector<uint32_t> placed;
        std::vector<PlacedRange> blockers;
        uint64_t used_end = 0;
        for (const uint32_t index : order)
        {
            const TransientRequest& request = requests[index];
            blockers.clear();
            for (const uint32_t other : placed)
            {
                if (requests[other].lifetime.Overlaps(request.lifetime))
                {
                    blockers.push_back(
                        {.begin = layout.offsets[other], .end = layout.offsets[other] + requests[other].size});
                }
            }
            std::ranges::sort(blockers, {}, &PlacedRange::begin);

            // 範囲の前から見て、request が入る最初の空きに置く。
            uint64_t offset = 0;
            for (const PlacedRange& blocker : blockers)
            {
                if (offset + request.size <= blocker.begin)
                {
                    break;
                }
                offset = std::max(offset, AlignUp(blocker.end, request.alignment));
            }
            layout.offsets[index] = offset;
            used_end = std::max(used_end, offset + request.size);
            placed.push_back(index);
        }
        layout.heap_size = AlignUp(used_end, layout.heap_alignment);
        return layout;
    }
}
