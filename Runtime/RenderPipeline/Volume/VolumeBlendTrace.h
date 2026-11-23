#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "RenderPipeline/Volume/VolumeStack.h"

namespace SDEngine::RenderPipeline
{
    // 適用した Volume 1 つ分（t > 0 のもの）。
    struct VolumeBlendStep
    {
        // VolumeManager::Update に渡した volumes の中の番号。
        uint32_t volume_index = 0;
        // ブレンドの係数 t（Influence。D-VOL-03）。
        float influence = 0.0f;
    };

    // VolumeManager のブレンドの途中の記録（FR-DBG-06）。Rendering Debugger の Volume パネルが購読されている
    // ときだけ、VolumeManager::SetTrace で渡して記録する。記録するのは、適用した Volume の並びと t、ブレンドの
    // 手順 1 のあとの値（既定値を Default Profile で上書きしたもの）。各 Volume の値は Profile を、最終値は
    // VolumeStack を読む。作ったあとは、記録のたびにバッファを使い回す（NFR-11）。
    class VolumeBlendTrace
    {
      public:
        // 適用した Volume の記録を空にする。容量は残す。
        void Clear();

        // stack の今の値（ブレンドの手順 1 のあと）を覚える。
        void RecordDefaults(const VolumeStack& stack);

        void RecordStep(uint32_t volume_index, float influence);

        // 適用した順（priority の昇順）。
        [[nodiscard]] std::span<const VolumeBlendStep> GetSteps() const;

        // Default の列の値。RecordDefaults を呼ぶまでは、C++ の既定値。
        [[nodiscard]] const VolumeStack& GetDefaults() const;

      private:
        std::vector<VolumeBlendStep> steps;
        VolumeStack defaults;
    };
}
