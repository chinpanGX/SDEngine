#include "pch.h"
#include "Asset/Font/FontFace.h"

#include <algorithm>
#include <array>
#include <atomic>

#include "Asset/Font/DirectWriteInternal.h"

namespace SDEngine::Asset
{
    namespace
    {
        using Microsoft::WRL::ComPtr;

        // sfnt の見出し（版 4、表の数 2、探索用の値 6）と、表の一覧の 1 行（名前、検査値、位置、長さ）の大きさ。
        constexpr uint64_t SFNT_HEADER_SIZE = 12;
        constexpr uint64_t SFNT_TABLE_RECORD_SIZE = 16;
        constexpr uint64_t SFNT_TABLE_COUNT_OFFSET = 4;
        constexpr uint64_t SFNT_RECORD_OFFSET_OFFSET = 8;
        constexpr uint64_t SFNT_RECORD_LENGTH_OFFSET = 12;
        constexpr std::array<uint8_t, 4> COLLECTION_TAG = {'t', 't', 'c', 'f'};

        uint64_t ReadBigEndian16(std::span<const uint8_t> bytes, uint64_t offset)
        {
            return (static_cast<uint64_t>(bytes[offset]) << 8) | bytes[offset + 1];
        }

        uint64_t ReadBigEndian32(std::span<const uint8_t> bytes, uint64_t offset)
        {
            return (ReadBigEndian16(bytes, offset) << 16) | ReadBigEndian16(bytes, offset + 2);
        }

        // 表の一覧が、ファイルの大きさに収まっているか。DirectWrite は後ろの欠けを見つけない
        // （途中で切れたファイルでも、Analyze が対応と答え、IDWriteFontFace まで作れてしまう）ので、自分で調べる。
        // 何本も入ったファイル（.ttc の中身）も、ここで断る。拡張子ではなく中身で見る。
        bool IsCompleteSingleFont(std::span<const uint8_t> bytes)
        {
            const uint64_t size = bytes.size();
            if (size < SFNT_HEADER_SIZE)
            {
                return false;
            }
            if (std::ranges::equal(bytes.first(COLLECTION_TAG.size()), COLLECTION_TAG))
            {
                return false;
            }
            const uint64_t table_count = ReadBigEndian16(bytes, SFNT_TABLE_COUNT_OFFSET);
            if (SFNT_HEADER_SIZE + SFNT_TABLE_RECORD_SIZE * table_count > size)
            {
                return false;
            }
            for (uint64_t index = 0; index < table_count; ++index)
            {
                const uint64_t record = SFNT_HEADER_SIZE + SFNT_TABLE_RECORD_SIZE * index;
                // 32 ビットの値どうしの足し算。64 ビットで行い、あふれさせない。
                const uint64_t end = ReadBigEndian32(bytes, record + SFNT_RECORD_OFFSET_OFFSET) +
                                     ReadBigEndian32(bytes, record + SFNT_RECORD_LENGTH_OFFSET);
                if (end > size)
                {
                    return false;
                }
            }
            return true;
        }

        // このファイルだけのフォントの集まりを作る。PC に入っているフォントを混ぜないため。
        HRESULT CreateCollection(IDWriteFactory5& factory, IDWriteFontFile& file,
                                 ComPtr<IDWriteFontCollection1>& collection)
        {
            ComPtr<IDWriteFontSetBuilder1> builder;
            if (const HRESULT result = factory.CreateFontSetBuilder(&builder); FAILED(result))
            {
                return result;
            }
            if (const HRESULT result = builder->AddFontFile(&file); FAILED(result))
            {
                return result;
            }
            ComPtr<IDWriteFontSet> font_set;
            if (const HRESULT result = builder->CreateFontSet(&font_set); FAILED(result))
            {
                return result;
            }
            return factory.CreateFontCollectionFromFontSet(font_set.Get(), &collection);
        }

        HRESULT ReadFamilyName(IDWriteFontFamily& family, std::wstring& name)
        {
            ComPtr<IDWriteLocalizedStrings> names;
            if (const HRESULT result = family.GetFamilyNames(&names); FAILED(result))
            {
                return result;
            }
            if (names->GetCount() == 0)
            {
                return DWRITE_E_FILEFORMAT;
            }
            UINT32 length = 0;
            if (const HRESULT result = names->GetStringLength(0, &length); FAILED(result))
            {
                return result;
            }
            // GetString は、終端の 0 の分まで書く。
            name.resize(static_cast<size_t>(length) + 1);
            const HRESULT result = names->GetString(0, name.data(), length + 1);
            name.resize(length);
            return result;
        }

        HRESULT FillNative(std::span<const uint8_t> bytes, FontFaceNative& native)
        {
            const auto factory = GetDirectWriteFactory();
            if (!factory)
            {
                return factory.error();
            }
            const auto file = CreateMemoryFontFile(bytes);
            if (!file)
            {
                return file.error();
            }
            BOOL is_supported = FALSE;
            DWRITE_FONT_FILE_TYPE file_type = DWRITE_FONT_FILE_TYPE_UNKNOWN;
            DWRITE_FONT_FACE_TYPE face_type = DWRITE_FONT_FACE_TYPE_UNKNOWN;
            UINT32 face_count = 0;
            if (const HRESULT result = (*file)->Analyze(&is_supported, &file_type, &face_type, &face_count);
                FAILED(result))
            {
                return result;
            }
            if (!is_supported)
            {
                return DWRITE_E_FILEFORMAT;
            }
            if (const HRESULT result = CreateCollection(**factory, *file->Get(), native.collection); FAILED(result))
            {
                return result;
            }
            if (native.collection->GetFontFamilyCount() == 0)
            {
                return DWRITE_E_FILEFORMAT;
            }
            ComPtr<IDWriteFontFamily1> family;
            if (const HRESULT result = native.collection->GetFontFamily(0, &family); FAILED(result))
            {
                return result;
            }
            if (const HRESULT result = ReadFamilyName(*family.Get(), native.family_name); FAILED(result))
            {
                return result;
            }
            // 太さが何通りもあるファイルでは、標準の太さに一番近いものを使う。
            ComPtr<IDWriteFont> font;
            if (const HRESULT result = family->GetFirstMatchingFont(
                    DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font);
                FAILED(result))
            {
                return result;
            }
            native.weight = font->GetWeight();
            native.stretch = font->GetStretch();
            native.style = font->GetStyle();
            return font->CreateFontFace(&native.face);
        }

        uint64_t TakeNextId()
        {
            static std::atomic<uint64_t> next_id = 1;
            return next_id.fetch_add(1, std::memory_order_relaxed);
        }
    }

    FontFace::FontFace() = default;
    FontFace::~FontFace() = default;

    Result<std::shared_ptr<const FontFace>> FontFace::Create(std::vector<uint8_t> bytes)
    {
        if (!IsCompleteSingleFont(bytes))
        {
            return std::unexpected(DWRITE_E_FILEFORMAT);
        }
        auto native = std::make_unique<FontFaceNative>();
        if (const HRESULT result = FillNative(bytes, *native); FAILED(result))
        {
            return std::unexpected(result);
        }
        DWRITE_FONT_METRICS design_metrics = {};
        native->face->GetMetrics(&design_metrics);
        if (design_metrics.designUnitsPerEm == 0)
        {
            return std::unexpected(DWRITE_E_FILEFORMAT);
        }
        const float units_per_em = static_cast<float>(design_metrics.designUnitsPerEm);

        // コンストラクタを公開しないので、std::make_shared は使えない。
        std::shared_ptr<FontFace> face(new FontFace());
        face->bytes = std::move(bytes);
        face->native = std::move(native);
        face->metrics = FontMetrics{.ascent = static_cast<float>(design_metrics.ascent) / units_per_em,
                                    .descent = static_cast<float>(design_metrics.descent) / units_per_em,
                                    .line_gap = static_cast<float>(design_metrics.lineGap) / units_per_em};
        face->id = TakeNextId();
        return face;
    }

    uint32_t FontFace::GetGlyphIndex(char32_t code_point) const
    {
        const UINT32 code_points[1] = {static_cast<UINT32>(code_point)};
        UINT16 glyph_indices[1] = {0};
        if (FAILED(this->native->face->GetGlyphIndices(code_points, 1, glyph_indices)))
        {
            return 0;
        }
        return glyph_indices[0];
    }
}
