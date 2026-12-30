#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "Core/Guid.h"
#include "RenderPipeline/UI/UiDrawList.h"
#include "Scene/System.h"

namespace SDEngine::Scene
{
    struct UiInputFieldDraw;
    struct UiLayoutResult;
    class Scene;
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
    // World Space の Canvas（UiWorldCanvas を持つ根の Canvas）の下の要素は、画面の UI とは別の一覧
    // （world_images、world_texts、world_order）に入れ、Canvas ごとの範囲と行列を world_canvases に入れる。
    // 行列に有限でない値がある Canvas の要素は、どちらの一覧にも入れない。
    // World Space の Canvas の下の、見えている Image か Text を持つ要素は、クリックで選ぶ四角
    // （world_pick_items、world_pick_canvases）にも入れる。字の無い Text も入れる。1 つの要素から 1 つだけ作る。
    // 一覧は使い回し、定常状態ではヒープを確保しない。
    class UiExtractSystem final : public Scene::ISystem
    {
      public:
        void Update(Scene::SystemContext& context) override;
        // Text の字を並べた回数の合計。値が変わらないあいだは増えない。
        [[nodiscard]] uint32_t GetTextLayoutCount() const noexcept;

      private:
        // 画像と文字を 1 つの順にするための鍵。
        struct DrawKey
        {
            uint32_t draw_order = 0;
            // 同じ draw_order の中の順。小さいほど奥。
            uint32_t sub_order = 0;
            RenderPipeline::UiDrawItem item;
            // world_roots の番号。World Space の鍵だけが使う。
            uint32_t canvas = 0;
        };

        // このフレームの World Space の根の Canvas。
        struct WorldRoot
        {
            Guid guid;
            // 行列が有限か。偽なら、下の要素を描かない。
            bool is_drawable = false;
            // first と count は入れない。height は Canvas の高さ（px の Y を反転する基準）。
            float height = 0.0f;
            RenderPipeline::UiWorldCanvasItem item;
        };

        // 要素を入れる先。画面の UI か、World Space の Canvas の 1 枚。
        struct Target
        {
            std::vector<RenderPipeline::UiImageItem>* images = nullptr;
            std::vector<RenderPipeline::UiTextItem>* texts = nullptr;
            std::vector<DrawKey>* keys = nullptr;
            // px の Y を反転する基準。画面の UI では画面の高さ、World Space では Canvas の高さ。
            float height = 0.0f;
            uint32_t canvas = 0;
            bool is_world = false;
        };

        // 選ぶ四角を、draw_order の順に並べるための控え。
        struct PickKey
        {
            uint32_t draw_order = 0;
            // world_roots の番号。
            uint32_t canvas = 0;
            RenderPipeline::UiPickItem item;
        };

        void CollectWorldRoots(Scene::Scene& scene);
        // World Space の UI の、選ぶ四角の一覧を作る。CollectWorldRoots のあとに呼ぶ。
        void CollectPickItems(Scene::Scene& scene);
        // 描かない要素（行列が有限でない World Space の Canvas の下）では空。
        [[nodiscard]] std::optional<Target> FindTarget(const Scene::UiLayoutResult& layout, float screen_height);
        // color は、字とカーソルの色（Text の色に、部品の色を掛けた値）。
        void AddInputField(const Scene::UiInputFieldDraw& draw, const Scene::UiLayoutResult& layout, Float4 color,
                           const Target& target);

        // 初めに集めた Image と同じ並びの draw_order。並べ替えに使う。毎フレームの確保を避けるため、使い回す。
        std::vector<uint32_t> order;
        // 使い回す。
        std::vector<DrawKey> keys;
        std::vector<DrawKey> world_keys;
        std::vector<WorldRoot> world_roots;
        std::vector<PickKey> pick_keys;
    };
}
