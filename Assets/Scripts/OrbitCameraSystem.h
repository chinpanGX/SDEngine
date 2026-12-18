#pragma once

#include <vector>

#include "Core/Guid.h"
#include "Scene/System.h"

namespace SDEngine::Scene
{
    // 再生中に、OrbitCamera と VirtualCamera と VirtualCameraOrbit と Transform
    // を持つエンティティの、回すコンポーネント の軸（Horizontal Axis、Vertical
    // Axis、Radius）を書く。右ドラッグで回し、ホイールで寄り引きする。 カメラの Transform は、同じフレームの
    // CameraMotionSystem が、その軸から決める。 仮想カメラの Tracking Target と Look At Target
    // には、Target（空なら最初の Animator）を書く。 中心は Target のワールドの位置（前のフレームの LocalToWorld）+
    // 回すコンポーネントの Target Offset。 中心が決まらない（Target が空で Animator が無い、Target
    // のエンティティが無い）フレームは軸を書かない。 play_input が無ければ、入力なしとして動く。
    class OrbitCameraSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;

      private:
        // 毎フレーム使い回す（定常状態で確保しない）。
        std::vector<Guid> stack;
        std::vector<Guid> missing;
        bool warned_no_center = false;
    };
}
