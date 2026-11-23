#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "Core/Reflection/ValueTypes.h"
#include "RenderPipeline/Volume/VolumeInput.h"

namespace SDEngine::RenderPipeline
{
    class VolumeBlendTrace;
    class VolumeProfile;
    class VolumeStack;

    // point から Local の Volume の形状までの最短距離（ワールド空間。内側は 0）。Transform
    // の回転と拡大を含める（D-VOL-12）。 Box は、ワールド行列の 3
    // 軸が直交していることを前提にする（せん断は扱わない）。 Sphere は Unity の SphereCollider
    // と同じく、最大の拡大率で半径を拡大する。
    [[nodiscard]] float DistanceToVolume(const VolumeInput& volume, const Vector3& point);

    // VolumeInput の列と Default Profile から、D-VOL-03 のブレンドを行う。
    class VolumeManager
    {
      public:
        // 欄は Render Pipeline Asset（FR-INS-09）。呼び出し側が持つ Profile を指し、Update のあいだ生かしておく。
        void SetDefaultProfile(const VolumeProfile* profile);

        // ブレンドの途中の記録先（FR-DBG-06）。Update のたびに、記録を作り直す。null（既定）は記録しない。
        // 呼び出し側が持ち、Update のあいだ生かしておく。
        void SetTrace(VolumeBlendTrace* trace);

        // stack を、既定値、Default Profile、対象の Volume の順に重ねた値にする。
        // 対象は、有効で Profile と正の weight を持ち、Layer が volume_mask に含まれる Volume。
        // 毎フレーム通るので、並べ替えの作業領域をメンバで使い回し、定常状態ではヒープを確保しない（D-ENG-37）。
        void Update(VolumeStack& stack, std::span<const VolumeInput> volumes, const Vector3& camera_position,
                    LayerMask volume_mask);

      private:
        const VolumeProfile* default_profile = nullptr;
        VolumeBlendTrace* trace = nullptr;
        std::vector<uint32_t> order;
    };
}
