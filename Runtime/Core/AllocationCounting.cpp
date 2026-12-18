#include "pch.h"

#include "Core/AllocationCounting.h"

#include <atomic>
#include <mutex>

namespace SDEngine::AllocationCounting
{
    namespace
    {
        // operator new から呼ばれるので、ここの状態は確保なしで読み書きできるものにする。
        // 最下位ビットを受付中の印にし、受付の確認と記録中の人数の加算を不可分にする。
        constexpr uint64_t OPEN = 1;
        constexpr uint64_t ONE_RECORDER = 2;
        std::atomic<uint64_t> region_state = 0;
        std::atomic<uint64_t> count = 0;
        std::mutex stacktraces_mutex;
        std::vector<std::stacktrace> stacktraces;
        // 呼び出し元を記録する処理の確保を、数え直さないため。
        thread_local bool recording = false;
        thread_local uint64_t thread_allocation_count = 0;
    }

    void BeginRegion()
    {
        {
            const std::scoped_lock lock(stacktraces_mutex);
            stacktraces.clear();
            // 区間の中で vector を伸ばさないよう、数え始める前に確保しておく。
            stacktraces.reserve(MAX_STACKTRACES);
        }
        count.store(0);
        region_state.store(OPEN);
    }

    void EndRegion() noexcept
    {
        auto pending = region_state.fetch_and(~OPEN) & ~OPEN;
        while (pending != 0)
        {
            region_state.wait(pending);
            pending = region_state.load();
        }
    }

    bool IsCounting() noexcept
    {
        return (region_state.load() & OPEN) != 0;
    }

    void RecordAllocation() noexcept
    {
        auto state = region_state.load(std::memory_order_relaxed);
        do
        {
            if ((state & OPEN) == 0 || recording)
            {
                return;
            }
        } while (!region_state.compare_exchange_weak(state, state + ONE_RECORDER));
        count.fetch_add(1);
        recording = true;
        try
        {
            const std::scoped_lock lock(stacktraces_mutex);
            if (stacktraces.size() < MAX_STACKTRACES)
            {
                // 1 つ飛ばすのは、この関数自身を呼び出し元に含めないため。
                stacktraces.push_back(std::stacktrace::current(1));
            }
        }
        catch (...)
        {
            // 呼び出し元が取れなくても、数は数えてあるので合否は変わらない。
        }
        recording = false;
        if (region_state.fetch_sub(ONE_RECORDER) == ONE_RECORDER)
        {
            region_state.notify_all();
        }
    }

    void RecordThreadAllocation() noexcept
    {
        ++thread_allocation_count;
    }

    uint64_t GetThreadAllocationCount() noexcept
    {
        return thread_allocation_count;
    }

    uint64_t GetCount() noexcept
    {
        return count.load();
    }

    std::vector<std::stacktrace> TakeStacktraces()
    {
        std::vector<std::stacktrace> taken;
        const std::scoped_lock lock(stacktraces_mutex);
        taken.swap(stacktraces);
        return taken;
    }
}
