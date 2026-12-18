#include <atomic>
#include <memory>
#include <string>
#include <thread>

#include <doctest/doctest.h>

#include "Core/AllocationCounting.h"

namespace
{
    namespace AllocationCounting = SDEngine::AllocationCounting;

    // 呼び出し履歴に、確保した場所の関数名が出ることを確かめるため、インライン展開させない。
    // Release では本体が末尾呼び出しになり、このフレームが消えるので、この関数だけ最適化を切る。
#pragma optimize("", off)
    __declspec(noinline) void RecordFromCountingTestHelper()
    {
        AllocationCounting::RecordAllocation();
    }
#pragma optimize("", on)
}

TEST_CASE("AllocationCounting does not count outside a region")
{
    AllocationCounting::BeginRegion();
    AllocationCounting::EndRegion();

    RecordFromCountingTestHelper();

    CHECK_FALSE(AllocationCounting::IsCounting());
    CHECK(AllocationCounting::GetCount() == 0);
    CHECK(AllocationCounting::TakeStacktraces().empty());
}

TEST_CASE("AllocationCounting counts inside a region and keeps where each allocation came from")
{
    AllocationCounting::BeginRegion();
    CHECK(AllocationCounting::IsCounting());
    RecordFromCountingTestHelper();
    RecordFromCountingTestHelper();
    RecordFromCountingTestHelper();
    AllocationCounting::EndRegion();

    CHECK(AllocationCounting::GetCount() == 3);
    const auto stacktraces = AllocationCounting::TakeStacktraces();
    REQUIRE(stacktraces.size() == 3);
    const std::string text = std::to_string(stacktraces.front());
    INFO(text);
    CHECK(text.find("RecordFromCountingTestHelper") != std::string::npos);
    CHECK(AllocationCounting::TakeStacktraces().empty());
}

TEST_CASE("AllocationCounting starts each region from zero")
{
    AllocationCounting::BeginRegion();
    RecordFromCountingTestHelper();
    AllocationCounting::EndRegion();

    AllocationCounting::BeginRegion();
    AllocationCounting::EndRegion();

    CHECK(AllocationCounting::GetCount() == 0);
    CHECK(AllocationCounting::TakeStacktraces().empty());
}

TEST_CASE("AllocationCounting keeps at most MAX_STACKTRACES stack traces but counts every allocation")
{
    const auto total = AllocationCounting::MAX_STACKTRACES + 5;
    AllocationCounting::BeginRegion();
    for (std::size_t i = 0; i < total; ++i)
    {
        RecordFromCountingTestHelper();
    }
    AllocationCounting::EndRegion();

    CHECK(AllocationCounting::GetCount() == total);
    CHECK(AllocationCounting::TakeStacktraces().size() == AllocationCounting::MAX_STACKTRACES);
}

TEST_CASE("AllocationCounting counts allocations from other threads")
{
    AllocationCounting::BeginRegion();
    std::thread worker([] { RecordFromCountingTestHelper(); });
    worker.join();
    AllocationCounting::EndRegion();

    CHECK(AllocationCounting::GetCount() == 1);
    CHECK(AllocationCounting::TakeStacktraces().size() == 1);
}

TEST_CASE("AllocationCounting finishes admitted records before EndRegion returns")
{
    std::atomic<bool> finished = false;
    AllocationCounting::BeginRegion();
    std::thread worker([&finished] {
        RecordFromCountingTestHelper();
        finished.store(true);
    });
    while (!finished.load() && AllocationCounting::GetCount() == 0)
    {
        std::this_thread::yield();
    }
    AllocationCounting::EndRegion();
    const auto count = AllocationCounting::GetCount();
    const auto traces = AllocationCounting::TakeStacktraces();
    worker.join();

    CHECK(count == 1);
    REQUIRE(traces.size() == 1);
    CHECK_FALSE(traces.front().empty());
}

TEST_CASE("GetThreadAllocationCount counts allocations made inside the engine DLL as well as in the test exe")
{
    // 残した呼び出し履歴の入れ物を手放させる。次の BeginRegion が、DLL の中で入れ物を確保し直す。
    (void)AllocationCounting::TakeStacktraces();
    const auto before_engine = AllocationCounting::GetThreadAllocationCount();
    AllocationCounting::BeginRegion();
    AllocationCounting::EndRegion();
    CHECK(AllocationCounting::GetThreadAllocationCount() > before_engine);

    const auto before_exe = AllocationCounting::GetThreadAllocationCount();
    const auto allocated = std::make_unique<int>(0);
    CHECK(AllocationCounting::GetThreadAllocationCount() == before_exe + 1);
}
