#include <string>
#include <thread>

#include <doctest/doctest.h>

#include "Core/AllocationCounting.h"

namespace
{
    namespace AllocationCounting = SDEngine::AllocationCounting;

    // 呼び出し履歴に、確保した場所の関数名が出ることを確かめるため、インライン展開させない。
    __declspec(noinline) void RecordFromCountingTestHelper()
    {
        AllocationCounting::RecordAllocation();
    }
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
