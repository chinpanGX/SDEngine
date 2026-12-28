#pragma once

#include <vector>

#include "Core/Guid.h"
#include "Scene/System.h"
#include "Scene/UI/UiDrivenAnchors.h"

namespace SDEngine::Scene
{
    // スクリプトが書き換えたあとの value を範囲と整数に直し、塗りとつまみの UiDrivenAnchors に位置を書く。
    // 値を直すのは再生中だけ。停止中は、編集した値を変えずに、塗りとつまみだけを合わせる。
    class UiSliderVisualSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;

      private:
        struct MissingAnchors
        {
            Guid part;
            UiDrivenAnchors anchors;
        };

        void WriteAnchors(Scene& scene, const Guid& part, const UiDrivenAnchors& anchors);

        // 毎フレーム確保しないように、使い回す。
        std::vector<MissingAnchors> missing;
        std::vector<Guid> stale;
    };
}
