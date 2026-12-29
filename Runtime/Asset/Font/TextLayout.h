#pragma once

#include <cstdint>
#include <memory>
#include <string_view>
#include <unordered_set>
#include <vector>

#include "Asset/Font/FontFace.h"
#include "Asset/Font/TextCaretMap.h"
#include "Core/Math.h"
#include "Core/Result.h"

namespace SDEngine::Asset
{
    enum class TextHorizontalAlignment : uint32_t
    {
        Left,
        Center,
        Right,
    };

    enum class TextVerticalAlignment : uint32_t
    {
        Top,
        Middle,
        Bottom,
    };

    // 枠からはみ出す字の扱い。Ellipsis は、切った行の終わりに「…」を付ける。
    enum class TextOverflow : uint32_t
    {
        Overflow,
        Truncate,
        Ellipsis,
    };

    // 長さの単位は UI の単位。負と有限でない width、height、line_spacing は 0 とみなす。
    struct TextLayoutDesc
    {
        std::shared_ptr<const FontFace> font;
        // font に無い字に使う。FontLibrary の内蔵のフォントを渡す。
        std::shared_ptr<const FontFace> fallback_font;
        // 0 以下と有限でない値では、字の無い結果になる。
        float font_size = 14.0f;
        float width = 0.0f;
        float height = 0.0f;
        TextHorizontalAlignment horizontal = TextHorizontalAlignment::Left;
        TextVerticalAlignment vertical = TextVerticalAlignment::Top;
        bool wrap = true;
        TextOverflow overflow = TextOverflow::Overflow;
        float line_spacing = 1.0f;
        // 真のときだけ、TextLayoutResult::carets を作る。字を出すだけの呼び出しで、使わない一覧を作らないため。
        bool with_carets = false;
    };

    struct PositionedGlyph
    {
        // TextLayoutResult::fonts の添字。
        uint32_t font_index = 0;
        uint32_t glyph_index = 0;
        // 字の基準点（ベースラインの左端）。枠の左下が原点で、Y が上。単位は UI の単位。
        Float2 position;
        // 字の形を囲む四角の左下と右上。座標は position と同じ。形の無い字（空白）は、2 つとも position。
        Float2 ink_min;
        Float2 ink_max;
    };

    struct TextLayoutResult
    {
        // 0 が font、1 が fallback_font。同じフォントのときも 2 つ入れる。
        std::vector<std::shared_ptr<const FontFace>> fonts;
        std::vector<PositionedGlyph> glyphs;
        // 使った字の大きさ（上限で丸めたあと）。
        float font_size = 0.0f;
        // 切り捨てる前の行の数。
        uint32_t line_count = 0;
        // 折り返さないときの幅と、今の幅で折り返したときの高さ。
        Float2 preferred_size;
        // 字の間の位置。枠で切り捨てた行は入れない。offset は、渡した text の位置。
        TextCaretMap carets;
    };

    // 警告を出した組を覚える。作ったスレッドだけで使う。
    class TextLayouter
    {
      public:
        static constexpr float MAX_FONT_SIZE = 10000.0f;

        // font か fallback_font が無いときは E_INVALIDARG。text は UTF-8。
        [[nodiscard]] Result<TextLayoutResult> Layout(std::string_view text, const TextLayoutDesc& desc);

      private:
        // 警告を出した、フォントの GetId() と字の組。
        std::unordered_set<uint64_t> warned_glyphs;
    };
}
