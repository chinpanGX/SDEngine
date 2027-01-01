#include "pch.h"

#include "RenderPipeline/Particles/ParticleSort.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace SDEngine::RenderPipeline
{
    namespace
    {
        float DistanceSquared(const ParticleDrawData& particle, const Vector3& camera) noexcept
        {
            const float dx = particle.position.x - camera.x;
            const float dy = particle.position.y - camera.y;
            const float dz = particle.position.z - camera.z;
            return dx * dx + dy * dy + dz * dz;
        }

        // NaN は、どの値と比べても偽になり、std::sort が求める順序を壊す。いちばん大きい鍵として扱う。
        float ToSortKey(float value) noexcept
        {
            return std::isnan(value) ? std::numeric_limits<float>::infinity() : value;
        }
    }

    void SortParticles(std::span<const ParticleDrawData> particles, ParticleSortMode mode,
                       const Vector3& camera_position, std::vector<uint32_t>& order)
    {
        order.clear();
        for (uint32_t index = 0; index < particles.size(); ++index)
        {
            order.push_back(index);
        }
        // std::stable_sort は作業用のメモリを確保しうるので、番号を 2 番目の鍵にした std::sort で、同じ鍵の順を保つ。
        switch (mode)
        {
        case ParticleSortMode::ByDistance:
            std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) {
                const float distance_a = ToSortKey(DistanceSquared(particles[a], camera_position));
                const float distance_b = ToSortKey(DistanceSquared(particles[b], camera_position));
                return distance_a != distance_b ? distance_a > distance_b : a < b;
            });
            break;
        case ParticleSortMode::OldestInFront:
            std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) {
                const float age_a = ToSortKey(particles[a].age);
                const float age_b = ToSortKey(particles[b].age);
                return age_a != age_b ? age_a < age_b : a < b;
            });
            break;
        case ParticleSortMode::YoungestInFront:
            std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) {
                const float age_a = ToSortKey(particles[a].age);
                const float age_b = ToSortKey(particles[b].age);
                return age_a != age_b ? age_a > age_b : a < b;
            });
            break;
        case ParticleSortMode::None:
        default:
            break;
        }
    }
}
