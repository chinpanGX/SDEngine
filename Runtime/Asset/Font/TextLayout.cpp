#include "pch.h"
#include "Asset/Font/TextLayout.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <format>
#include <span>
#include <string>
#include <utility>

#include "Asset/Font/DirectWriteInternal.h"
#include "Asset/Font/GlyphRunCollector.h"
#include "Core/Log.h"
#include "Core/StringConversion.h"
#include "Core/TextBoundary.h"

namespace SDEngine::Asset
{
    namespace
    {
        using Microsoft::WRL::ComPtr;

        constexpr std::string_view LOG_CATEGORY = "Asset";
        // PC の言語で、改行と字の形が変わらないようにする。
        constexpr const wchar_t* LOCALE_NAME = L"ja-jp";
        constexpr char32_t ELLIPSIS = U'\u2026';
        // 枠に収まるかを調べるときに許す誤差。
        constexpr float FIT_TOLERANCE = 0.01f;
        // TextLayoutResult::fonts の添字。
        constexpr uint32_t MAIN_FONT = 0;
        constexpr uint32_t FALLBACK_FONT = 1;

        struct CodePointRange
        {
            char32_t first;
            char32_t last;
        };

        // 制御文字、幅の無い空白、書く向きの指定、異体字の指定。
        constexpr std::array<CodePointRange, 8> INVISIBLE_RANGES = {{{0x0000, 0x001F},
                                                                     {0x007F, 0x009F},
                                                                     {0x200B, 0x200F},
                                                                     {0x2028, 0x202E},
                                                                     {0x2060, 0x206F},
                                                                     {0xFE00, 0xFE0F},
                                                                     {0xFEFF, 0xFEFF},
                                                                     {0xE0100, 0xE01EF}}};

        bool IsInvisible(char32_t code_point)
        {
            return std::ranges::any_of(INVISIBLE_RANGES, [code_point](const CodePointRange& range) {
                return range.first <= code_point && code_point <= range.last;
            });
        }

        // UTF-16 の 1 単位ごとの、使うフォントと、見えるかどうか。
        struct TextUnit
        {
            uint32_t font_index = MAIN_FONT;
            bool is_visible = true;
        };

        // DirectWrite の、分けられない字の組。
        struct Cluster
        {
            float width = 0.0f;
            bool is_whitespace = false;
            bool is_newline = false;
            // UTF-16 の単位の数。
            uint32_t length = 0;
        };

        // [begin, end) は clusters の添字。
        struct Line
        {
            uint32_t begin = 0;
            uint32_t end = 0;
        };

        struct Measurement
        {
            std::vector<Cluster> clusters;
            // UTF-16 の 1 単位ごとの、clusters の添字。
            std::vector<uint32_t> cluster_of_unit;
            std::vector<Line> lines;
        };

        // はみ出しを切り、揃えたあとの行。
        struct PlacedLine
        {
            // 出す字の終わり（clusters の添字）。
            uint32_t end = 0;
            Float2 position;
        };

        struct Placement
        {
            // 枠に残した行だけ。
            std::vector<PlacedLine> lines;
            std::vector<PositionedGlyph> ellipsis_glyphs;
        };

        struct Ellipsis
        {
            uint32_t font_index = MAIN_FONT;
            uint32_t glyph_index = 0;
            float width = 0.0f;
        };

        float ClampToZero(float value)
        {
            return std::isfinite(value) ? std::max(value, 0.0f) : 0.0f;
        }

        // どちらのフォントにも無い字は、fallback_font に割り当てて、番号 0 の四角を出させる。
        std::vector<TextUnit> ChooseFonts(std::wstring_view text, const TextLayoutDesc& desc,
                                          std::unordered_set<uint64_t>& warned_glyphs)
        {
            // Unicode の文字は 21 ビットに収まるので、上にフォントの番号を詰めて 1 つの値にする。
            constexpr uint32_t CODE_POINT_BITS = 21;
            std::vector<TextUnit> units;
            units.reserve(text.size());
            uint32_t font_index = MAIN_FONT;
            for (size_t begin = 0; begin < text.size();)
            {
                char32_t code_point = text[begin];
                size_t length = 1;
                if (begin + 1 < text.size() && IS_SURROGATE_PAIR(text[begin], text[begin + 1]))
                {
                    code_point = 0x10000 + ((code_point - HIGH_SURROGATE_START) << 10) +
                                 (static_cast<char32_t>(text[begin + 1]) - LOW_SURROGATE_START);
                    length = 2;
                }
                const bool is_visible = !IsInvisible(code_point);
                if (is_visible)
                {
                    font_index = desc.font->GetGlyphIndex(code_point) != 0 ? MAIN_FONT : FALLBACK_FONT;
                    if (font_index == FALLBACK_FONT && desc.fallback_font->GetGlyphIndex(code_point) == 0 &&
                        warned_glyphs.insert((desc.font->GetId() << CODE_POINT_BITS) | code_point).second)
                    {
                        LogWarning(LOG_CATEGORY, std::format("フォントに無い字を四角で描く: U+{:04X}",
                                                             static_cast<uint32_t>(code_point)));
                    }
                }
                units.insert(units.end(), length, {.font_index = font_index, .is_visible = is_visible});
                begin += length;
            }
            return units;
        }

        // 太さと傾きは、フォントの値をそのまま渡す。違う値を渡すと、DirectWrite が疑似の太字と斜体を作る。
        HRESULT SetFont(IDWriteTextLayout2& layout, const FontFaceNative& font, DWRITE_TEXT_RANGE range)
        {
            HRESULT result = layout.SetFontCollection(font.collection.Get(), range);
            if (SUCCEEDED(result))
            {
                result = layout.SetFontFamilyName(font.family_name.c_str(), range);
            }
            if (SUCCEEDED(result))
            {
                result = layout.SetFontWeight(font.weight, range);
            }
            if (SUCCEEDED(result))
            {
                result = layout.SetFontStretch(font.stretch, range);
            }
            if (SUCCEEDED(result))
            {
                result = layout.SetFontStyle(font.style, range);
            }
            return result;
        }

        // 中身の無い控えのフォントを渡す。DirectWrite の既定では、無い字を PC のフォントから探すため。
        HRESULT DisableSystemFontFallback(IDWriteFactory5& factory, IDWriteTextLayout2& layout)
        {
            ComPtr<IDWriteFontFallbackBuilder> builder;
            if (const HRESULT result = factory.CreateFontFallbackBuilder(&builder); FAILED(result))
            {
                return result;
            }
            ComPtr<IDWriteFontFallback> fallback;
            if (const HRESULT result = builder->CreateFontFallback(&fallback); FAILED(result))
            {
                return result;
            }
            return layout.SetFontFallback(fallback.Get());
        }

        Result<ComPtr<IDWriteTextLayout2>> CreateLayout(std::wstring_view text, std::span<const TextUnit> units,
                                                        const TextLayoutDesc& desc)
        {
            const auto factory = GetDirectWriteFactory();
            if (!factory)
            {
                return std::unexpected(factory.error());
            }
            const FontFaceNative& font = desc.font->GetNative();
            ComPtr<IDWriteTextFormat> format;
            if (const HRESULT result =
                    (*factory)->CreateTextFormat(font.family_name.c_str(), font.collection.Get(), font.weight,
                                                 font.style, font.stretch, desc.font_size, LOCALE_NAME, &format);
                FAILED(result))
            {
                return std::unexpected(result);
            }
            ComPtr<IDWriteTextLayout> base_layout;
            if (const HRESULT result = (*factory)->CreateTextLayout(text.data(), static_cast<UINT32>(text.size()),
                                                                    format.Get(), desc.width, FLT_MAX, &base_layout);
                FAILED(result))
            {
                return std::unexpected(result);
            }
            ComPtr<IDWriteTextLayout2> layout;
            if (const HRESULT result = base_layout.As(&layout); FAILED(result))
            {
                return std::unexpected(result);
            }
            if (const HRESULT result = DisableSystemFontFallback(**factory, *layout.Get()); FAILED(result))
            {
                return std::unexpected(result);
            }
            for (size_t begin = 0; begin < units.size();)
            {
                size_t end = begin + 1;
                while (end < units.size() && units[end].font_index == units[begin].font_index)
                {
                    ++end;
                }
                if (units[begin].font_index == FALLBACK_FONT)
                {
                    const DWRITE_TEXT_RANGE range = {.startPosition = static_cast<UINT32>(begin),
                                                     .length = static_cast<UINT32>(end - begin)};
                    if (const HRESULT result = SetFont(*layout.Get(), desc.fallback_font->GetNative(), range);
                        FAILED(result))
                    {
                        return std::unexpected(result);
                    }
                }
                begin = end;
            }
            return layout;
        }

        Result<Measurement> Measure(IDWriteTextLayout2& layout, DWRITE_WORD_WRAPPING wrapping)
        {
            if (const HRESULT result = layout.SetWordWrapping(wrapping); FAILED(result))
            {
                return std::unexpected(result);
            }
            // 1 回目は数だけを聞く。入れ物が足りない失敗が返るので、結果は見ない。
            UINT32 cluster_count = 0;
            (void)layout.GetClusterMetrics(nullptr, 0, &cluster_count);
            std::vector<DWRITE_CLUSTER_METRICS> clusters(cluster_count);
            if (const HRESULT result = layout.GetClusterMetrics(clusters.data(), cluster_count, &cluster_count);
                FAILED(result))
            {
                return std::unexpected(result);
            }
            UINT32 line_count = 0;
            (void)layout.GetLineMetrics(nullptr, 0, &line_count);
            std::vector<DWRITE_LINE_METRICS> lines(line_count);
            if (const HRESULT result = layout.GetLineMetrics(lines.data(), line_count, &line_count); FAILED(result))
            {
                return std::unexpected(result);
            }

            Measurement measurement;
            measurement.clusters.reserve(cluster_count);
            for (const DWRITE_CLUSTER_METRICS& cluster : clusters)
            {
                measurement.cluster_of_unit.insert(measurement.cluster_of_unit.end(), cluster.length,
                                                   static_cast<uint32_t>(measurement.clusters.size()));
                measurement.clusters.push_back({.width = cluster.width,
                                                .is_whitespace = cluster.isWhitespace || cluster.isNewline,
                                                .is_newline = cluster.isNewline != 0,
                                                .length = cluster.length});
            }
            uint32_t begin = 0;
            for (const DWRITE_LINE_METRICS& line : lines)
            {
                uint32_t end = begin;
                for (uint32_t length = 0; length < line.length && end < cluster_count; ++end)
                {
                    length += clusters[end].length;
                }
                measurement.lines.push_back({.begin = begin, .end = end});
                begin = end;
            }
            return measurement;
        }

        // 終わりの空白と改行を除いた、行の終わり。
        uint32_t TrimEnd(std::span<const Cluster> clusters, uint32_t begin, uint32_t end)
        {
            while (end > begin && clusters[end - 1].is_whitespace)
            {
                --end;
            }
            return end;
        }

        float SumWidth(std::span<const Cluster> clusters, uint32_t begin, uint32_t end)
        {
            float width = 0.0f;
            for (const Cluster& cluster : clusters.subspan(begin, end - begin))
            {
                width += cluster.width;
            }
            return width;
        }

        // 行の頭から足した幅が limit を超えない、一番後ろの終わり。
        uint32_t FindCut(std::span<const Cluster> clusters, uint32_t begin, uint32_t end, float limit)
        {
            float width = 0.0f;
            for (uint32_t index = begin; index < end; ++index)
            {
                width += clusters[index].width;
                if (width > limit)
                {
                    return index;
                }
            }
            return end;
        }

        // 行の縦の寸法。いつも font から求める。代わりのフォントの字が混じっても、行の間を変えないため。
        struct LineSpacing
        {
            explicit LineSpacing(const TextLayoutDesc& desc)
            {
                const FontMetrics& metrics = desc.font->GetMetrics();
                this->ascent = metrics.ascent * desc.font_size;
                this->height = (metrics.ascent + metrics.descent + metrics.line_gap) * desc.font_size;
                this->advance = this->height * desc.line_spacing;
            }

            // line_count は 1 以上。
            [[nodiscard]] float GetTextHeight(uint32_t line_count) const
            {
                return this->height + static_cast<float>(line_count - 1) * this->advance;
            }

            float ascent = 0.0f;
            float height = 0.0f;
            float advance = 0.0f;
        };

        uint32_t CountFittingLines(const LineSpacing& spacing, uint32_t line_count, float height)
        {
            uint32_t count = 0;
            while (count < line_count && spacing.GetTextHeight(count + 1) <= height + FIT_TOLERANCE)
            {
                ++count;
            }
            return count;
        }

        Ellipsis MakeEllipsis(const TextLayoutDesc& desc)
        {
            Ellipsis ellipsis;
            ellipsis.glyph_index = desc.font->GetGlyphIndex(ELLIPSIS);
            if (ellipsis.glyph_index == 0)
            {
                ellipsis.font_index = FALLBACK_FONT;
                ellipsis.glyph_index = desc.fallback_font->GetGlyphIndex(ELLIPSIS);
            }
            const FontFace& font = ellipsis.font_index == MAIN_FONT ? *desc.font : *desc.fallback_font;
            IDWriteFontFace& face = *font.GetNative().face.Get();
            DWRITE_FONT_METRICS font_metrics = {};
            face.GetMetrics(&font_metrics);
            const UINT16 glyph_index = static_cast<UINT16>(ellipsis.glyph_index);
            DWRITE_GLYPH_METRICS glyph_metrics = {};
            // 番号は同じフォントから取ったので、失敗しない。
            (void)face.GetDesignGlyphMetrics(&glyph_index, 1, &glyph_metrics);
            ellipsis.width = static_cast<float>(glyph_metrics.advanceWidth) * desc.font_size /
                             static_cast<float>(font_metrics.designUnitsPerEm);
            return ellipsis;
        }

        // 全部の字に、形を囲む四角を入れる。並べ直すときだけ呼ぶので、描くたびには計算しない。
        void FillInkBoxes(TextLayoutResult& result)
        {
            for (PositionedGlyph& glyph : result.glyphs)
            {
                glyph.ink_min = glyph.position;
                glyph.ink_max = glyph.position;
                if (glyph.font_index >= result.fonts.size())
                {
                    continue;
                }
                IDWriteFontFace& face = *result.fonts[glyph.font_index]->GetNative().face.Get();
                DWRITE_FONT_METRICS font_metrics = {};
                face.GetMetrics(&font_metrics);
                const UINT16 glyph_index = static_cast<UINT16>(glyph.glyph_index);
                DWRITE_GLYPH_METRICS metrics = {};
                if (FAILED(face.GetDesignGlyphMetrics(&glyph_index, 1, &metrics)) || font_metrics.designUnitsPerEm == 0)
                {
                    continue;
                }
                // 値はフォントの設計の単位。ベアリングは、送りの四角から形までのすき間。
                const float left = static_cast<float>(metrics.leftSideBearing);
                const float right =
                    static_cast<float>(metrics.advanceWidth) - static_cast<float>(metrics.rightSideBearing);
                const float top =
                    static_cast<float>(metrics.verticalOriginY) - static_cast<float>(metrics.topSideBearing);
                const float bottom = static_cast<float>(metrics.verticalOriginY) -
                                     static_cast<float>(metrics.advanceHeight) +
                                     static_cast<float>(metrics.bottomSideBearing);
                // 形の無い字（空白）は、大きさ 0 のまま残す。
                if (!(right > left) || !(top > bottom))
                {
                    continue;
                }
                const float scale = result.font_size / static_cast<float>(font_metrics.designUnitsPerEm);
                glyph.ink_min = {glyph.position.x + left * scale, glyph.position.y + bottom * scale};
                glyph.ink_max = {glyph.position.x + right * scale, glyph.position.y + top * scale};
            }
        }

        // 揃えのずれ。枠より長いときは負になる。
        float AlignOffset(uint32_t alignment, float box, float content)
        {
            constexpr std::array<float, 3> RATIOS = {0.0f, 0.5f, 1.0f};
            return (box - content) * RATIOS[alignment];
        }

        Placement PlaceLines(const Measurement& measurement, const TextLayoutDesc& desc)
        {
            const std::span<const Cluster> clusters = measurement.clusters;
            const uint32_t line_count = static_cast<uint32_t>(measurement.lines.size());
            const LineSpacing spacing(desc);
            const bool is_clipped = desc.overflow != TextOverflow::Overflow;
            const uint32_t kept_count = is_clipped ? CountFittingLines(spacing, line_count, desc.height) : line_count;
            Placement placement;
            if (kept_count == 0)
            {
                return placement;
            }
            const bool can_add_ellipsis = desc.overflow == TextOverflow::Ellipsis;
            const Ellipsis ellipsis = can_add_ellipsis ? MakeEllipsis(desc) : Ellipsis{};
            const float limit = desc.width + FIT_TOLERANCE;
            const float top = desc.height - AlignOffset(std::to_underlying(desc.vertical), desc.height,
                                                        spacing.GetTextHeight(kept_count));
            for (uint32_t index = 0; index < kept_count; ++index)
            {
                const Line& line = measurement.lines[index];
                const uint32_t visible_end = TrimEnd(clusters, line.begin, line.end);
                const bool is_too_wide = SumWidth(clusters, line.begin, visible_end) > limit;
                const bool drops_next_lines = index + 1 == kept_count && kept_count < line_count;
                const bool needs_ellipsis = can_add_ellipsis && (is_too_wide || drops_next_lines);
                const bool shows_ellipsis = needs_ellipsis && ellipsis.width <= limit;

                uint32_t end = line.end;
                if (shows_ellipsis)
                {
                    end = TrimEnd(clusters, line.begin,
                                  FindCut(clusters, line.begin, visible_end, limit - ellipsis.width));
                }
                else if (needs_ellipsis)
                {
                    end = line.begin;
                }
                else if (is_clipped)
                {
                    end = FindCut(clusters, line.begin, line.end, limit);
                }

                const float text_width = SumWidth(clusters, line.begin, TrimEnd(clusters, line.begin, end));
                const float line_width = text_width + (shows_ellipsis ? ellipsis.width : 0.0f);
                const Float2 position = {.x = AlignOffset(std::to_underlying(desc.horizontal), desc.width, line_width),
                                         .y = top - (spacing.ascent + static_cast<float>(index) * spacing.advance)};
                placement.lines.push_back({.end = end, .position = position});
                if (shows_ellipsis)
                {
                    placement.ellipsis_glyphs.push_back({.font_index = ellipsis.font_index,
                                                         .glyph_index = ellipsis.glyph_index,
                                                         .position = {.x = position.x + text_width, .y = position.y}});
                }
            }
            return placement;
        }

        // UTF-16 の単位ごとの、UTF-8 のバイトの位置。最後に、文字列の終わりを入れる。
        std::vector<uint32_t> MapUnitsToBytes(std::string_view text)
        {
            std::vector<uint32_t> offsets;
            offsets.reserve(text.size() + 1);
            for (size_t index = 0; index < text.size();)
            {
                const auto lead = static_cast<unsigned char>(text[index]);
                const size_t length = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
                // 4 バイトの字だけが、UTF-16 で 2 単位になる。
                offsets.insert(offsets.end(), length == 4 ? 2 : 1, static_cast<uint32_t>(index));
                index += length;
            }
            offsets.push_back(static_cast<uint32_t>(text.size()));
            return offsets;
        }

        TextCaretMap BuildCarets(std::string_view text, const Measurement& measurement, const Placement& placement,
                                 const TextLayoutDesc& desc)
        {
            TextCaretMap map;
            const std::vector<uint32_t> bytes = MapUnitsToBytes(text);
            // 壊れた UTF-8 では単位の数が合わないので、終わりで止める。
            const auto byte_at = [&bytes](uint32_t unit) { return bytes[std::min<size_t>(unit, bytes.size() - 1)]; };
            std::vector<uint32_t> boundaries;
            FindCharacterBoundaries(text, boundaries);
            const LineSpacing spacing(desc);
            size_t boundary = 0;
            uint32_t unit = 0;
            for (size_t index = 0; index < placement.lines.size(); ++index)
            {
                const Line& line = measurement.lines[index];
                const Float2& origin = placement.lines[index].position;
                const float top = origin.y + spacing.ascent;
                TextCaretLine caret_line = {
                    .first = static_cast<uint32_t>(map.stops.size()), .top = top, .bottom = top - spacing.height};
                float x = origin.x;
                map.stops.push_back({.offset = byte_at(unit), .x = x});
                for (uint32_t cluster_index = line.begin; cluster_index < line.end; ++cluster_index)
                {
                    const Cluster& cluster = measurement.clusters[cluster_index];
                    unit += cluster.length;
                    // 改行のあとの位置は、次の行の頭になる。
                    if (cluster.is_newline)
                    {
                        continue;
                    }
                    const uint32_t end = byte_at(unit);
                    while (boundary < boundaries.size() && boundaries[boundary] <= map.stops.back().offset)
                    {
                        ++boundary;
                    }
                    size_t last = boundary;
                    while (last < boundaries.size() && boundaries[last] <= end)
                    {
                        ++last;
                    }
                    // 1 つの組に字が 2 つ以上あれば、幅を等分する。DirectWrite は、組の中の字の幅を返さないため。
                    const auto count = static_cast<float>(last - boundary);
                    for (size_t stop = boundary; stop < last; ++stop)
                    {
                        map.stops.push_back({.offset = boundaries[stop],
                                             .x = x + cluster.width * static_cast<float>(stop - boundary + 1) / count});
                    }
                    boundary = last;
                    x += cluster.width;
                }
                caret_line.last = static_cast<uint32_t>(map.stops.size() - 1);
                map.lines.push_back(caret_line);
            }
            return map;
        }
    }

    Result<TextLayoutResult> TextLayouter::Layout(std::string_view text, const TextLayoutDesc& source)
    {
        if (source.font == nullptr || source.fallback_font == nullptr)
        {
            return std::unexpected(E_INVALIDARG);
        }
        TextLayoutResult result;
        result.fonts = {source.font, source.fallback_font};
        TextLayoutDesc desc = source;
        desc.font_size = std::min(ClampToZero(source.font_size), MAX_FONT_SIZE);
        desc.width = ClampToZero(source.width);
        desc.height = ClampToZero(source.height);
        desc.line_spacing = ClampToZero(source.line_spacing);
        if (desc.font_size == 0.0f)
        {
            return result;
        }
        result.font_size = desc.font_size;

        const std::wstring wide_text = ToWide(text);
        const std::vector<TextUnit> units = ChooseFonts(wide_text, desc, this->warned_glyphs);
        const auto layout = CreateLayout(wide_text, units, desc);
        if (!layout)
        {
            return std::unexpected(layout.error());
        }
        auto measurement = Measure(*layout->Get(), DWRITE_WORD_WRAPPING_NO_WRAP);
        if (!measurement)
        {
            return std::unexpected(measurement.error());
        }
        for (const Line& line : measurement->lines)
        {
            const uint32_t end = TrimEnd(measurement->clusters, line.begin, line.end);
            result.preferred_size.x =
                std::max(result.preferred_size.x, SumWidth(measurement->clusters, line.begin, end));
        }
        if (desc.wrap)
        {
            measurement = Measure(*layout->Get(), DWRITE_WORD_WRAPPING_WRAP);
            if (!measurement)
            {
                return std::unexpected(measurement.error());
            }
        }
        result.line_count = static_cast<uint32_t>(measurement->lines.size());
        result.preferred_size.y = LineSpacing(desc).GetTextHeight(result.line_count);
        const Placement placement = PlaceLines(*measurement, desc);
        if (desc.with_carets)
        {
            result.carets = BuildCarets(text, *measurement, placement, desc);
        }

        const auto collector = Microsoft::WRL::Make<GlyphRunCollector>();
        if (const HRESULT draw_result = (*layout)->Draw(nullptr, collector.Get(), 0.0f, 0.0f); FAILED(draw_result))
        {
            return std::unexpected(draw_result);
        }
        for (const CollectedGlyph& glyph : collector->GetGlyphs())
        {
            const TextUnit& unit = units[glyph.text_position];
            const uint32_t cluster = measurement->cluster_of_unit[glyph.text_position];
            const auto line = std::ranges::upper_bound(measurement->lines, cluster, {}, &Line::end);
            const size_t line_index = static_cast<size_t>(line - measurement->lines.begin());
            if (!unit.is_visible || line_index >= placement.lines.size() || cluster >= placement.lines[line_index].end)
            {
                continue;
            }
            const Float2& origin = placement.lines[line_index].position;
            result.glyphs.push_back({.font_index = unit.font_index,
                                     .glyph_index = glyph.glyph_index,
                                     .position = {.x = origin.x + glyph.x, .y = origin.y + glyph.y}});
        }
        result.glyphs.insert(result.glyphs.end(), placement.ellipsis_glyphs.begin(), placement.ellipsis_glyphs.end());
        FillInkBoxes(result);
        return result;
    }
}
