#include <array>
#include <cstdint>
#include <memory>
#include <utility>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "RenderGraph/PassFunction.h"

namespace
{
    using Function = SDEngine::RenderGraph::Detail::PassFunction<64, int>;

    struct DestructionCounter
    {
        explicit DestructionCounter(uint32_t* count_in) : count(count_in)
        {
        }
        DestructionCounter(DestructionCounter&& other) noexcept : count(std::exchange(other.count, nullptr))
        {
        }
        ~DestructionCounter()
        {
            if (this->count != nullptr)
            {
                ++*this->count;
            }
        }
        uint32_t* count;
    };
}

// D-ENG-54。64 バイトを超えるキャプチャは static_assert で止まる。メッセージは
// 「PassFunction のキャプチャが上限を超えた。キャプチャを減らすか、Capacity を上げる」。
// ビルドを壊すテストは置かない。
TEST_CASE("PassFunction stores a lambda without allocating and calls it")
{
    int result = 0;
    const int a = 3;
    const int b = 4;
    const int c = 5;
    Function function;
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    function.Assign([a, b, c, &result](int& argument) { result = a * 100 + b * 10 + c + argument; });
    int argument = 1000;
    function(argument);
    const uint64_t after = SDEngine::Tests::GetThreadAllocationCount();

    CHECK(result == 1345);
    CHECK(after == before);
}

TEST_CASE("PassFunction can be moved and does not allocate while moving")
{
    int result = 0;
    Function source([&result](int& argument) { result = argument; });
    REQUIRE(static_cast<bool>(source));
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    Function moved(std::move(source));
    Function assigned;
    assigned = std::move(moved);
    const uint64_t after = SDEngine::Tests::GetThreadAllocationCount();

    CHECK(after == before);
    CHECK_FALSE(static_cast<bool>(source));
    CHECK_FALSE(static_cast<bool>(moved));
    REQUIRE(static_cast<bool>(assigned));
    int argument = 7;
    assigned(argument);
    CHECK(result == 7);
}

TEST_CASE("PassFunction destroys the stored callable once")
{
    uint32_t destroyed = 0;
    {
        Function function([counter = DestructionCounter(&destroyed)](int&) {});
        Function moved(std::move(function));
        CHECK(destroyed == 0);
        moved.Reset();
        CHECK(destroyed == 1);
    }
    CHECK(destroyed == 1);
}
