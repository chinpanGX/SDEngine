#pragma once

#include <cstdint>
#include <memory>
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
        void BeginFrame();
        // このフレームで Find されなかった控えを消す。
        void EndFrame();
        // 並べた回数の合計。
        [[nodiscard]] uint32_t GetLayoutCount() const noexcept;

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

        std::unordered_map<Guid, Entry, GuidHash> entries;
        Asset::TextLayouter layouter;
        uint32_t layout_count = 0;
    };
}
