#include "pch.h"

#include "Core/TextBoundary.h"

#include <icu.h>

#pragma comment(lib, "icu.lib")

namespace SDEngine
{
    namespace
    {
        struct TextCloser
        {
            void operator()(UText* text) const noexcept
            {
                utext_close(text);
            }
        };

        struct BreakIteratorCloser
        {
            void operator()(UBreakIterator* iterator) const noexcept
            {
                ubrk_close(iterator);
            }
        };

        [[nodiscard]] bool CollectBoundaries(UBreakIteratorType type, std::string_view text,
                                             std::vector<uint32_t>& boundaries)
        {
            boundaries.clear();
            // 言語の設定が無いだけで警告（負の値）が返るので、0 との比較ではなく U_FAILURE で調べる。
            UErrorCode status = U_ZERO_ERROR;
            // UTF-8 のまま渡すと、ICU の返す位置がそのままバイトの位置になる。
            const std::unique_ptr<UText, TextCloser> source(
                utext_openUTF8(nullptr, text.data(), static_cast<int64_t>(text.size()), &status));
            // 日本語の語は、ICU の辞書で切る。字の区切りは、言語で変わらない。
            const std::unique_ptr<UBreakIterator, BreakIteratorCloser> iterator(
                ubrk_open(type, "ja", nullptr, 0, &status));
            if (U_FAILURE(status))
            {
                return false;
            }
            ubrk_setUText(iterator.get(), source.get(), &status);
            if (U_FAILURE(status))
            {
                return false;
            }
            for (int32_t position = ubrk_first(iterator.get()); position != UBRK_DONE;
                 position = ubrk_next(iterator.get()))
            {
                boundaries.push_back(static_cast<uint32_t>(position));
            }
            return true;
        }
    }

    uint32_t FindNextCharacter(std::string_view text, uint32_t offset)
    {
        std::vector<uint32_t> boundaries;
        FindCharacterBoundaries(text, boundaries);
        const auto next = std::ranges::upper_bound(boundaries, offset);
        return next == boundaries.end() ? boundaries.back() : *next;
    }

    uint32_t FindPreviousCharacter(std::string_view text, uint32_t offset)
    {
        std::vector<uint32_t> boundaries;
        FindCharacterBoundaries(text, boundaries);
        const auto current = std::ranges::lower_bound(boundaries, std::min(offset, boundaries.back()));
        return current == boundaries.begin() ? 0 : *std::prev(current);
    }

    void FindCharacterBoundaries(std::string_view text, std::vector<uint32_t>& boundaries)
    {
        if (CollectBoundaries(UBRK_CHARACTER, text, boundaries))
        {
            return;
        }
        // ICU が使えなくても編集は続けられるように、Unicode の 1 文字を 1 字とみなす。
        boundaries.assign(1, 0);
        while (boundaries.back() < text.size())
        {
            boundaries.push_back(FindCodePointEnd(text, boundaries.back()));
        }
    }

    TextRange FindWord(std::string_view text, uint32_t offset)
    {
        std::vector<uint32_t> boundaries;
        if (!CollectBoundaries(UBRK_WORD, text, boundaries))
        {
            return {0, static_cast<uint32_t>(text.size())};
        }
        if (boundaries.size() < 2)
        {
            return {};
        }
        auto end = std::ranges::upper_bound(boundaries, offset);
        if (end == boundaries.end())
        {
            --end;
        }
        return {*std::prev(end), *end};
    }

    uint32_t FindCodePointEnd(std::string_view text, uint32_t offset) noexcept
    {
        // 不正な並びでも必ず 1 バイトは進む。UTF-8 の 1 文字は 4 バイトまで。
        const uint32_t limit = static_cast<uint32_t>(std::min<uint64_t>(text.size(), uint64_t{offset} + 4));
        uint32_t end = offset + 1;
        while (end < limit && (static_cast<uint8_t>(text[end]) & 0xC0) == 0x80)
        {
            ++end;
        }
        return end;
    }
}
