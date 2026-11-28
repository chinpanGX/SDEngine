#include <chrono>
#include <memory>
#include <ostream>

#include <doctest/doctest.h>

#include "Asset/AssetCache.h"
#include "Common/TestGuid.h"

namespace
{
    using SDEngine::Asset::AssetCache;
    using SDEngine::Asset::AssetKey;
    using SDEngine::Asset::LoadedAsset;

    AssetKey Key(uint32_t n)
    {
        return AssetKey{.guid = SDEngine::Asset::AssetGuid(SDEngine::Tests::TestGuid(n)), .file_id = 0};
    }

    struct Fixture
    {
        AssetCache::Clock::time_point now{};
        AssetCache cache{[this] { return now; }};
        uint32_t loads = 0;

        AssetCache::Loader MakeLoader(uint64_t bytes = 10)
        {
            return [this, bytes] {
                ++this->loads;
                return LoadedAsset{.data = std::make_shared<int>(1), .byte_size = bytes};
            };
        }
    };
}

// 世界を作り直しても、読み込み済みの資材を残し、もう一度読み込まない。
TEST_CASE("rebuilding the world keeps loaded assets and does not load them again")
{
    Fixture fixture;
    auto old_world = fixture.cache.Acquire(Key(1), 7, fixture.MakeLoader());
    REQUIRE(old_world.IsValid());
    CHECK(fixture.loads == 1);

    // 新しいワールドの参照を先に増やしてから、古いワールドを捨てる。
    auto new_world = fixture.cache.Acquire(Key(1), 7, fixture.MakeLoader());
    CHECK(fixture.cache.GetRefCount(Key(1)) == 2);
    old_world = {};
    CHECK(fixture.cache.GetRefCount(Key(1)) == 1);
    CHECK(fixture.loads == 1);
    CHECK(fixture.cache.GetLoadCount(Key(1)) == 1);
}

TEST_CASE("an asset with no reference stays for 30 seconds, then Collect drops it")
{
    Fixture fixture;
    {
        const auto handle = fixture.cache.Acquire(Key(1), 1, fixture.MakeLoader());
    }
    CHECK(fixture.cache.GetRefCount(Key(1)) == 0);
    fixture.now += std::chrono::seconds(29);
    CHECK(fixture.cache.Collect() == 0);
    CHECK(fixture.cache.Contains(Key(1)));
    fixture.now += std::chrono::seconds(2);
    CHECK(fixture.cache.Collect() == 1);
    CHECK_FALSE(fixture.cache.Contains(Key(1)));

    const auto again = fixture.cache.Acquire(Key(1), 1, fixture.MakeLoader());
    CHECK(fixture.cache.GetLoadCount(Key(1)) == 2);
}

TEST_CASE("a different fingerprint loads again, and a failed load gives an invalid handle")
{
    Fixture fixture;
    const auto first = fixture.cache.Acquire(Key(1), 1, fixture.MakeLoader());
    const auto second = fixture.cache.Acquire(Key(1), 2, fixture.MakeLoader());
    CHECK(fixture.loads == 2);
    CHECK(fixture.cache.GetRefCount(Key(1)) == 2);

    const auto failed = fixture.cache.Acquire(Key(2), 1, [] { return LoadedAsset{}; });
    CHECK_FALSE(failed.IsValid());
    CHECK_FALSE(fixture.cache.Contains(Key(2)));
}

TEST_CASE("over the memory budget the oldest unreferenced assets are dropped first")
{
    Fixture fixture;
    fixture.cache.SetMemoryBudget(15);
    {
        const auto a = fixture.cache.Acquire(Key(1), 1, fixture.MakeLoader(10));
    }
    fixture.now += std::chrono::seconds(1);
    {
        const auto b = fixture.cache.Acquire(Key(2), 1, fixture.MakeLoader(10));
    }
    CHECK(fixture.cache.Collect() == 1);
    CHECK_FALSE(fixture.cache.Contains(Key(1)));
    CHECK(fixture.cache.Contains(Key(2)));
}

TEST_CASE("copying a handle counts the reference and the count never goes negative")
{
    Fixture fixture;
    auto handle = fixture.cache.Acquire(Key(1), 1, fixture.MakeLoader());
    auto copy = handle;
    CHECK(fixture.cache.GetRefCount(Key(1)) == 2);
    handle = std::move(copy);
    CHECK(fixture.cache.GetRefCount(Key(1)) == 1);
    handle = {};
    CHECK(fixture.cache.GetRefCount(Key(1)) == 0);
}
