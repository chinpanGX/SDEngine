#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>

#include "Asset/Font/TextLayout.h"
#include "Core/Guid.h"
#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Asset
{
    class FontLibrary;
}

namespace SDEngine::Scene
{
    struct Text;
}

namespace SDEngine
{
    // Text の字の並びを、エンティティごとに覚える。並びに効く値が変わったときだけ、並べ直す。
    // 並びは UI の単位で求めるので、色、位置、回転、拡大、Canvas の倍率は、並びに効かない。
    // 作ったスレッドだけで使う。
    class UiTextCache
    {
      public:
        // 値が前と同じなら、前の結果を返す。フォントが無いか並べられないときは nullptr。
        // size は、四角の幅と高さ（UI の単位）。
        [[nodiscard]] std::shared_ptr<const Asset::TextLayoutResult> Find(const Guid& entity, const Scene::Text& text,
                                                                          Vector2 size, Asset::FontLibrary& fonts);
        // 折り返さないときの幅（UI の単位）。フォントが無いか並べられないときは 0。
        // 大きさの控えは、並びの控えとは別に持つ。配置の途中の幅と、最後の四角が、1 つの控えを取り合わないため。
        [[nodiscard]] float MeasureWidth(const Guid& entity, const Scene::Text& text, Asset::FontLibrary& fonts);
        // width で折り返したときの高さ（UI の単位）。Wrap が偽なら、width は効かない。
        [[nodiscard]] float MeasureHeight(const Guid& entity, const Scene::Text& text, float width,
                                          Asset::FontLibrary& fonts);
        // 並びの控えの印だけを戻す。大きさは、配置がこれより前に測るので、ここでは触らない。
        void BeginFrame();
        // このフレームで Find されなかった並びの控えと、前の EndFrame のあとに測られなかった大きさの控えを消す。
        void EndFrame();
        // 並べた回数の合計。
        [[nodiscard]] uint32_t GetLayoutCount() const noexcept;
        // 測るために字を並べた回数の合計。
        [[nodiscard]] uint32_t GetMeasureCount() const noexcept;

      private:
        struct Entry
        {
            std::string text;
            // フォントは差し替わると番号が変わるので、参照ではなく番号を比べる。
            uint64_t font_id = 0;
            uint64_t fallback_id = 0;
            float font_size = 0.0f;
            Vector2 size;
            Asset::TextHorizontalAlignment horizontal = Asset::TextHorizontalAlignment::Left;
            Asset::TextVerticalAlignment vertical = Asset::TextVerticalAlignment::Top;
            bool wrap = true;
            Asset::TextOverflow overflow = Asset::TextOverflow::Overflow;
            float line_spacing = 1.0f;
            // 並べられなかったときは nullptr。失敗も覚えて、同じ値で並べ直さない。
            std::shared_ptr<const Asset::TextLayoutResult> layout;
            bool is_used = false;
        };

        // 揃え、Overflow、四角の高さ、色は、大きさに効かないので比べない。
        struct MeasureEntry
        {
            std::string text;
            uint64_t font_id = 0;
            uint64_t fallback_id = 0;
            float font_size = 0.0f;
            bool wrap = true;
            float line_spacing = 1.0f;
            bool has_width = false;
            float width = 0.0f;
            bool has_height = false;
            // height を測ったときの幅。
            float height_width = 0.0f;
            float height = 0.0f;
            bool is_used = false;
        };

        // 幅を測るときは、width は空。
        float Measure(const Guid& entity, const Scene::Text& text, std::optional<float> width,
                      Asset::FontLibrary& fonts);

        std::unordered_map<Guid, Entry, GuidHash> entries;
        std::unordered_map<Guid, MeasureEntry, GuidHash> measures;
        Asset::TextLayouter layouter;
        uint32_t layout_count = 0;
        uint32_t measure_count = 0;
    };
}
