#pragma once

#include <cstdint>
#include <vector>

#include "Scene/System.h"

namespace SDEngine
{
    // ECS の Image から、RenderExtractContext::ui を作る。UiLayoutSystem の結果を読むので、そのあとに動く。
    // 停止中の編集も画面に出すので「常に」動く。
    //
    // 入れるのは、配置の結果の visible が真で、enabled の Image。draw_order の順（奥から手前）に並べる。
    // 一覧は使い回し、定常状態ではヒープを確保しない。
    class UiExtractSystem final : public Scene::ISystem
    {
      public:
        void Update(Scene::SystemContext& context) override;

      private:
        // images と同じ並びの draw_order。並べ替えに使う。毎フレームの確保を避けるため、使い回す。
        std::vector<uint32_t> order;
    };
}
