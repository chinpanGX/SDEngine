#pragma once

#include <cstdint>
#include <vector>

#include "RenderPipeline/RenderScene.h"

namespace SDEngine::RenderPipeline
{
    // RenderScene の描画項目のうち、マテリアルが MToon のものを集める（FR-TOON-02）。項目は、メッシュの番号と、
    // その項目の MToon のマテリアルの番号（RenderScene::materials の番号）の組。
    // 容量は使い回し、Build は容量を残す（定常状態でヒープを確保しない。D-ENG-37）。
    class ToonDrawList
    {
      public:
        struct Entry
        {
            uint32_t mesh_item = 0;
            uint32_t material_slot = 0;
        };

        void Build(const RenderScene& scene);
        [[nodiscard]] const std::vector<Entry>& Entries() const noexcept
        {
            return this->entries_;
        }

      private:
        std::vector<Entry> entries_;
    };
}
