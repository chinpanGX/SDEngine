#pragma once

#include <string_view>

#include "Asset/TextureImage.h"
#include "Core/Result.h"

namespace SDEngine::Asset
{
    // DDS（拡張子 .dds）と、WIC が読める画像（PNG など）を読む。パスは UTF-8。
    // 画素は RGBA8 で返し、ColorSpace::Srgb なら形式を _SRGB にする（画素の値は変えない）。
    // ファイルが無い、壊れているときは HRESULT で返す。配列、キューブ、3D の DDS は E_NOTIMPL。
    // WIC を使うので、呼ぶスレッドで COM を初期化しておくこと（CoInitializeEx。この関数は初期化も終了もしない）。
    [[nodiscard]] Result<TextureImage> ImportTexture(std::string_view path, ColorSpace color_space);
}
