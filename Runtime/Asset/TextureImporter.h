#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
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

    // メモリ上の符号化された画像（モデルに埋め込まれた PNG、JPEG、DDS など）を読む。DDS かどうかは、先頭の
    // マジック（"DDS "）で決める。ほかは ImportTexture と同じ（RGBA8、COM の初期化、エラー）。
    [[nodiscard]] Result<TextureImage> ImportTextureFromMemory(std::span<const std::byte> data, ColorSpace color_space);

    // 画像の大きさ。単位は px。
    struct TextureSize
    {
        uint32_t width = 0;
        uint32_t height = 0;
    };

    // 画素を読まずに、WIC と DDS のヘッダから大きさだけを読む。パス、エラー、COM の決まりは ImportTexture と同じ。
    [[nodiscard]] Result<TextureSize> ReadTextureSize(std::string_view path);
}
