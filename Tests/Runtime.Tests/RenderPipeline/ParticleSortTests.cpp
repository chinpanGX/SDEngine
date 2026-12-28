#include <vector>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "RenderPipeline/Particles/ParticleSort.h"

namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;

    constexpr ParticleSortMode MODES[] = {ParticleSortMode::None, ParticleSortMode::ByDistance,
                                          ParticleSortMode::OldestInFront, ParticleSortMode::YoungestInFront};

    ParticleDrawData MakeParticle(const Vector3& position, float age)
    {
        ParticleDrawData particle;
        particle.position = position;
        particle.age = age;
        return particle;
    }
}

TEST_CASE("ParticleSort: four modes")
{
    const std::vector<ParticleDrawData> particles = {
        MakeParticle({0, 0, 3}, 0.2f), MakeParticle({0, 0, 1}, 0.5f), MakeParticle({0, 0, 5}, 0.1f),
        MakeParticle({0, 0, 2}, 0.4f), MakeParticle({0, 0, 4}, 0.3f),
    };
    std::vector<uint32_t> order = {9, 9};
    SortParticles(particles, ParticleSortMode::None, {0, 0, 0}, order);
    CHECK(order == std::vector<uint32_t>{0, 1, 2, 3, 4});
    // 遠い粒から描く。
    SortParticles(particles, ParticleSortMode::ByDistance, {0, 0, 0}, order);
    CHECK(order == std::vector<uint32_t>{2, 4, 0, 3, 1});
    // 古い粒を最後に描く（手前になる）。
    SortParticles(particles, ParticleSortMode::OldestInFront, {0, 0, 0}, order);
    CHECK(order == std::vector<uint32_t>{2, 0, 4, 3, 1});
    SortParticles(particles, ParticleSortMode::YoungestInFront, {0, 0, 0}, order);
    CHECK(order == std::vector<uint32_t>{1, 3, 4, 0, 2});
}

TEST_CASE("ParticleSort: ties keep the emission order")
{
    std::vector<ParticleDrawData> particles;
    for (int index = 0; index < 40; ++index)
    {
        // どれも、カメラからの長さが 5。
        particles.push_back(MakeParticle(index % 2 == 0 ? Vector3{3, 4, 0} : Vector3{0, 3, 4}, 1.0f));
    }
    std::vector<uint32_t> expected;
    for (uint32_t index = 0; index < 40; ++index)
    {
        expected.push_back(index);
    }
    for (const ParticleSortMode mode : MODES)
    {
        std::vector<uint32_t> order;
        order.reserve(particles.size());
        SortParticles(particles, mode, {0, 0, 0}, order);
        CHECK(order == expected);
        const uint64_t before = Tests::GetThreadAllocationCount();
        SortParticles(particles, mode, {0, 0, 0}, order);
        CHECK(Tests::GetThreadAllocationCount() - before == 0);
        CHECK(order == expected);
    }
}

TEST_CASE("ParticleSort: the distance is a length")
{
    // 奥行きは粒 0 が遠いが、カメラからの長さは粒 1 が遠い（6.7 と 5）。
    const std::vector<ParticleDrawData> particles = {MakeParticle({0, 0, 5}, 0.0f), MakeParticle({6, 0, 3}, 0.0f)};
    std::vector<uint32_t> order;
    SortParticles(particles, ParticleSortMode::ByDistance, {0, 0, 0}, order);
    CHECK(order == std::vector<uint32_t>{1, 0});
}
