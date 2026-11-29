#include <algorithm>
#include <cstdint>
#include <vector>

#include <doctest/doctest.h>

#include "Core/Math.h"
#include "Shaders/SurfaceCache/SurfaceCacheKey.h"
#include "Shaders/SurfaceCache/SurfaceCacheTypes.h"

// Surface Cache GI のキーとハッシュ（FR-GI-03 の受け入れ条件 1。共通ヘッダを C++ でコンパイルして確かめる。D-GI-06）。
namespace
{
    using namespace SDEngine::RenderPipeline;
}

TEST_CASE("patch keys round-trip level, cell and normal octant")
{
    for (uint32_t level = 0; level < 4; ++level)
    {
        for (uint32_t octant = 0; octant < 8; ++octant)
        {
            // 19bit の符号付きの端に近い値。
            const SDEngine::Int3 cell{-131072 + 7, 5, 131071 - 3};
            const uint64_t key = MakePatchKey(level, cell, octant);
            const PatchKeyParts parts = DecodePatchKey(key);
            CHECK(parts.level == level);
            CHECK(parts.cell == cell);
            CHECK(parts.octant == octant);
            // 空き（0）と墓石（全ビット 1）にはならない。
            CHECK(key != 0);
            CHECK(key != ~uint64_t{0});
        }
    }
}

TEST_CASE("neighbouring cells, octants and levels never share a key and spread over the table")
{
    // 64 × 64 × 64 のセル × 8 方向 × 4 段のキーがすべて違う。
    std::vector<uint64_t> keys;
    keys.reserve(64u * 64u * 64u * 8u * 4u);
    for (uint32_t level = 0; level < 4; ++level)
    {
        for (uint32_t octant = 0; octant < 8; ++octant)
        {
            for (int32_t z = -32; z < 32; ++z)
            {
                for (int32_t y = -32; y < 32; ++y)
                {
                    for (int32_t x = -32; x < 32; ++x)
                    {
                        keys.push_back(MakePatchKey(level, {x, y, z}, octant));
                    }
                }
            }
        }
    }
    std::sort(keys.begin(), keys.end());
    CHECK(std::adjacent_find(keys.begin(), keys.end()) == keys.end());

    // 容量 2^18 の表に 2^17 個（32 × 32 × 16 のセル × 8 方向）入れる。
    constexpr uint32_t CAPACITY = 1u << 18;
    constexpr uint32_t MASK = CAPACITY - 1;
    std::vector<uint8_t> bucket_counts(CAPACITY, 0);
    std::vector<uint8_t> occupied(CAPACITY, 0);
    uint32_t max_bucket = 0;
    uint64_t probe_total = 0;
    uint32_t inserted = 0;
    for (uint32_t octant = 0; octant < 8; ++octant)
    {
        for (int32_t z = -8; z < 8; ++z)
        {
            for (int32_t y = -16; y < 16; ++y)
            {
                for (int32_t x = -16; x < 16; ++x)
                {
                    const uint32_t bucket = HashPatchKey(MakePatchKey(0, {x, y, z}, octant)) & MASK;
                    max_bucket = std::max<uint32_t>(max_bucket, ++bucket_counts[bucket]);
                    // 線形探索の長さ（最初のバケットが空いていれば 1）。
                    uint32_t slot = bucket;
                    uint32_t length = 1;
                    while (occupied[slot] != 0)
                    {
                        slot = (slot + 1) & MASK;
                        ++length;
                    }
                    occupied[slot] = 1;
                    probe_total += length;
                    ++inserted;
                }
            }
        }
    }
    REQUIRE(inserted == (1u << 17));
    CHECK(max_bucket <= 8);
    CHECK(static_cast<double>(probe_total) / inserted <= 2.0);
}

TEST_CASE("two 32-bit halves encode the same key as the 64-bit form")
{
    const uint64_t key = MakePatchKey(2, {10, -3, 40}, 5);
    const PatchKey32x2 split = SplitPatchKey(key);
    CHECK(JoinPatchKey(split) == key);
    CHECK(HashPatchKey(key) == HashPatchKey32x2(split));
}

TEST_CASE("patch key helpers pick the normal octant, the clipmap level and the cell")
{
    // 軸にそろった 6 方向は、それぞれ別の方向に入る（直交する壁と床が同じパッチを共有しない）。
    const uint32_t axis_octants[6] = {
        SelectNormalOctant(1.0f, 0.0f, 0.0f), SelectNormalOctant(-1.0f, 0.0f, 0.0f),
        SelectNormalOctant(0.0f, 1.0f, 0.0f), SelectNormalOctant(0.0f, -1.0f, 0.0f),
        SelectNormalOctant(0.0f, 0.0f, 1.0f), SelectNormalOctant(0.0f, 0.0f, -1.0f),
    };
    for (int i = 0; i < 6; ++i)
    {
        CHECK(axis_octants[i] < 8u);
        for (int j = i + 1; j < 6; ++j)
        {
            CHECK(axis_octants[i] != axis_octants[j]);
        }
    }
    CHECK(axis_octants[2] == kOctantUp);
    // 少し傾いた床（GBuffer の法線の復号の誤差）も、上向きのまま。
    CHECK(SelectNormalOctant(0.01f, 0.9999f, -0.01f) == kOctantUp);

    // Size 64 m: 段の範囲は 8 / 16 / 32 / 64 m の立方体（カメラからの軸ごとの距離の最大が 4 / 8 / 16 / 32 m まで）。
    CHECK(SelectClipmapLevel(3.9f, 64.0f) == 0u);
    CHECK(SelectClipmapLevel(4.1f, 64.0f) == 1u);
    CHECK(SelectClipmapLevel(15.9f, 64.0f) == 2u);
    CHECK(SelectClipmapLevel(31.9f, 64.0f) == 3u);
    CHECK(SelectClipmapLevel(32.1f, 64.0f) == kClipmapLevelCount);

    // セルは 0.25 / 0.5 / 1 / 2 m（Size / 256 を段ごとに 2 倍）。座標は floor。
    CHECK(GetPatchCellSize(0, 64.0f) == doctest::Approx(0.25f));
    CHECK(GetPatchCellSize(3, 64.0f) == doctest::Approx(2.0f));
    CHECK(GetPatchCellCoordinate(0.3f, 0.25f) == 1);
    CHECK(GetPatchCellCoordinate(-0.1f, 0.25f) == -1);
}

#include <algorithm>

#include "Core/AutoRegistry.h"
#include "RenderPipeline/RenderFeature.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheFeature.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheGlobalIllumination.h"
#include "RenderPipeline/Volume/VolumeComponent.h"

// FR-GI-03 の決めたこと 8: Volume のオーバーライドの既定値と、Renderer Features の一覧の名前。
TEST_CASE("surface cache override has its defaults and the feature registers as Surface Cache GI")
{
    using namespace SDEngine::RenderPipeline;

    const SurfaceCacheGlobalIllumination settings;
    CHECK(settings.state.value == SurfaceCacheState::Enabled);
    CHECK(settings.size.value == doctest::Approx(64.0f));
    CHECK(settings.sample_count.value == doctest::Approx(2.0f));
    CHECK(settings.temporal_smoothing.value == doctest::Approx(0.9f));
    CHECK_FALSE(settings.distance_fallback.value);

    const auto features = SDEngine::AutoRegistry<RenderFeatureEntry>::GetEntries();
    CHECK(std::ranges::any_of(
        features, [](const RenderFeatureEntry& entry) { return entry.name == SurfaceCacheGIFeature::NAME; }));
    // string_view を doctest に渡すと <ostream> が要るので、bool にしてから渡す。
    const bool named = SurfaceCacheGIFeature::NAME == "Surface Cache GI";
    CHECK(named);
}
