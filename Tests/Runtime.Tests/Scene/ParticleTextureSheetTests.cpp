#include <cstdint>
#include <limits>
#include <set>

#include <doctest/doctest.h>

#include "Scene/ParticleTestHelpers.h"
#include "Scene/Particles/ParticleSimulation.h"
#include "Scene/Particles/ParticleSystem.h"

namespace
{
    using namespace SDEngine;
    using namespace SDEngine::Scene;
    using SDEngine::Tests::MakeConstant;
    using SDEngine::Tests::MakeTwoConstants;

    ParticleSystem MakeSheet(int32_t tiles_x, int32_t tiles_y)
    {
        ParticleSystem system;
        system.texture_sheet_animation_enabled = true;
        system.texture_sheet_tiles_x = tiles_x;
        system.texture_sheet_tiles_y = tiles_y;
        return system;
    }

    // 寿命 1 の粒。
    int32_t FrameAt(const ParticleSystem& system, float age, uint32_t seed = 1)
    {
        return GetParticleFrame(system, Particle{.age = age, .lifetime = 1.0f, .seed = seed});
    }
}

TEST_CASE("ParticleTextureSheet: eight frames in order")
{
    const ParticleSystem system = MakeSheet(4, 2);
    for (int32_t index = 0; index < 8; ++index)
    {
        CAPTURE(index);
        CHECK(FrameAt(system, 0.0625f + 0.125f * static_cast<float>(index)) == index);
    }
    CHECK(FrameAt(system, 0.0f) == 0);
    CHECK(FrameAt(system, 0.9999f) == 7);
}

TEST_CASE("ParticleTextureSheet: constant values")
{
    ParticleSystem system = MakeSheet(4, 2);
    const float values[] = {-1.0f, 0.0f, 0.5f, 1.0f, 1.5f, 2.0f};
    const int32_t expected[] = {0, 0, 4, 7, 7, 7};
    for (size_t index = 0; index < std::size(values); ++index)
    {
        CAPTURE(values[index]);
        system.texture_sheet_frame_over_time = MakeConstant(values[index]);
        CHECK(FrameAt(system, 0.5f) == expected[index]);
    }
}

TEST_CASE("ParticleTextureSheet: cycles and start frame")
{
    ParticleSystem system = MakeSheet(4, 2);
    system.texture_sheet_cycles = 2;
    CHECK(FrameAt(system, 0.5625f) == 0);

    system.texture_sheet_cycles = 1;
    system.texture_sheet_start_frame = MakeConstant(0.375f);
    CHECK(FrameAt(system, 0.0625f) == 3);
    CHECK(FrameAt(system, 0.6875f) == 0);

    system.texture_sheet_start_frame = MakeConstant(0.0f);
    system.texture_sheet_cycles = 0;
    CHECK(FrameAt(system, 0.5625f) == 0);
    system.texture_sheet_cycles = -1;
    CHECK(FrameAt(system, 0.5625f) == 0);
    CHECK(system.texture_sheet_cycles == -1);

    system.texture_sheet_cycles = std::numeric_limits<int32_t>::max();
    for (const float age : {0.0625f, 0.3f, 0.5625f, 0.9999f})
    {
        CAPTURE(age);
        const int32_t frame = FrameAt(system, age);
        CHECK(frame >= 0);
        CHECK(frame <= 7);
    }
}

TEST_CASE("ParticleTextureSheet: random frames")
{
    ParticleSystem system = MakeSheet(4, 2);
    system.texture_sheet_frame_over_time = MakeTwoConstants(0.0f, 1.0f);
    std::set<int32_t> seen;
    for (uint32_t seed = 0; seed < 1000; ++seed)
    {
        const int32_t frame = FrameAt(system, 0.1f, seed);
        seen.insert(frame);
        CHECK(FrameAt(system, 0.9f, seed) == frame);
    }
    CHECK(seen == std::set<int32_t>{0, 1, 2, 3, 4, 5, 6, 7});
}

TEST_CASE("ParticleTextureSheet: invalid tiles")
{
    CHECK(FrameAt(MakeSheet(0, 2), 0.5625f) == 1);
    CHECK(FrameAt(MakeSheet(4, -1), 0.5625f) == 2);
    CHECK(FrameAt(MakeSheet(1000, 1), 0.5f) == 255);
    CHECK(FrameAt(MakeSheet(1, 1000), 0.5f) == 255);

    const ParticleSystem wide = MakeSheet(1000, -1);
    (void)FrameAt(wide, 0.5f);
    CHECK(wide.texture_sheet_tiles_x == 1000);
    CHECK(wide.texture_sheet_tiles_y == -1);

    ParticleSystem off = MakeSheet(4, 2);
    off.texture_sheet_animation_enabled = false;
    CHECK(FrameAt(off, 0.5625f) == 0);
}
