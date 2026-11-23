#pragma once

#include <cstdint>

namespace SDEngine::RenderHardwareInterface
{
    // 公開ヘッダに DXGI の型を出さないため、自前の型にして RenderHardwareInterface の中で DXGI_FORMAT に変換する。
    enum class Format : uint32_t
    {
        Rgba8Unorm,
        Rgba8UnormSrgb,
        // 深度とステンシル（D-RND-10）。ステンシルはまだ使わない。シェーダからは読まない。
        D32FloatS8X24Uint,
    };

    [[nodiscard]] uint32_t GetBytesPerPixel(Format format) noexcept;
}
