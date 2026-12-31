#include "pch.h"

#include "RenderPipeline/ModelUploader.h"

#include <cstring>
#include <limits>
#include <optional>

#include "Core/Assert.h"
#include "Core/Log.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/UploadRingBuffer.h"
#include "RenderPipeline/ModelUploadJob.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        namespace Rhi = RenderHardwareInterface;
    }

    ModelUploader::ModelUploader(Rhi::Device& device_, Rhi::DescriptorHeap& heap_, Rhi::FrameResources& frames_,
                                 TextureUploader& textures_)
        : device(device_), heap(heap_), frames(frames_), texture_uploader(textures_)
    {
    }

    ModelUploader::~ModelUploader() = default;

    Result<std::unique_ptr<Rhi::Buffer>> ModelUploader::CreateBuffer(const void* data, uint64_t size_bytes)
    {
        auto created = Rhi::Buffer::Create(this->device, {.size_bytes = size_bytes, .heap = Rhi::BufferHeap::Default});
        if (!created)
        {
            return std::unexpected(created.error());
        }
        std::unique_ptr<Rhi::Buffer> buffer = std::move(*created);

        Rhi::CommandList& commands = this->frames.GetCommandList();
        Rhi::UploadRingBuffer& ring = this->frames.GetUploadRing();
        // 送り元の用意と SRV の作成は、コピーを記録する前に済ませる（途中で失敗しても、コマンドリストに何も残さず、
        // SRV の番号も漏らさないため）。リングは、このフレームの予算（リングの 1/4）の範囲だけ使う。
        const uint64_t fence_value = this->frames.GetFrameFenceValue();
        if (fence_value != this->ring_budget_fence_value)
        {
            this->ring_budget_fence_value = fence_value;
            this->ring_bytes_in_frame = 0;
        }
        const uint64_t ring_budget = ring.GetSize() / 4;
        const bool use_ring = this->ring_bytes_in_frame + size_bytes <= ring_budget;
        std::optional<Rhi::UploadAllocation> allocation;
        std::unique_ptr<Rhi::Buffer> source;
        if (use_ring)
        {
            auto allocated = ring.Allocate(size_bytes);
            if (!allocated)
            {
                return std::unexpected(allocated.error());
            }
            allocation = *allocated;
            std::memcpy(allocation->data.data(), data, static_cast<size_t>(size_bytes));
        }
        else
        {
            auto upload =
                Rhi::Buffer::Create(this->device, {.size_bytes = size_bytes, .heap = Rhi::BufferHeap::Upload});
            if (!upload)
            {
                return std::unexpected(upload.error());
            }
            source = std::move(*upload);
            std::memcpy(source->Map().data(), data, static_cast<size_t>(size_bytes));
        }
        if (const auto srv = buffer->CreateSrv(this->heap); !srv)
        {
            return std::unexpected(srv.error());
        }

        if (use_ring)
        {
            this->ring_bytes_in_frame += size_bytes;
            commands.CopyUploadToDefaultBuffer(ring, *allocation, *buffer, size_bytes);
            ++this->ring_upload_count;
        }
        else
        {
            commands.CopyBufferToDefaultBuffer(*source, 0, *buffer, size_bytes);
            this->temporary_sources.push_back({.buffer = std::move(source), .fence_value = fence_value});
            ++this->temporary_upload_count;
        }
        return buffer;
    }

    Result<GpuModel> ModelUploader::Upload(const Asset::ModelData& source,
                                           std::span<const Asset::MToonMaterialDesc> mtoon)
    {
        auto decoded = DecodeModelTextures(source, mtoon);
        if (!decoded)
        {
            LogError(decoded.error().message);
            return std::unexpected(decoded.error().code);
        }
        ModelUploadJob job(*this, source, mtoon, std::move(*decoded));
        UploadBudget unlimited(std::numeric_limits<uint64_t>::max());
        const auto finished = job.Advance(unlimited);
        if (!finished)
        {
            return std::unexpected(finished.error());
        }
        return job.Take();
    }

    void ModelUploader::ReleaseBuffer(std::unique_ptr<Rhi::Buffer> buffer)
    {
        if (buffer == nullptr)
        {
            return;
        }
        const Rhi::DescriptorIndex index = buffer->GetSrvIndex();
        this->pending_buffers.push_back(
            {.buffer = std::move(buffer), .srv_index = index, .fence_value = this->frames.GetFrameFenceValue()});
    }

    void ModelUploader::Release(GpuModel&& model)
    {
        GpuModel owned = std::move(model);
        for (GpuMesh& mesh : owned.meshes)
        {
            for (GpuPrimitive& primitive : mesh.primitives)
            {
                this->ReleaseBuffer(std::move(primitive.vertices));
                this->ReleaseBuffer(std::move(primitive.indices));
                this->ReleaseBuffer(std::move(primitive.skin));
            }
        }
        for (GpuTexture& texture : owned.textures)
        {
            this->texture_uploader.Release(std::move(texture));
        }
    }

    void ModelUploader::Collect()
    {
        const uint64_t completed = this->frames.GetCompletedFenceValue();
        std::erase_if(this->temporary_sources,
                      [completed](const TemporarySource& entry) { return entry.fence_value <= completed; });
        std::erase_if(this->pending_buffers, [this, completed](PendingBuffer& entry) {
            if (entry.fence_value > completed)
            {
                return false;
            }
            this->heap.FreeResourceIndex(entry.srv_index, entry.fence_value);
            return true;
        });
        this->heap.ReclaimResourceIndices(completed);
    }

    uint32_t ModelUploader::GetPendingReleaseCount() const noexcept
    {
        return static_cast<uint32_t>(this->pending_buffers.size());
    }

    uint32_t ModelUploader::GetTemporaryBufferCount() const noexcept
    {
        return static_cast<uint32_t>(this->temporary_sources.size());
    }

    uint32_t ModelUploader::GetRingUploadCount() const noexcept
    {
        return this->ring_upload_count;
    }

    uint32_t ModelUploader::GetTemporaryUploadCount() const noexcept
    {
        return this->temporary_upload_count;
    }
}
