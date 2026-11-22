#include <cstdint>
#include <optional>

#include <doctest/doctest.h>

#include "RenderHardwareInterface/RingAllocator.h"

namespace
{
    using SDEngine::RenderHardwareInterface::RingAllocator;

    // optional と整数の比較は符号の警告が出るので、値の有無と値を分けて確かめる。
    bool IsAt(const std::optional<uint64_t>& offset, uint64_t expected)
    {
        return offset.has_value() && *offset == expected;
    }
}

TEST_CASE("RingAllocator aligns, wraps and reclaims by fence value")
{
    RingAllocator ring(1024);
    CHECK(IsAt(ring.Allocate(100, 256), 0));
    CHECK(IsAt(ring.Allocate(100, 256), 256)); // 揃えの分だけ進む
    ring.Retire(1);                            // フレーム 1 の分を締める
    CHECK_FALSE(ring.Allocate(600, 256).has_value()); // フレーム 1 が終わるまでは空きが足りない
    ring.Reclaim(1);
    CHECK(ring.Allocate(600, 256).has_value()); // 先頭に戻って取れる
}

TEST_CASE("RingAllocator does not return a range before its fence value is reached")
{
    RingAllocator ring(1024);
    CHECK(IsAt(ring.Allocate(512, 16), 0));
    ring.Retire(1);
    CHECK(IsAt(ring.Allocate(256, 16), 512));
    ring.Retire(2);
    CHECK(ring.GetOldestRetiredFenceValue() == std::optional<uint64_t>(1));

    ring.Reclaim(0);
    CHECK(ring.GetOldestRetiredFenceValue() == std::optional<uint64_t>(1));
    CHECK_FALSE(ring.Allocate(512, 16).has_value());

    ring.Reclaim(1);
    CHECK(ring.GetOldestRetiredFenceValue() == std::optional<uint64_t>(2));
    // フレーム 2 の範囲（512 から 768）はまだ使われているので、終わりの余りを捨てて先頭に戻る。
    CHECK(IsAt(ring.Allocate(512, 16), 0));
    // 先頭の 512 は今のフレーム、512 から 768 はフレーム 2、残りは捨てた余りなので、満杯。
    CHECK_FALSE(ring.Allocate(16, 16).has_value());

    ring.Reclaim(2);
    CHECK(ring.GetOldestRetiredFenceValue() == std::nullopt);
}

TEST_CASE("RingAllocator fills the ring exactly and reports it full")
{
    RingAllocator ring(1024);
    CHECK(IsAt(ring.Allocate(512, 16), 0));
    CHECK(IsAt(ring.Allocate(512, 16), 512));
    CHECK_FALSE(ring.Allocate(16, 16).has_value());
    ring.Retire(1);
    ring.Reclaim(1);
    CHECK(IsAt(ring.Allocate(1024, 16), 0));
}

TEST_CASE("RingAllocator cannot allocate more than its capacity even when empty")
{
    RingAllocator ring(1024);
    CHECK_FALSE(ring.Allocate(2048, 16).has_value());
    CHECK_FALSE(ring.GetOldestRetiredFenceValue().has_value());
}

TEST_CASE("RingAllocator keeps allocations of a frame that was retired empty")
{
    RingAllocator ring(1024);
    CHECK(IsAt(ring.Allocate(300, 16), 0));
    ring.Retire(1);
    ring.Retire(2); // 何も取らなかったフレーム
    ring.Reclaim(1);
    CHECK(IsAt(ring.Allocate(100, 16), 0));
    ring.Retire(3);
    // 空のフレーム 2 を返しても、フレーム 3 の範囲は返らない。
    ring.Reclaim(2);
    CHECK_FALSE(ring.Allocate(1000, 16).has_value());
    CHECK(IsAt(ring.Allocate(800, 16), 112)); // 100 を 16 に揃えた位置
}
