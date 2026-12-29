#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/Font/FontFace.h"
#include "Asset/Font/TextLayout.h"
#include "Core/Log.h"

namespace
{
    using SDEngine::Asset::FontFace;
    using SDEngine::Asset::PositionedGlyph;
    using SDEngine::Asset::TextHorizontalAlignment;
    using SDEngine::Asset::TextLayoutDesc;
    using SDEngine::Asset::TextLayouter;
    using SDEngine::Asset::TextLayoutResult;
    using SDEngine::Asset::TextOverflow;
    using SDEngine::Asset::TextVerticalAlignment;

    constexpr float TOLERANCE = 0.01f;
    // Noto Sans JP の字の番号。
    constexpr uint32_t GLYPH_LATIN_A = 34;
    constexpr uint32_t GLYPH_ELLIPSIS = 479;
    constexpr uint32_t GLYPH_COMMA = 1139;
    constexpr uint32_t GLYPH_FULL_STOP = 1140;
    constexpr uint32_t GLYPH_HIRAGANA_A = 1203;
    // Material Symbols Outlined の「A」。
    constexpr uint32_t GLYPH_SYMBOLS_LATIN_A = 6616;
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();

    constexpr std::array HORIZONTALS = {TextHorizontalAlignment::Left, TextHorizontalAlignment::Center,
                                        TextHorizontalAlignment::Right};
    constexpr std::array VERTICALS = {TextVerticalAlignment::Top, TextVerticalAlignment::Middle,
                                      TextVerticalAlignment::Bottom};

    std::shared_ptr<const FontFace> LoadFont(std::string_view relative)
    {
        std::ifstream stream(std::filesystem::path(SDENGINE_TESTS_DIR) / ".." / relative, std::ios::binary);
        REQUIRE(stream.is_open());
        const std::vector<char> text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
        auto face = FontFace::Create({text.begin(), text.end()});
        REQUIRE(face.has_value());
        return *face;
    }

    const std::shared_ptr<const FontFace>& Noto()
    {
        static const std::shared_ptr<const FontFace> face = LoadFont("Runtime/Resources/Fonts/NotoSansJP-Regular.ttf");
        return face;
    }

    // 「A」があり、「あ」が無いフォント。
    const std::shared_ptr<const FontFace>& Symbols()
    {
        static const std::shared_ptr<const FontFace> face = LoadFont("Editor/Editor/Fonts/MaterialSymbolsOutlined.ttf");
        return face;
    }

    TextLayoutDesc Box(float width, float height, float font_size = 100.0f)
    {
        return {.font = Noto(), .fallback_font = Noto(), .font_size = font_size, .width = width, .height = height};
    }

    TextLayoutResult Layout(std::string_view text, const TextLayoutDesc& desc)
    {
        TextLayouter layouter;
        auto result = layouter.Layout(text, desc);
        REQUIRE(result.has_value());
        return *std::move(result);
    }

    // ベースラインの高さが同じ字を 1 行にまとめる。
    std::vector<std::vector<PositionedGlyph>> SplitLines(const TextLayoutResult& result)
    {
        std::vector<std::vector<PositionedGlyph>> lines;
        for (const PositionedGlyph& glyph : result.glyphs)
        {
            if (lines.empty() || std::abs(lines.back().front().position.y - glyph.position.y) > TOLERANCE)
            {
                lines.emplace_back();
            }
            lines.back().push_back(glyph);
        }
        return lines;
    }

    void CheckNear(float actual, float expected)
    {
        CHECK(std::abs(actual - expected) <= TOLERANCE);
    }

    void CheckPosition(const PositionedGlyph& glyph, float x, float y)
    {
        CAPTURE(glyph.position.x);
        CAPTURE(glyph.position.y);
        CheckNear(glyph.position.x, x);
        CheckNear(glyph.position.y, y);
    }

    bool HasEllipsis(const TextLayoutResult& result)
    {
        return std::ranges::contains(result.glyphs, GLYPH_ELLIPSIS, &PositionedGlyph::glyph_index);
    }

    // Asset のカテゴリの警告を数える。ほかのテストのログが混ざらないよう、作ってから壊すまでだけ数える。
    class WarningCounter
    {
      public:
        WarningCounter()
        {
            this->handle = SDEngine::AddLogSink([this](const SDEngine::LogEntry& entry) {
                if (entry.category == "Asset" && entry.level == SDEngine::LogLevel::Warning)
                {
                    const std::scoped_lock lock(this->mutex);
                    this->warnings.push_back(entry.message);
                }
            });
        }

        ~WarningCounter()
        {
            SDEngine::RemoveLogSink(this->handle);
        }

        WarningCounter(const WarningCounter&) = delete;
        WarningCounter& operator=(const WarningCounter&) = delete;

        [[nodiscard]] std::vector<std::string> GetWarnings()
        {
            const std::scoped_lock lock(this->mutex);
            return this->warnings;
        }

      private:
        SDEngine::LogSinkHandle handle = 0;
        std::mutex mutex;
        std::vector<std::string> warnings;
    };
}

TEST_SUITE("TextLayout")
{
    TEST_CASE("the same input gives the same positions")
    {
        constexpr std::string_view TEXT = "吾輩は猫である。名前はまだ無い。ABC";
        const TextLayoutResult first = Layout(TEXT, Box(450.0f, 1000.0f));
        const TextLayoutResult second = Layout(TEXT, Box(450.0f, 1000.0f));
        CHECK(first.glyphs.size() == 19);
        REQUIRE(first.glyphs.size() == second.glyphs.size());
        for (size_t index = 0; index < first.glyphs.size(); ++index)
        {
            CHECK(first.glyphs[index].font_index == second.glyphs[index].font_index);
            CHECK(first.glyphs[index].glyph_index == second.glyphs[index].glyph_index);
            CHECK(first.glyphs[index].position.x == second.glyphs[index].position.x);
            CHECK(first.glyphs[index].position.y == second.glyphs[index].position.y);
        }
    }

    TEST_CASE("punctuation does not start a line")
    {
        struct Case
        {
            std::string_view text;
            uint32_t punctuation;
        };
        for (const Case& item : {Case{"あああああ。ああ", GLYPH_FULL_STOP}, Case{"あああああ、ああ", GLYPH_COMMA}})
        {
            CAPTURE(item.text);
            const auto lines = SplitLines(Layout(item.text, Box(500.0f, 1000.0f)));
            REQUIRE(lines.size() == 2);
            CHECK(lines[0].size() == 4);
            REQUIRE(lines[1].size() == 4);
            CHECK(lines[1][0].glyph_index == GLYPH_HIRAGANA_A);
            CHECK(lines[1][1].glyph_index == item.punctuation);
            CHECK(lines[1][2].glyph_index == GLYPH_HIRAGANA_A);
            CHECK(lines[1][3].glyph_index == GLYPH_HIRAGANA_A);
        }
    }

    TEST_CASE("a long text wraps without leading punctuation")
    {
        // 句読点が行の頭に来ないのは、1 字と句読点が 1 行に入る幅のとき。
        // このフォントは「れ」と「。」の間をカーニングで広げる。大きさ 20 では「れ。」の幅が 40.2 になり、幅 40
        // に入らない。
        for (int32_t width = 41; width <= 200; ++width)
        {
            CAPTURE(width);
            const auto lines = SplitLines(
                Layout("春は、あけぼの。夏は、夜。秋は、夕暮れ。", Box(static_cast<float>(width), 1000.0f, 20.0f)));
            CHECK(lines.size() > 1);
            for (const auto& line : lines)
            {
                CHECK(line.front().glyph_index != GLYPH_COMMA);
                CHECK(line.front().glyph_index != GLYPH_FULL_STOP);
            }
        }
    }

    TEST_CASE("alignment matches the hand-computed positions")
    {
        constexpr std::array EXPECTED_X = {0.0f, 100.0f, 200.0f};
        constexpr std::array EXPECTED_Y = {84.0f, 56.4f, 28.8f};
        for (size_t column = 0; column < HORIZONTALS.size(); ++column)
        {
            for (size_t row = 0; row < VERTICALS.size(); ++row)
            {
                CAPTURE(column);
                CAPTURE(row);
                TextLayoutDesc desc = Box(300.0f, 200.0f);
                desc.horizontal = HORIZONTALS[column];
                desc.vertical = VERTICALS[row];
                const TextLayoutResult result = Layout("あ", desc);
                REQUIRE(result.glyphs.size() == 1);
                CHECK(result.glyphs[0].glyph_index == GLYPH_HIRAGANA_A);
                CheckPosition(result.glyphs[0], EXPECTED_X[column], EXPECTED_Y[row]);
            }
        }
    }

    TEST_CASE("line spacing scales the line advance")
    {
        TextLayoutDesc desc = Box(300.0f, 200.0f, 50.0f);
        desc.line_spacing = 1.5f;
        const TextLayoutResult result = Layout("あ\nあ", desc);
        REQUIRE(result.glyphs.size() == 2);
        CheckPosition(result.glyphs[0], 0.0f, 142.0f);
        CheckPosition(result.glyphs[1], 0.0f, 33.4f);
        CheckNear(result.preferred_size.x, 50.0f);
        CheckNear(result.preferred_size.y, 181.0f);
    }

    TEST_CASE("each line is aligned by its own width")
    {
        constexpr std::array<std::array<float, 2>, 3> EXPECTED_X = {{{0.0f, 0.0f}, {100.0f, 125.0f}, {200.0f, 250.0f}}};
        constexpr std::array<std::array<float, 2>, 3> EXPECTED_Y = {{{142.0f, 69.6f}, {114.4f, 42.0f}, {86.8f, 14.4f}}};
        for (size_t index = 0; index < HORIZONTALS.size(); ++index)
        {
            CAPTURE(index);
            TextLayoutDesc horizontal = Box(300.0f, 200.0f, 50.0f);
            horizontal.horizontal = HORIZONTALS[index];
            const auto columns = SplitLines(Layout("ああ\nあ", horizontal));
            REQUIRE(columns.size() == 2);
            CheckPosition(columns[0].front(), EXPECTED_X[index][0], EXPECTED_Y[0][0]);
            CheckPosition(columns[1].front(), EXPECTED_X[index][1], EXPECTED_Y[0][1]);

            TextLayoutDesc vertical = Box(300.0f, 200.0f, 50.0f);
            vertical.vertical = VERTICALS[index];
            const auto rows = SplitLines(Layout("ああ\nあ", vertical));
            REQUIRE(rows.size() == 2);
            CheckPosition(rows[0].front(), 0.0f, EXPECTED_Y[index][0]);
            CheckPosition(rows[1].front(), 0.0f, EXPECTED_Y[index][1]);
        }
    }

    TEST_CASE("trailing spaces do not move aligned text")
    {
        TextLayoutDesc desc = Box(300.0f, 200.0f);
        desc.horizontal = TextHorizontalAlignment::Right;
        const TextLayoutResult result = Layout("あ　　", desc);
        REQUIRE(!result.glyphs.empty());
        CHECK(result.glyphs[0].glyph_index == GLYPH_HIRAGANA_A);
        CheckNear(result.glyphs[0].position.x, 200.0f);
    }

    TEST_CASE("overflowing text keeps its alignment")
    {
        TextLayoutDesc desc = Box(100.0f, 200.0f);
        desc.wrap = false;
        desc.horizontal = TextHorizontalAlignment::Center;
        const TextLayoutResult center = Layout("あああ", desc);
        REQUIRE(center.glyphs.size() == 3);
        CheckNear(center.glyphs[0].position.x, -100.0f);
        desc.horizontal = TextHorizontalAlignment::Right;
        const TextLayoutResult right = Layout("あああ", desc);
        REQUIRE(right.glyphs.size() == 3);
        CheckNear(right.glyphs[0].position.x, -200.0f);
    }

    TEST_CASE("truncate drops glyphs outside the box")
    {
        TextLayoutDesc desc = Box(450.0f, 200.0f);
        desc.wrap = false;
        desc.overflow = TextOverflow::Truncate;
        const TextLayoutResult result = Layout("ああああああ", desc);
        REQUIRE(result.glyphs.size() == 4);
        CHECK(result.glyphs.back().position.x + 100.0f <= 400.0f + TOLERANCE);
    }

    TEST_CASE("truncate drops lines outside the box")
    {
        TextLayoutDesc desc = Box(200.0f, 300.0f);
        desc.overflow = TextOverflow::Truncate;
        const TextLayoutResult result = Layout("ああああああ", desc);
        REQUIRE(result.glyphs.size() == 4);
        CheckPosition(result.glyphs[0], 0.0f, 184.0f);
        CheckPosition(result.glyphs[1], 100.0f, 184.0f);
        CheckPosition(result.glyphs[2], 0.0f, 39.2f);
        CheckPosition(result.glyphs[3], 100.0f, 39.2f);
        CHECK(result.line_count == 3);
        CheckNear(result.preferred_size.x, 600.0f);
        CheckNear(result.preferred_size.y, 434.4f);
    }

    TEST_CASE("ellipsis ends the cut line")
    {
        TextLayoutDesc desc = Box(450.0f, 200.0f);
        desc.wrap = false;
        desc.overflow = TextOverflow::Ellipsis;
        const TextLayoutResult one_line = Layout("ああああああ", desc);
        REQUIRE(one_line.glyphs.size() == 4);
        for (size_t index = 0; index < 4; ++index)
        {
            CHECK(one_line.glyphs[index].glyph_index == (index < 3 ? GLYPH_HIRAGANA_A : GLYPH_ELLIPSIS));
            CheckPosition(one_line.glyphs[index], 100.0f * static_cast<float>(index), 84.0f);
        }

        desc = Box(200.0f, 300.0f);
        desc.overflow = TextOverflow::Ellipsis;
        const TextLayoutResult two_lines = Layout("ああああああ", desc);
        REQUIRE(two_lines.glyphs.size() == 4);
        for (size_t index = 0; index < 4; ++index)
        {
            CHECK(two_lines.glyphs[index].glyph_index == (index < 3 ? GLYPH_HIRAGANA_A : GLYPH_ELLIPSIS));
        }
        CheckPosition(two_lines.glyphs[0], 0.0f, 184.0f);
        CheckPosition(two_lines.glyphs[1], 100.0f, 184.0f);
        CheckPosition(two_lines.glyphs[2], 0.0f, 39.2f);
        CheckPosition(two_lines.glyphs[3], 100.0f, 39.2f);
    }

    TEST_CASE("a cut line is aligned by its cut width")
    {
        for (const TextOverflow overflow : {TextOverflow::Truncate, TextOverflow::Ellipsis})
        {
            for (const TextHorizontalAlignment horizontal :
                 {TextHorizontalAlignment::Center, TextHorizontalAlignment::Right})
            {
                TextLayoutDesc desc = Box(450.0f, 200.0f);
                desc.wrap = false;
                desc.overflow = overflow;
                desc.horizontal = horizontal;
                const TextLayoutResult result = Layout("ああああああ", desc);
                REQUIRE(result.glyphs.size() == 4);
                const float left = horizontal == TextHorizontalAlignment::Center ? 25.0f : 50.0f;
                for (size_t index = 0; index < 4; ++index)
                {
                    CheckNear(result.glyphs[index].position.x, left + 100.0f * static_cast<float>(index));
                }
                CHECK((result.glyphs.back().glyph_index == GLYPH_ELLIPSIS) == (overflow == TextOverflow::Ellipsis));
            }
        }
    }

    TEST_CASE("a fitting text has no ellipsis")
    {
        TextLayoutDesc desc = Box(200.0f, 144.8f);
        desc.overflow = TextOverflow::Ellipsis;
        const TextLayoutResult fitting = Layout("ああ", desc);
        CHECK(fitting.glyphs.size() == 2);
        CHECK_FALSE(HasEllipsis(fitting));

        desc.width = 100.0f;
        desc.height = 200.0f;
        const TextLayoutResult spaces = Layout("あ　　", desc);
        REQUIRE(spaces.glyphs.size() == 1);
        CHECK(spaces.glyphs[0].glyph_index == GLYPH_HIRAGANA_A);
        CheckNear(spaces.glyphs[0].position.x, 0.0f);
    }

    TEST_CASE("a box smaller than one line shows nothing")
    {
        for (const TextOverflow overflow : {TextOverflow::Truncate, TextOverflow::Ellipsis})
        {
            TextLayoutDesc desc = Box(100.0f, 100.0f);
            desc.overflow = overflow;
            CHECK(Layout("あ", desc).glyphs.empty());
        }
    }

    TEST_CASE("an ellipsis wider than the box shows nothing")
    {
        TextLayoutDesc desc = Box(50.0f, 200.0f);
        desc.wrap = false;
        desc.overflow = TextOverflow::Ellipsis;
        CHECK(Layout("あああ", desc).glyphs.empty());
    }

    TEST_CASE("a zero width puts one glyph on each line")
    {
        TextLayoutDesc desc = Box(0.0f, 500.0f);
        const TextLayoutResult overflow = Layout("あああ", desc);
        CHECK(overflow.line_count == 3);
        REQUIRE(overflow.glyphs.size() == 3);
        CheckPosition(overflow.glyphs[0], 0.0f, 384.0f);
        CheckPosition(overflow.glyphs[1], 0.0f, 239.2f);
        CheckPosition(overflow.glyphs[2], 0.0f, 94.4f);

        const TextLayoutResult punctuation = Layout("あ。", desc);
        CHECK(punctuation.line_count == 2);
        CHECK(punctuation.glyphs.size() == 2);

        desc.overflow = TextOverflow::Truncate;
        const TextLayoutResult truncate = Layout("あああ", desc);
        CHECK(truncate.line_count == 3);
        CHECK(truncate.glyphs.empty());
    }

    TEST_CASE("a long word wraps inside the box")
    {
        const TextLayoutResult result = Layout(std::string(20, 'A'), Box(100.0f, 200.0f, 20.0f));
        CHECK(result.glyphs.size() == 20);
        CHECK(result.line_count == 3);
        const auto lines = SplitLines(result);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].size() == 8);
        CHECK(lines[1].size() == 8);
        CHECK(lines[2].size() == 4);
        for (const auto& line : lines)
        {
            CheckNear(line.front().position.x, 0.0f);
            CHECK(line.back().position.x + 12.16f <= 100.01f);
        }
    }

    TEST_CASE("missing glyphs use the fallback font")
    {
        WarningCounter counter;
        TextLayoutDesc desc = Box(1000.0f, 200.0f);
        desc.font = Symbols();
        const TextLayoutResult result = Layout("Aあ", desc);
        REQUIRE(result.fonts.size() == 2);
        CHECK(result.fonts[0] == Symbols());
        CHECK(result.fonts[1] == Noto());
        REQUIRE(result.glyphs.size() == 2);
        CHECK(result.glyphs[0].font_index == 0);
        CHECK(result.glyphs[0].glyph_index == GLYPH_SYMBOLS_LATIN_A);
        CHECK(result.glyphs[1].font_index == 1);
        CHECK(result.glyphs[1].glyph_index == GLYPH_HIRAGANA_A);
        CHECK(counter.GetWarnings().empty());
    }

    TEST_CASE("glyphs in neither font become a box with one warning")
    {
        WarningCounter counter;
        TextLayouter layouter;
        TextLayoutDesc desc = Box(1000.0f, 200.0f);
        const auto check_boxes = [&] {
            const auto result = layouter.Layout("가😀가", desc);
            REQUIRE(result.has_value());
            REQUIRE(result->glyphs.size() == 3);
            for (const PositionedGlyph& glyph : result->glyphs)
            {
                CHECK(glyph.font_index == 1);
                CHECK(glyph.glyph_index == 0);
            }
        };
        check_boxes();
        const std::vector<std::string> warnings = counter.GetWarnings();
        REQUIRE(warnings.size() == 2);
        CHECK(warnings[0].ends_with("フォントに無い字を四角で描く: U+AC00"));
        CHECK(warnings[1].ends_with("フォントに無い字を四角で描く: U+1F600"));
        check_boxes();
        CHECK(counter.GetWarnings().size() == 2);
        desc.font = Symbols();
        check_boxes();
        CHECK(counter.GetWarnings().size() == 4);
    }

    TEST_CASE("invisible characters are neither drawn nor warned")
    {
        WarningCounter counter;
        const TextLayoutResult result = Layout("A\u200BA\uFE0F", Box(1000.0f, 200.0f));
        REQUIRE(result.glyphs.size() == 2);
        CHECK(result.glyphs[0].glyph_index == GLYPH_LATIN_A);
        CHECK(result.glyphs[1].glyph_index == GLYPH_LATIN_A);
        // 「A」の幅は 60.8。見えない字は、すき間も作らない。
        CheckNear(result.glyphs[1].position.x, 60.8f);
        CHECK(counter.GetWarnings().empty());
    }

    TEST_CASE("empty and newline-only texts")
    {
        struct Case
        {
            std::string_view text;
            uint32_t line_count;
            float height;
        };
        for (const Case& item : {Case{"", 1, 144.8f}, Case{"\n", 2, 289.6f}, Case{"\r\n", 2, 289.6f}})
        {
            CAPTURE(item.line_count);
            const TextLayoutResult result = Layout(item.text, Box(300.0f, 200.0f));
            CHECK(result.glyphs.empty());
            CHECK(result.line_count == item.line_count);
            CheckNear(result.preferred_size.y, item.height);
        }
    }

    TEST_CASE("invalid utf-8 does not crash")
    {
        const TextLayoutDesc desc = Box(1000.0f, 200.0f);
        TextLayouter layouter;
        CHECK(layouter.Layout("\xE3\x81", desc).has_value());
        CHECK(layouter.Layout("\xED\xA0\x80", desc).has_value());
        const TextLayoutResult result = Layout("\xFF"
                                               "A",
                                               desc);
        REQUIRE(result.glyphs.size() == 2);
        CHECK(result.glyphs[0].glyph_index == 0);
        CHECK(result.glyphs[1].glyph_index == GLYPH_LATIN_A);
    }

    TEST_CASE("extreme sizes are clamped")
    {
        CHECK(Layout("あ", Box(300.0f, 200.0f, 1e9f)).font_size == TextLayouter::MAX_FONT_SIZE);
        for (const float font_size : {0.0f, -1.0f, NOT_A_NUMBER})
        {
            CAPTURE(font_size);
            const TextLayoutResult result = Layout("あ", Box(300.0f, 200.0f, font_size));
            CHECK(result.glyphs.empty());
            CHECK(result.line_count == 0);
            CHECK(result.preferred_size.x == 0.0f);
            CHECK(result.preferred_size.y == 0.0f);
        }
        const TextLayoutResult result = Layout("あ", Box(NOT_A_NUMBER, 200.0f));
        REQUIRE(result.glyphs.size() == 1);
        CheckPosition(result.glyphs[0], 0.0f, 84.0f);
    }

    TEST_CASE("right-to-left text does not crash")
    {
        TextLayouter layouter;
        CHECK(layouter.Layout("\u05D0\u05D0\u05D0A", Box(1000.0f, 200.0f)).has_value());
    }

    TEST_CASE("a missing font is an error")
    {
        TextLayouter layouter;
        TextLayoutDesc no_font = Box(300.0f, 200.0f);
        no_font.font = nullptr;
        const auto without_font = layouter.Layout("あ", no_font);
        REQUIRE_FALSE(without_font.has_value());
        CHECK(without_font.error() == E_INVALIDARG);

        TextLayoutDesc no_fallback = Box(300.0f, 200.0f);
        no_fallback.fallback_font = nullptr;
        const auto without_fallback = layouter.Layout("あ", no_fallback);
        REQUIRE_FALSE(without_fallback.has_value());
        CHECK(without_fallback.error() == E_INVALIDARG);
    }
}

TEST_SUITE("TextLayout")
{
    TEST_CASE("glyph ink box matches the font")
    {
        constexpr float INK_TOLERANCE = 0.01f;
        TextLayoutDesc desc = Box(400.0f, 200.0f);
        desc.wrap = false;
        const TextLayoutResult result = Layout("■　", desc);
        REQUIRE(!result.glyphs.empty());

        // 「■」の形は、em の値で x が 0.1〜0.9、y が -0.02〜0.78。基準点は (0, 200 - 116)。
        // 送り幅を使う実装では、x が 0〜100 になる。
        const PositionedGlyph& square = result.glyphs[0];
        CHECK(std::abs(square.ink_min.x - 10.0f) <= INK_TOLERANCE);
        CHECK(std::abs(square.ink_min.y - 82.0f) <= INK_TOLERANCE);
        CHECK(std::abs(square.ink_max.x - 90.0f) <= INK_TOLERANCE);
        CHECK(std::abs(square.ink_max.y - 162.0f) <= INK_TOLERANCE);
        // 形の無い字は、大きさ 0 の四角にする。
        for (size_t index = 1; index < result.glyphs.size(); ++index)
        {
            CAPTURE(index);
            CHECK(result.glyphs[index].ink_min == result.glyphs[index].position);
            CHECK(result.glyphs[index].ink_max == result.glyphs[index].position);
        }
    }
}

TEST_SUITE("TextLayout")
{
    TEST_CASE("text layout: caret stops of one line")
    {
        constexpr float CARET_TOLERANCE = 0.05f;
        TextLayoutDesc desc = Box(200.0f, 30.0f, 20.0f);
        desc.wrap = false;
        desc.with_carets = true;
        const TextLayoutResult result = Layout("田中 ", desc);

        // 終わりの空白を除く実装では、最後の位置が 40 のままになる。
        constexpr std::array<uint32_t, 4> OFFSETS = {0, 3, 6, 7};
        constexpr std::array<float, 4> POSITIONS = {0.0f, 20.0f, 40.0f, 44.48f};
        REQUIRE(result.carets.stops.size() == OFFSETS.size());
        for (size_t index = 0; index < OFFSETS.size(); ++index)
        {
            CAPTURE(index);
            CHECK(result.carets.stops[index].offset == OFFSETS[index]);
            CHECK(std::abs(result.carets.stops[index].x - POSITIONS[index]) <= CARET_TOLERANCE);
        }
        REQUIRE(result.carets.lines.size() == 1);
        CHECK(result.carets.lines[0].first == 0);
        CHECK(result.carets.lines[0].last == 3);
        CHECK(result.carets.lines[0].top > result.carets.lines[0].bottom);
    }

    TEST_CASE("text layout: caret stops of wrapped and empty lines")
    {
        TextLayoutDesc desc = Box(70.0f, 100.0f, 20.0f);
        desc.with_carets = true;

        const TextLayoutResult wrapped = Layout("田中一二三", desc);
        REQUIRE(wrapped.carets.lines.size() == 2);
        CHECK(wrapped.carets.stops[wrapped.carets.lines[0].first].offset == 0);
        CHECK(wrapped.carets.stops[wrapped.carets.lines[0].last].offset == 9);
        CHECK(wrapped.carets.stops[wrapped.carets.lines[1].first].offset == 9);
        CHECK(wrapped.carets.stops[wrapped.carets.lines[1].first].x == doctest::Approx(0.0f));
        CHECK(wrapped.carets.stops[wrapped.carets.lines[1].last].offset == 15);
        CHECK(wrapped.carets.lines[1].top < wrapped.carets.lines[0].top);

        // 改行のあとの行を作らない実装では、1 行になる。
        const TextLayoutResult newline = Layout("a\n", desc);
        REQUIRE(newline.carets.lines.size() == 2);
        CHECK(newline.carets.stops[newline.carets.lines[0].last].offset == 1);
        CHECK(newline.carets.lines[1].first == newline.carets.lines[1].last);
        CHECK(newline.carets.stops[newline.carets.lines[1].first].offset == 2);

        const TextLayoutResult empty = Layout("", desc);
        REQUIRE(empty.carets.lines.size() == 1);
        REQUIRE(empty.carets.stops.size() == 1);
        CHECK(empty.carets.stops[0].offset == 0);
        CHECK(empty.carets.stops[0].x == doctest::Approx(0.0f));

        // 空の行の横の位置は、揃えに従う。
        desc.horizontal = TextHorizontalAlignment::Right;
        CHECK(Layout("", desc).carets.stops[0].x == doctest::Approx(70.0f));
        desc.horizontal = TextHorizontalAlignment::Center;
        CHECK(Layout("", desc).carets.stops[0].x == doctest::Approx(35.0f));

        desc.font_size = 0.0f;
        CHECK(Layout("田中", desc).carets.lines.empty());
    }

    TEST_CASE("text layout: carets are empty by default")
    {
        const TextLayoutResult result = Layout("田中", Box(200.0f, 30.0f, 20.0f));
        CHECK(result.carets.stops.empty());
        CHECK(result.carets.lines.empty());
    }
}
