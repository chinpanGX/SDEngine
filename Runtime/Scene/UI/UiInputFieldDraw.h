#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Asset/Font/TextCaretMap.h"
#include "Core/Reflection/ValueTypes.h"
#include "Core/TextBoundary.h"
#include "Scene/UI/Text.h"
#include "Scene/UI/UiLayoutResult.h"

namespace SDEngine::Asset
{
    struct TextLayoutResult;
}

namespace SDEngine::Scene
{
    // Input Field が描くもの（ランタイム専用）。Text Component のエンティティに付ける。四角は pivot が原点。
    // selections、underlines、caret は、ずらす量を足したあとの値。描く側は、もう一度足さない。
    // これが付いた Text は、Text::text の代わりに layout の字を描く。
    struct UiInputFieldDraw
    {
        static constexpr bool DIGEST_UNTRACKED = true;

        // 並べられなかったときは空。carets の offset は、伏せる前の、並べた文字列の位置。
        // 変換中は、選択の前 + 変換中の文字 + 選択の後ろを並べるので、Input Field の文字の位置とは違う。
        std::shared_ptr<const Asset::TextLayoutResult> layout;
        // 字に足す、ずらす量。
        Vector2 offset;
        // 字、selections、underlines、caret の全部を切り取る四角。
        UiRect clip;
        std::vector<UiRect> selections;
        // 変換中の文字の下線。行ごとに 1 本。変換している文節は、太い下線に分ける。変換中は selections が空。
        std::vector<UiRect> underlines;
        // 点滅で消えているあいだと、入力中でないときは空。
        std::optional<UiRect> caret;
        bool visited = false;

        // 下は、UiInputFieldLayoutSystem だけが使う前の値。
        // 前に並べたときの値。どれかが変わったら並べ直す。
        struct LayoutInputs
        {
            // 伏せる前の文字。
            std::string text;
            // 変換中の文字と、表示で変換中の文字に替えた範囲。変換中でなければ、どちらも空。
            std::string composition;
            TextRange replaced;
            bool is_password = false;
            uint64_t font_id = 0;
            uint64_t fallback_id = 0;
            float font_size = 0.0f;
            // Text Component の四角の大きさ。
            Vector2 size;
            TextHorizontalAlignment horizontal = TextHorizontalAlignment::Left;
            TextVerticalAlignment vertical = TextVerticalAlignment::Top;
            bool wrap = false;
            float line_spacing = 1.0f;
        };
        // 空なら、まだ並べていない。
        std::optional<LayoutInputs> layout_inputs;
        // 点滅を 0 秒に戻すかを決める。
        bool was_editing = false;
        Asset::TextCaretPosition previous_caret;
        TextRange previous_selection;
    };
}
