#include "pch.h"

#include "Core/AllocationCounting.h"

#include <atomic>
#include <mutex>

namespace SDEngine::AllocationCounting
{
    namespace
    {
        // operator new から呼ばれるので、ここの状態は確保なしで読み書きできるものにする。
        std::atomic<bool> counting = false;
        std::atomic<uint64_t> count = 0;
        std::mutex stacktraces_mutex;
        std::vector<std::stacktrace> stacktraces;
        // 呼び出し元を記録する処理の確保を、数え直さないため。
        thread_local bool recording = false;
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
        counting.store(true);
    }

    void EndRegion() noexcept
    {
        counting.store(false);
    }

    bool IsCounting() noexcept
    {
        return counting.load();
    }

    void RecordAllocation() noexcept
    {
        if (!counting.load(std::memory_order_relaxed) || recording)
        {
            return;
        }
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
