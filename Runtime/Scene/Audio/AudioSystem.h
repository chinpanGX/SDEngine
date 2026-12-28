#pragma once

#include "Scene/System.h"

namespace SDEngine::Scene
{
    // Audio Source の値を声へ渡し、音をフレームに 1 回進める。スクリプトが書いた値をそのフレームで使うので、
    // Presentation の最後に動く。再生していないフレームとコマ送りのフレームでは、声を、位置を保って止める。
    // Audio Source が 1 つも無いシーンでは、AudioEngine を作らない。
    class AudioSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;
    };
}
