#pragma once

// Asset の中だけで使う。

#include <cstdint>
#include <vector>

#include <dwrite_3.h>
#include <wrl/implements.h>

namespace SDEngine::Asset
{
    // DirectWrite が出した 1 つの字。
    struct CollectedGlyph
    {
        // 字の元になった文字の組の、先頭の位置（UTF-16 の添字）。
        uint32_t text_position = 0;
        uint32_t glyph_index = 0;
        // 行の左端からの位置。右が正。
        float x = 0.0f;
        // ベースラインからの位置。上が正。
        float y = 0.0f;
    };

    // IDWriteTextLayout::Draw に渡して、描く代わりに字の番号と位置を集める。
    // 右から左へ書く字の並びには対応しない（左から右へ並べた位置になる）。
    class GlyphRunCollector final : public Microsoft::WRL::RuntimeClass<
                                        Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                                        Microsoft::WRL::ChainInterfaces<IDWriteTextRenderer, IDWritePixelSnapping>>
    {
      public:
        [[nodiscard]] const std::vector<CollectedGlyph>& GetGlyphs() const noexcept
        {
            return this->glyphs;
        }

        IFACEMETHODIMP IsPixelSnappingDisabled(void* context, BOOL* is_disabled) override;
        IFACEMETHODIMP GetCurrentTransform(void* context, DWRITE_MATRIX* transform) override;
        IFACEMETHODIMP GetPixelsPerDip(void* context, FLOAT* pixels_per_dip) override;
        IFACEMETHODIMP DrawGlyphRun(void* context, FLOAT baseline_x, FLOAT baseline_y,
                                    DWRITE_MEASURING_MODE measuring_mode, const DWRITE_GLYPH_RUN* run,
                                    const DWRITE_GLYPH_RUN_DESCRIPTION* description, IUnknown* effect) override;
        IFACEMETHODIMP DrawUnderline(void* context, FLOAT baseline_x, FLOAT baseline_y,
                                     const DWRITE_UNDERLINE* underline, IUnknown* effect) override;
        IFACEMETHODIMP DrawStrikethrough(void* context, FLOAT baseline_x, FLOAT baseline_y,
                                         const DWRITE_STRIKETHROUGH* strikethrough, IUnknown* effect) override;
        IFACEMETHODIMP DrawInlineObject(void* context, FLOAT x, FLOAT y, IDWriteInlineObject* object, BOOL is_sideways,
                                        BOOL is_right_to_left, IUnknown* effect) override;

      private:
        std::vector<CollectedGlyph> glyphs;
    };
}
