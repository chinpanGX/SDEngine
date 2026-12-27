#include "pch.h"
#include "Asset/Font/GlyphRunCollector.h"

#include <format>
#include <new>

#include "Core/Log.h"
#include "Core/TerminateHandler.h"

namespace SDEngine::Asset
{
    namespace
    {
        void AppendGlyphs(std::vector<CollectedGlyph>& glyphs, float baseline_x, const DWRITE_GLYPH_RUN& run,
                          const DWRITE_GLYPH_RUN_DESCRIPTION& description)
        {
            float x = baseline_x;
            // clusterMap は、文字ごとの最初の字の番号。同じ値が続く文字は 1 つの組なので、組の先頭の文字を覚える。
            uint32_t text = 0;
            uint32_t cluster_begin = 0;
            for (uint32_t index = 0; index < run.glyphCount; ++index)
            {
                while (text + 1 < description.stringLength && description.clusterMap[text + 1] <= index)
                {
                    ++text;
                    if (description.clusterMap[text] != description.clusterMap[cluster_begin])
                    {
                        cluster_begin = text;
                    }
                }
                const DWRITE_GLYPH_OFFSET offset =
                    run.glyphOffsets != nullptr ? run.glyphOffsets[index] : DWRITE_GLYPH_OFFSET{};
                glyphs.push_back({.text_position = description.textPosition + cluster_begin,
                                  .glyph_index = run.glyphIndices[index],
                                  .x = x + offset.advanceOffset,
                                  .y = offset.ascenderOffset});
                x += run.glyphAdvances[index];
            }
        }
    }

    HRESULT GlyphRunCollector::IsPixelSnappingDisabled(void*, BOOL* is_disabled)
    {
        // 字の位置を画素に丸めさせない。
        *is_disabled = TRUE;
        return S_OK;
    }

    HRESULT GlyphRunCollector::GetCurrentTransform(void*, DWRITE_MATRIX* transform)
    {
        *transform = {.m11 = 1.0f, .m12 = 0.0f, .m21 = 0.0f, .m22 = 1.0f, .dx = 0.0f, .dy = 0.0f};
        return S_OK;
    }

    HRESULT GlyphRunCollector::GetPixelsPerDip(void*, FLOAT* pixels_per_dip)
    {
        *pixels_per_dip = 1.0f;
        return S_OK;
    }

    HRESULT GlyphRunCollector::DrawGlyphRun(void*, FLOAT baseline_x, FLOAT, DWRITE_MEASURING_MODE,
                                            const DWRITE_GLYPH_RUN* run,
                                            const DWRITE_GLYPH_RUN_DESCRIPTION* description, IUnknown*)
    {
        try
        {
            AppendGlyphs(this->glyphs, baseline_x, *run, *description);
            return S_OK;
        }
        catch (const std::bad_alloc&)
        {
            throw;
        }
        catch (...)
        {
            LogError("Asset", std::format("字の並びを集められない: {}", DescribeException(std::current_exception())));
            return E_FAIL;
        }
    }

    HRESULT GlyphRunCollector::DrawUnderline(void*, FLOAT, FLOAT, const DWRITE_UNDERLINE*, IUnknown*)
    {
        return S_OK;
    }

    HRESULT GlyphRunCollector::DrawStrikethrough(void*, FLOAT, FLOAT, const DWRITE_STRIKETHROUGH*, IUnknown*)
    {
        return S_OK;
    }

    HRESULT GlyphRunCollector::DrawInlineObject(void*, FLOAT, FLOAT, IDWriteInlineObject*, BOOL, BOOL, IUnknown*)
    {
        return S_OK;
    }
}
