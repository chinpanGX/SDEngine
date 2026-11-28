#pragma once

#include <vector>

#include "Core/Guid.h"
#include "Scene/System.h"

namespace SDEngine::Scene
{
    // 再生中に、OrbitCamera と Camera と Transform を持つエンティティの Transform を、中心のまわりに置く
    // （FR-PLAY-03）。右ドラッグで回し、ホイールで寄り引きする。Simulation の段階で、AnimatorSystem のあと、
    // TransformSystem の前に動く。中心は Target のワールドの位置（前のフレームの LocalToWorld）+ 上へ pivot_height。
    // 中心が決まらない（Target が空で Animator が無い、Target のエンティティが無い）フレームは Transform を書かない。
    // play_input が無ければ、入力なしとして動く。
    class OrbitCameraSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;

      private:
        // 毎フレーム使い回す（定常状態で確保しない。D-ENG-37）。
        std::vector<Guid> stack;
        std::vector<Guid> missing;
        bool warned_no_center = false;
    };
}
