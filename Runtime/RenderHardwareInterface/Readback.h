#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include <wrl/client.h>

#include "Core/Result.h"
#include "RenderHardwareInterface/Format.h"

struct ID3D12Resource;

namespace SDEngine::RenderHardwareInterface
{
    class Device;
    class Texture;

    // Read は、CommandList::CopyTextureToReadback を GPU が終えてから呼ぶ。
    class ReadbackBuffer
    {
      public:
        // ミップ 0 だけを受ける。
        [[nodiscard]] static Result<std::unique_ptr<ReadbackBuffer>> Create(Device& device, const Texture& texture);
        // width x height 画素の領域だけを受ける（CommandList::CopyTextureRegionToReadback で写す。1
        // 画素の読み戻し用）。
        [[nodiscard]] static Result<std::unique_ptr<ReadbackBuffer>> Create(Device& device, uint32_t width,
                                                                            uint32_t height, Format format);

        // バッファの size_bytes バイトを受ける（CommandList::CopyBufferToReadback で写す）。Read は、その
        // バイト列をそのまま返す（行の詰め物なし）。
        [[nodiscard]] static Result<std::unique_ptr<ReadbackBuffer>> CreateForBuffer(Device& device,
                                                                                     uint64_t size_bytes);

        ~ReadbackBuffer();
        ReadbackBuffer(const ReadbackBuffer&) = delete;
        ReadbackBuffer& operator=(const ReadbackBuffer&) = delete;

        // 行の詰め物（256 バイトの境目）を除いて、上の行から詰めた画素を返す。
        [[nodiscard]] Result<std::vector<uint8_t>> Read() const;
        // Read と同じ中身を、呼び出し側の領域に書く（確保しない。destination は GetWidth() * GetHeight() *
        // GetBytesPerPixel() バイト以上。小さければ E_INVALIDARG）。
        [[nodiscard]] Result<void> ReadInto(std::span<uint8_t> destination) const;

        // 1 画素だけを読む（毎フレーム読んでも確保しない。NFR-10）。画素の先頭の最大 4
        // バイトを、先頭のバイトを下位にして 詰めて返す。範囲の外は E_INVALIDARG。
        [[nodiscard]] Result<uint32_t> ReadPixel(uint32_t x, uint32_t y) const;

        [[nodiscard]] ID3D12Resource* GetResource() const noexcept;
        // 256 バイトの境目にそろえた行のバイト数。
        [[nodiscard]] uint32_t GetRowPitch() const noexcept;
        [[nodiscard]] uint32_t GetWidth() const noexcept;
        [[nodiscard]] uint32_t GetHeight() const noexcept;
        [[nodiscard]] uint32_t GetBytesPerPixel() const noexcept;
        // CreateForBuffer で作ったときのバイト数。テクスチャ用は 0。
        [[nodiscard]] uint64_t GetBufferSize() const noexcept;

      private:
        ReadbackBuffer() = default;

        Microsoft::WRL::ComPtr<ID3D12Resource> buffer;
        uint32_t row_pitch = 0;
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t bytes_per_pixel = 0;
        // CreateForBuffer で作ったときのバイト数（そうでなければ 0）。
        uint64_t buffer_size = 0;
    };
}
