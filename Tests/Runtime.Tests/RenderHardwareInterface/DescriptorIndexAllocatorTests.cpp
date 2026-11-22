#include <cstdint>

#include <doctest/doctest.h>

#include "RenderHardwareInterface/DescriptorIndexAllocator.h"

namespace
{
    using SDEngine::RenderHardwareInterface::DescriptorIndexAllocator;
}

TEST_CASE("descriptor indices are reused only after the GPU has finished the frame")
{
    DescriptorIndexAllocator allocator(4);
    const auto first = allocator.Allocate();
    REQUIRE(first.has_value());
    allocator.Free(*first, 5);

    allocator.Reclaim(4);
    // 使い回せる番号が無いので、新しい番号が返る。
    const auto second = allocator.Allocate();
    REQUIRE(second.has_value());
    CHECK(*second != *first);

    allocator.Reclaim(5);
    const auto third = allocator.Allocate();
    REQUIRE(third.has_value());
    CHECK(*third == *first);
}

TEST_CASE("descriptor index allocation fails when the capacity is exhausted")
{
    DescriptorIndexAllocator allocator(2);
    CHECK(allocator.Allocate().has_value());
    CHECK(allocator.Allocate().has_value());
    CHECK_FALSE(allocator.Allocate().has_value());
    CHECK(allocator.GetLiveCount() == 2);
}

TEST_CASE("descriptor indices that wait for the GPU still count as live")
{
    DescriptorIndexAllocator allocator(8);
    const auto index = allocator.Allocate();
    REQUIRE(index.has_value());
    allocator.Free(*index, 3);
    CHECK(allocator.GetLiveCount() == 1);
    allocator.Reclaim(3);
    CHECK(allocator.GetLiveCount() == 0);
}

TEST_CASE("only the indices the GPU has passed are reclaimed")
{
    DescriptorIndexAllocator allocator(8);
    const auto a = allocator.Allocate();
    const auto b = allocator.Allocate();
    REQUIRE(a.has_value());
    REQUIRE(b.has_value());
    allocator.Free(*a, 2);
    allocator.Free(*b, 7);
    allocator.Reclaim(2);
    CHECK(allocator.GetLiveCount() == 1);
    allocator.Reclaim(7);
    CHECK(allocator.GetLiveCount() == 0);
}
