#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "RenderPipeline/Particles/ParticleDraw.h"

namespace SDEngine::RenderPipeline
{
    // order を空にしてから、描く順（奥になる粒から）に、particles の中の番号を入れる。
    // None は出た順、ByDistance はカメラの位置からの長さが遠い順、OldestInFront は新しい順、YoungestInFront は古い順。
    // 鍵が同じ粒は、出た順。order の容量が足りていれば、ヒープを確保しない。
    void SortParticles(std::span<const ParticleDrawData> particles, ParticleSortMode mode,
                       const Vector3& camera_position, std::vector<uint32_t>& order);
}
