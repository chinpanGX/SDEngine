#pragma once

// Asset の中だけで使う。dwrite_3.h を公開ヘッダに出さないため、DirectWrite の型はここにまとめる。

#include <cstdint>
#include <span>
#include <string>

#include <dwrite_3.h>
#include <wrl/client.h>

#include "Core/Result.h"

namespace SDEngine::Asset
{
    // プロセスに 1 つの工場。初めて呼んだときに作る。作れなければ、その HRESULT を毎回返す。
    // どのスレッドから呼んでもよい。ポインタは、プロセスの終わりまで使える。
    [[nodiscard]] Result<IDWriteFactory5*> GetDirectWriteFactory();

    // bytes を写して持つ IDWriteFontFile を作る。呼んだあとに bytes を放してよい。
    [[nodiscard]] Result<Microsoft::WRL::ComPtr<IDWriteFontFile>> CreateMemoryFontFile(std::span<const uint8_t> bytes);

    // FontFace が std::unique_ptr で持つ。FontFace::Create が全部を埋める。null は無い。
    struct FontFaceNative
    {
        // このフォントのファイルだけの集まり。家族は 1 つ。
        Microsoft::WRL::ComPtr<IDWriteFontCollection1> collection;
        // collection の家族 0 の名前。GetFamilyNames の 0 番目の文字列。
        std::wstring family_name;
        // 選んだフォントの輪郭、字の番号、寸法。
        Microsoft::WRL::ComPtr<IDWriteFontFace> face;
        // 選んだフォントの値。IDWriteFont から取る。
        DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL;
        DWRITE_FONT_STRETCH stretch = DWRITE_FONT_STRETCH_NORMAL;
        DWRITE_FONT_STYLE style = DWRITE_FONT_STYLE_NORMAL;
    };
}
