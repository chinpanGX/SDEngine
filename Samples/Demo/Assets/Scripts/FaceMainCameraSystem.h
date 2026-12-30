#pragma once

#include "Scene/System.h"

namespace SDEngine::Scene
{
    // 再生中に、FaceMainCamera と Transform を持つエンティティの回転を書き、+Z を Main Camera から離れる向きにする。
    // UI の表は -Z の側なので、カメラから読める。上は、いつもワールドの +Y。
    // カメラの位置は、カメラの LocalToWorld（前のフレームの値）から読む。親のあるカメラでも正しい位置になる。
    // 向きは 1 フレーム遅れる。
    // 次のときは、回転を変えない。Main Camera が無い。カメラに LocalToWorld が無い。カメラと同じ位置にある。
    // カメラが真上か真下にある（上の向きが決まらない）。
    class FaceMainCameraSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;
    };
}
