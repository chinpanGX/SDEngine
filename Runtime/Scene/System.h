#pragma once

#include "Scene/FrameTime.h"

namespace SDEngine::Scene
{
    class Scene;

    // システムの Update に渡す、そのフレームの情報。
    // Scene& はフレームごとに渡し、システムは持ち続けない（FR-EDT-14 の全体送りで Scene を持ち替えるため）。
    // time の経過時間は、Time Scale を掛けたあと（FR-TIME-03）。
    struct SystemContext
    {
        Scene& scene;
        FrameTime time;
    };

    class ISystem
    {
      public:
        ISystem() = default;
        ISystem(const ISystem&) = delete;
        ISystem& operator=(const ISystem&) = delete;
        virtual ~ISystem() = default;

        virtual void Update(SystemContext& context) = 0;
    };
}
