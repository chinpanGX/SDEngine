#pragma once

#include <vector>

#include "Core/Guid.h"
#include "Scene/System.h"

namespace SDEngine::Scene
{
    // 動きのコンポーネントを付けた仮想カメラの状態（ランタイム専用。保存しない、エディタに送らない）。
    struct VirtualCameraMotionState
    {
        static constexpr bool DIGEST_UNTRACKED = true;

        // 再生の最初のフレームは遅らせずに目標の位置へ置く（Cinemachine と同じ。前のフレームの位置が無い）。
        bool placed = false;
    };

    // 再生中に、VirtualCamera と Transform を持つエンティティの Transform を、動きのコンポーネントで書く。
    // 位置は VirtualCameraOrbit（あれば）か VirtualCameraFollow、向きは VirtualCameraLookAt で決める。
    // 目標の位置は、前のフレームの LocalToWorld から読む。CameraBrainSystem の前に動く。
    class CameraMotionSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;

      private:
        // 毎フレーム使い回す（定常状態で確保しない）。
        std::vector<Guid> missing;
    };
}
