#pragma once

#include <cstdint>
#include <vector>

#include "RenderPipeline/UI/UiDrawList.h"
#include "Scene/System.h"

namespace SDEngine::Scene
{
    struct UiInputFieldDraw;
    struct UiLayoutResult;
}

namespace SDEngine
{
    // ECS の Image と Text から、RenderExtractContext::ui を作る。UiLayoutSystem の結果を読むので、そのあとに動く。
    // 停止中の編集も画面に出すので「常に」動く。
    //
    // 入れるのは、配置の結果の visible が真で、enabled の Image と Text。draw_order の順（奥から手前）に並べる。
    // 同じエンティティの Image と Text は、Image を奥にする。字の無い Text は入れない。
    // UiInputFieldDraw の付いた Text は、Text::text の代わりに、Input Field の選択、字、カーソルをこの順に入れる。
    // 選択とカーソルは、画像の無い UiImageItem にする。字が無くても、選択とカーソルは入れる。
    // 一覧は使い回し、定常状態ではヒープを確保しない。
    class UiExtractSystem final : public Scene::ISystem
    {
      public:
        void Update(Scene::SystemContext& context) override;
        // Text の字を並べた回数の合計。値が変わらないあいだは増えない。
        [[nodiscard]] uint32_t GetTextLayoutCount() const noexcept;

      private:
        // color は、字とカーソルの色（Text の色に、部品の色を掛けた値）。
        void AddInputField(const Scene::UiInputFieldDraw& draw, const Scene::UiLayoutResult& layout, Float4 color,
                           float screen_height);

        // 初めに集めた Image と同じ並びの draw_order。並べ替えに使う。毎フレームの確保を避けるため、使い回す。
        std::vector<uint32_t> order;
        // 画像と文字を 1 つの順にするための鍵。使い回す。
        struct DrawKey
        {
            uint32_t draw_order = 0;
            // 同じ draw_order の中の順。小さいほど奥。
            uint32_t sub_order = 0;
            RenderPipeline::UiDrawItem item;
        };
        std::vector<DrawKey> keys;
    };
}
