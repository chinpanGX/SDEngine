#pragma once

#include <cstdint>

namespace SDEngine::RenderHardwareInterface
{
    // 公開ヘッダに DXGI の型を出さないため、自前の型にして RenderHardwareInterface の中で DXGI_FORMAT に変換する。
    enum class Format : uint32_t
    {
        Rgba8Unorm,
        Rgba8UnormSrgb,
        // 符号なし 32 ビット整数（ID バッファ）。ブレンドはできない。
        R32Uint,
        // HDR の Scene Color と GBuffer3 の Emission。
        Rgba16Float,
        // Motion Vectors。
        Rg16Float,
        // 深度とステンシル。ステンシルはまだ使わない。シェーダからは読まない。
        D32FloatS8X24Uint,
        // 影の深度。シェーダからは R32_FLOAT で読む。
        D32Float,
        // HDR10 の出力（Rec. 2020 と PQ のバックバッファ）。
        Rgb10A2Unorm,
        // 32 ビットの浮動小数点 1 チャンネル（深度のピラミッド、画面空間の AO）。
        R32Float,
        // 8 ビットの 1 チャンネル（字の距離の画像）。
        R8Unorm,
    };

    [[nodiscard]] uint32_t GetBytesPerPixel(Format format) noexcept;
}
