#include <algorithm>
#include <limits>
#include <numeric>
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

TEST_CASE("ParticleSort: ties among different keys keep the emission order")
{
    // 鍵がどれも同じ少ない粒では、安定でない並べ替えでも順が変わらず、作業用のメモリも確保されない。
    // 3 つの鍵が混ざった多い粒で、同じ鍵の中の順と、ヒープ確保を確かめる。
    constexpr uint32_t COUNT = 3000;
    constexpr uint32_t GROUPS = 3;
    std::vector<ParticleDrawData> particles;
    for (uint32_t index = 0; index < COUNT; ++index)
    {
        // 番号を 3 で割った余りが大きいほど、遠く、古い。
        const float key = static_cast<float>(index % GROUPS + 1);
        particles.push_back(MakeParticle({0, 0, key}, key));
    }
    // 組を順に並べ、組の中は出た順にする。
    const auto make_expected = [&](bool descending) {
        std::vector<uint32_t> expected;
        for (uint32_t step = 0; step < GROUPS; ++step)
        {
            const uint32_t group = descending ? GROUPS - 1 - step : step;
            for (uint32_t index = group; index < COUNT; index += GROUPS)
            {
                expected.push_back(index);
            }
        }
        return expected;
    };
    const std::vector<uint32_t> far_first = make_expected(true);
    const std::vector<uint32_t> near_first = make_expected(false);
    std::vector<uint32_t> order;
    order.reserve(particles.size());
    for (const ParticleSortMode mode : MODES)
    {
        // 古い粒を最後に描く並べ方だけが、鍵の小さい組から並ぶ。
        const std::vector<uint32_t>& expected = mode == ParticleSortMode::OldestInFront ? near_first : far_first;
        const uint64_t before = Tests::GetThreadAllocationCount();
        SortParticles(particles, mode, {0, 0, 0}, order);
        CHECK(Tests::GetThreadAllocationCount() - before == 0);
        if (mode != ParticleSortMode::None)
        {
            CHECK(order == expected);
        }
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

TEST_CASE("ParticleSort: invalid keys keep a strict order")
{
    constexpr uint32_t COUNT = 1000;
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    std::vector<ParticleDrawData> particles;
    std::vector<uint32_t> invalid;
    std::vector<uint32_t> finite;
    for (uint32_t index = 0; index < COUNT; ++index)
    {
        if (index % 3 == 0)
        {
            particles.push_back(MakeParticle({NOT_A_NUMBER, 0, 0}, NOT_A_NUMBER));
            invalid.push_back(index);
            continue;
        }
        // 鍵が大きいほど、遠く、古い。
        const float key = static_cast<float>(index % 7 + 1);
        particles.push_back(MakeParticle({0, 0, key}, key));
        finite.push_back(index);
    }
    // 有限の粒だけを、鍵の順に並べる。同じ鍵の中は、番号の順。
    const auto sort_finite = [&](bool descending) {
        std::vector<uint32_t> result = finite;
        std::stable_sort(result.begin(), result.end(), [&](uint32_t a, uint32_t b) {
            return descending ? particles[a].age > particles[b].age : particles[a].age < particles[b].age;
        });
        return result;
    };
    const auto join = [](std::vector<uint32_t> head, const std::vector<uint32_t>& tail) {
        head.insert(head.end(), tail.begin(), tail.end());
        return head;
    };
    std::vector<uint32_t> identity(COUNT);
    std::iota(identity.begin(), identity.end(), 0u);

    std::vector<uint32_t> order;
    SortParticles(particles, ParticleSortMode::None, {0, 0, 0}, order);
    CHECK(order == identity);
    // 鍵が決まらない粒は、いちばん遠く、いちばん古いものとして並ぶ。
    SortParticles(particles, ParticleSortMode::ByDistance, {0, 0, 0}, order);
    CHECK(order == join(invalid, sort_finite(true)));
    SortParticles(particles, ParticleSortMode::OldestInFront, {0, 0, 0}, order);
    CHECK(order == join(sort_finite(false), invalid));
    SortParticles(particles, ParticleSortMode::YoungestInFront, {0, 0, 0}, order);
    CHECK(order == join(invalid, sort_finite(true)));
    // カメラの位置が有限でないと、どの粒の長さも決まらない。
    SortParticles(particles, ParticleSortMode::ByDistance, {NOT_A_NUMBER, 0, 0}, order);
    CHECK(order == identity);
}
