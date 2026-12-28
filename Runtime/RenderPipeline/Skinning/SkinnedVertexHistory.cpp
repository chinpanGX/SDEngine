#include "pch.h"

#include "RenderPipeline/Skinning/SkinnedVertexHistory.h"

#include "Asset/ModelData.h"
#include "Core/Assert.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    std::unique_ptr<SkinnedVertexHistory> SkinnedVertexHistory::Create(Rhi::Device& device, Rhi::DescriptorHeap& heap,
                                                                       uint32_t vertex_count)
    {
        std::unique_ptr<SkinnedVertexHistory> history(new SkinnedVertexHistory());
        for (auto& buffer : history->buffers)
        {
            auto created = Rhi::Buffer::Create(device, {.size_bytes = uint64_t{vertex_count} * sizeof(Asset::Vertex),
                                                        .heap = Rhi::BufferHeap::Default,
                                                        .allow_unordered_access = true});
            Check(created.has_value(), "スキニングの出力のバッファを作れない");
            buffer = std::move(*created);
            Check(buffer->CreateSrv(heap).has_value(), "スキニングの出力の SRV を作れない");
            Check(buffer->CreateUav(heap).has_value(), "スキニングの出力の UAV を作れない");
        }
        history->vertex_count = vertex_count;
        return history;
    }

    void SkinnedVertexHistory::BeginDeform() noexcept
    {
        if (this->written)
        {
            this->previous = this->current;
            this->current = 1 - this->current;
        }
        this->written = true;
    }

    void SkinnedVertexHistory::HoldCurrent() noexcept
    {
        this->previous = this->current;
    }

    void SkinnedVertexHistory::Discard() noexcept
    {
        this->written = false;
        this->previous = this->current;
    }

    Rhi::Buffer& SkinnedVertexHistory::GetCurrent() const noexcept
    {
        return *this->buffers[this->current];
    }

    Rhi::Buffer& SkinnedVertexHistory::GetPrevious() const noexcept
    {
        return *this->buffers[this->previous];
    }

    Rhi::ResourceState& SkinnedVertexHistory::GetCurrentState() noexcept
    {
        return this->states[this->current];
    }

    uint32_t SkinnedVertexHistory::GetVertexCount() const noexcept
    {
        return this->vertex_count;
    }

    Rhi::Buffer& SkinnedVertexHistory::GetBuffer(uint32_t slot) const noexcept
    {
        return *this->buffers[slot];
    }

    std::unique_ptr<Rhi::Buffer> SkinnedVertexHistory::TakeBuffer(uint32_t slot) noexcept
    {
        return std::move(this->buffers[slot]);
    }
}
