#pragma once

#include <cstdint>
#include <memory>

#include "Scene/Scene.h"

namespace SDEngine::Scene
{
    // 今の Scene を持つ。Scene はコピーも移動もしない（FR-ECS-01）ので、全体送りと停止の入れ替えは unique_ptr の
    // 持ち替えで行う（FR-EDT-14）。ほかのコードは Get() の Scene& をフレームをまたいで持たない。
    class SceneHolder
    {
      public:
        explicit SceneHolder(std::unique_ptr<Scene> scene);

        [[nodiscard]] Scene& Get() noexcept;

        // フレームの先頭でだけ呼ぶ（そのフレームの Scene が途中で替わらないように）。古い Scene はここで捨てる。
        // 新しい Scene が null のときはバグとして止める。
        void Replace(std::unique_ptr<Scene> scene);

        // Replace を呼んだ回数。
        [[nodiscard]] uint32_t GetReplaceCount() const noexcept;

      private:
        std::unique_ptr<Scene> scene;
        uint32_t replace_count = 0;
    };
}
