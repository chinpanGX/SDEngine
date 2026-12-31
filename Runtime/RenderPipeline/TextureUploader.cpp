#include "pch.h"

#include "RenderPipeline/TextureUploader.h"

#include <cstring>
#include <optional>

#include "Core/Assert.h"
#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/UploadRingBuffer.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        namespace Rhi = RenderHardwareInterface;

        // テクスチャの置き場の揃え（D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT）。
        constexpr uint64_t PLACEMENT_ALIGNMENT = 512;

        Rhi::Format ToRhiFormat(Asset::TextureFormat format)
        {
            switch (format)
            {
            case Asset::TextureFormat::Rgba8Unorm:
                return Rhi::Format::Rgba8Unorm;
            case Asset::TextureFormat::Rgba8UnormSrgb:
                return Rhi::Format::Rgba8UnormSrgb;
            }
            Check(false, "知らないテクスチャの形式");
            return Rhi::Format::Rgba8Unorm;
        }

        bool MatchesFootprints(const Asset::TextureImage& image, const Rhi::CopyableFootprints& footprints)
        {
            if (image.mips.size() != footprints.subresources.size())
            {
                return false;
            }
            const uint32_t mip_count = static_cast<uint32_t>(image.mips.size());
            for (uint32_t mip = 0; mip < mip_count; ++mip)
            {
                const Asset::TextureMip& level = image.mips[mip];
                const Rhi::SubresourceFootprint& footprint = footprints.subresources[mip];
                if (level.width != footprint.width || level.height != footprint.height ||
                    level.pixels.size() != footprint.row_bytes * footprint.row_count)
                {
                    return false;
                }
            }
            return true;
        }

        // 画素を、行のピッチを付けて base の下に並べる。
        void WritePixels(const Asset::TextureImage& image, const Rhi::CopyableFootprints& footprints, std::byte* base)
        {
            const uint32_t mip_count = static_cast<uint32_t>(image.mips.size());
            for (uint32_t mip = 0; mip < mip_count; ++mip)
            {
                const Rhi::SubresourceFootprint& footprint = footprints.subresources[mip];
                const uint8_t* source = image.mips[mip].pixels.data();
                std::byte* destination = base + footprint.offset;
                for (uint32_t row = 0; row < footprint.row_count; ++row)
                {
                    std::memcpy(destination + static_cast<uint64_t>(row) * footprint.row_pitch,
                                source + static_cast<uint64_t>(row) * footprint.row_bytes, footprint.row_bytes);
                }
            }
        }
    }

    TextureUploader::TextureUploader(Rhi::Device& device_, Rhi::DescriptorHeap& heap_, Rhi::FrameResources& frames_)
        : device(device_), heap(heap_), frames(frames_)
    {
    }

    TextureUploader::~TextureUploader() = default;

    Result<GpuTexture> TextureUploader::Upload(const Asset::TextureImage& image, UploadMethod method)
    {
        if (image.width == 0 || image.height == 0 || image.mips.empty())
        {
            return std::unexpected(E_INVALIDARG);
        }
        auto created = Rhi::Texture::Create(this->device, {.width = image.width,
                                                           .height = image.height,
                                                           .mip_levels = static_cast<uint32_t>(image.mips.size()),
                                                           .format = ToRhiFormat(image.format)});
        if (!created)
        {
            return std::unexpected(created.error());
        }
        std::unique_ptr<Rhi::Texture> texture = std::move(*created);
        const Rhi::CopyableFootprints footprints = texture->GetCopyableFootprints();
        if (!MatchesFootprints(image, footprints))
        {
            return std::unexpected(E_INVALIDARG);
        }

        Rhi::CommandList& commands = this->frames.GetCommandList();
        Rhi::UploadRingBuffer& ring = this->frames.GetUploadRing();
        // アップロード元の用意と SRV の作成は、コピーを記録する前に済ませる。
        // 途中で失敗しても、コマンドリストに何も残さず、SRV の番号も漏らさないため。
        // 1 フレームで使う量がリングを超えると止まるので、半分を超えるものは、その場で作るバッファに逃がす。
        const bool use_ring = method == UploadMethod::Auto && footprints.total_bytes <= ring.GetSize() / 2;
        std::optional<Rhi::UploadAllocation> allocation;
        std::unique_ptr<Rhi::Buffer> buffer;
        if (use_ring)
        {
            auto allocated = ring.Allocate(footprints.total_bytes, PLACEMENT_ALIGNMENT);
            if (!allocated)
            {
                return std::unexpected(allocated.error());
            }
            allocation = *allocated;
            WritePixels(image, footprints, allocation->data.data());
        }
        else
        {
            auto created_buffer = Rhi::Buffer::Create(
                this->device, {.size_bytes = footprints.total_bytes, .heap = Rhi::BufferHeap::Upload});
            if (!created_buffer)
            {
                return std::unexpected(created_buffer.error());
            }
            buffer = std::move(*created_buffer);
            WritePixels(image, footprints, buffer->Map().data());
        }

        const auto srv = texture->CreateSrv(this->heap);
        if (!srv)
        {
            return std::unexpected(srv.error());
        }

        const uint32_t subresource_count = static_cast<uint32_t>(footprints.subresources.size());
        if (use_ring)
        {
            for (uint32_t mip = 0; mip < subresource_count; ++mip)
            {
                commands.CopyUploadToTexture(ring, *allocation, *texture, mip, footprints.subresources[mip]);
            }
            ++this->ring_upload_count;
        }
        else
        {
            for (uint32_t mip = 0; mip < subresource_count; ++mip)
            {
                commands.CopyBufferToTexture(*buffer, 0, *texture, mip, footprints.subresources[mip]);
            }
            this->pending_buffers.push_back(
                {.buffer = std::move(buffer), .fence_value = this->frames.GetFrameFenceValue()});
            ++this->temporary_upload_count;
        }

        commands.TransitionToShaderResource(*texture);
        GpuTexture result;
        result.texture = std::move(texture);
        return result;
    }

    uint64_t TextureUploader::GetStagingBytes(const Asset::TextureImage& image) const
    {
        // D3D12 の GetCopyableFootprints と同じ並べ方。テクスチャを作らずに求めるため、自分で数える。
        // 形式は、どれも 1 画素 4 バイト。行の幅は 256 バイト、段の先頭は 512 バイトにそろえる。
        constexpr uint64_t ROW_PITCH_ALIGNMENT = 256;
        constexpr uint64_t BYTES_PER_PIXEL = 4;
        if (image.width == 0 || image.height == 0)
        {
            return 0;
        }
        uint64_t total_bytes = 0;
        for (const Asset::TextureMip& mip : image.mips)
        {
            const uint64_t offset = (total_bytes + PLACEMENT_ALIGNMENT - 1) / PLACEMENT_ALIGNMENT * PLACEMENT_ALIGNMENT;
            const uint64_t row_bytes = mip.width * BYTES_PER_PIXEL;
            const uint64_t row_pitch =
                (row_bytes + ROW_PITCH_ALIGNMENT - 1) / ROW_PITCH_ALIGNMENT * ROW_PITCH_ALIGNMENT;
            if (mip.height == 0)
            {
                continue;
            }
            total_bytes = offset + row_pitch * (mip.height - 1) + row_bytes;
        }
        return total_bytes;
    }

    void TextureUploader::Release(GpuTexture&& texture)
    {
        if (!texture.IsValid())
        {
            return;
        }
        const Rhi::DescriptorIndex index = texture.GetSrvIndex();
        this->pending_textures.push_back({.texture = std::move(texture.texture),
                                          .srv_index = index,
                                          .fence_value = this->frames.GetFrameFenceValue()});
    }

    void TextureUploader::Collect()
    {
        const uint64_t completed = this->frames.GetCompletedFenceValue();
        std::erase_if(this->pending_buffers,
                      [completed](const PendingBuffer& entry) { return entry.fence_value <= completed; });
        std::erase_if(this->pending_textures, [this, completed](PendingTexture& entry) {
            if (entry.fence_value > completed)
            {
                return false;
            }
            this->heap.FreeResourceIndex(entry.srv_index, entry.fence_value);
            return true;
        });
        this->heap.ReclaimResourceIndices(completed);
    }

    uint32_t TextureUploader::GetTemporaryBufferCount() const noexcept
    {
        return static_cast<uint32_t>(this->pending_buffers.size());
    }

    uint32_t TextureUploader::GetPendingReleaseCount() const noexcept
    {
        return static_cast<uint32_t>(this->pending_textures.size());
    }

    uint32_t TextureUploader::GetRingUploadCount() const noexcept
    {
        return this->ring_upload_count;
    }

    uint32_t TextureUploader::GetTemporaryUploadCount() const noexcept
    {
        return this->temporary_upload_count;
    }
}
