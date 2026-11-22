#pragma once

#include <cstdint>

namespace SDEngine::Scene
{
    class Scene;

    // システムの Update に渡す、そのフレームの情報。
    // Scene& はフレームごとに渡し、システムは持ち続けない（FR-EDT-14 の全体送りで Scene を持ち替えるため）。
    // 時間は FR-TIME-03 で中身を決める。それまでは実際の経過時間とフレーム番号。
    struct SystemContext
    {
        Scene& scene;
        double delta_seconds = 0.0;
        uint64_t frame_index = 0;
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
