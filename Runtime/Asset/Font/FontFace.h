#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "Core/Result.h"

namespace SDEngine::Asset
{
    // 高さは em を 1 とした値。descent は、下向きを正とする。
    struct FontMetrics
    {
        float ascent = 0.0f;
        float descent = 0.0f;
        float line_gap = 0.0f;
    };

    // DirectWrite のオブジェクト。型を公開ヘッダに出さないため、中身は DirectWriteInternal.h に置く。
    struct FontFaceNative;

    // 1 つのフォントのファイル。中身のバイト列をメモリに持ち、ファイルは開いたままにしない
    // （使用中のフォントを、エディタや外のツールが上書きできるようにするため）。
    class FontFace
    {
      public:
        // 読めないもの、フォントでないもの、途中で切れたもの、.ttc の中身は HRESULT を返す。
        [[nodiscard]] static Result<std::shared_ptr<const FontFace>> Create(std::vector<uint8_t> bytes);

        ~FontFace();
        FontFace(const FontFace&) = delete;
        FontFace& operator=(const FontFace&) = delete;

        // プロセスの中で重ならない番号。読み直したフォントは、別の番号になる。
        [[nodiscard]] uint64_t GetId() const noexcept
        {
            return this->id;
        }

        [[nodiscard]] const FontMetrics& GetMetrics() const noexcept
        {
            return this->metrics;
        }

        // 字の番号。無い字は 0。
        [[nodiscard]] uint32_t GetGlyphIndex(char32_t code_point) const;

        // Create に渡した中身。FontLibrary が、読み直した中身と比べる。
        [[nodiscard]] std::span<const uint8_t> GetBytes() const noexcept
        {
            return this->bytes;
        }

        // Asset の中だけで使う。
        [[nodiscard]] const FontFaceNative& GetNative() const noexcept
        {
            return *this->native;
        }

      private:
        FontFace();

        std::vector<uint8_t> bytes;
        std::unique_ptr<FontFaceNative> native;
        FontMetrics metrics;
        uint64_t id = 0;
    };
}
