#include "pch.h"

#include "RenderPipeline/EditorPasses/PickReadback.h"

#include <cstring>

#include "Core/Log.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderHardwareInterface/Texture.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    PickReadback::PickReadback(Rhi::Device& device_, Rhi::FrameResources& frames_) : device(device_), frames(frames_)
    {
    }

    PickReadback::~PickReadback() = default;

    std::unique_ptr<Rhi::ReadbackBuffer> PickReadback::AcquireBuffer()
    {
        std::unique_ptr<Rhi::ReadbackBuffer> buffer;
        if (!this->free_buffers.empty())
        {
            buffer = std::move(this->free_buffers.back());
            this->free_buffers.pop_back();
        }
        else
        {
            auto created = Rhi::ReadbackBuffer::Create(this->device, 1, 1, Rhi::Format::R32Uint);
            if (!created)
            {
                LogError(
                    std::format("ID の読み戻しのバッファを作れない: 0x{:08X}", static_cast<uint32_t>(created.error())));
                return nullptr;
            }
            buffer = std::move(*created);
        }
        return buffer;
    }

    bool PickReadback::Request(Rhi::Texture& id_texture, uint32_t x, uint32_t y, uint64_t tag)
    {
        if (id_texture.GetFormat() != Rhi::Format::R32Uint || x >= id_texture.GetWidth() || y >= id_texture.GetHeight())
        {
            return false;
        }
        std::unique_ptr<Rhi::ReadbackBuffer> buffer = this->AcquireBuffer();
        if (!buffer)
        {
            return false;
        }
        this->frames.GetCommandList().CopyTextureRegionToReadback(id_texture, x, y, *buffer);
        this->in_flight.push_back({.buffer = std::move(buffer),
                                   .tag = tag,
                                   .is_depth = false,
                                   .fence_value = this->frames.GetFrameFenceValue()});
        return true;
    }

    bool PickReadback::RequestDepth(Rhi::Texture& depth_texture, uint32_t x, uint32_t y, uint64_t tag)
    {
        if (depth_texture.GetFormat() != Rhi::Format::D32FloatS8X24Uint || x >= depth_texture.GetWidth() ||
            y >= depth_texture.GetHeight())
        {
            return false;
        }
        // 4 バイトの 1 画素のバッファ（形式は、バイト数を合わせるために R32Uint。中身は float）。
        std::unique_ptr<Rhi::ReadbackBuffer> buffer = this->AcquireBuffer();
        if (!buffer)
        {
            return false;
        }
        this->frames.GetCommandList().CopyDepthPixelToReadback(depth_texture, x, y, *buffer);
        this->in_flight.push_back({.buffer = std::move(buffer),
                                   .tag = tag,
                                   .is_depth = true,
                                   .fence_value = this->frames.GetFrameFenceValue()});
        return true;
    }

    std::optional<PickReadbackResult> PickReadback::Poll()
    {
        if (this->in_flight.empty() || this->in_flight.front().fence_value > this->frames.GetCompletedFenceValue())
        {
            return std::nullopt;
        }
        Entry entry = std::move(this->in_flight.front());
        this->in_flight.erase(this->in_flight.begin());
        PickReadbackResult result{.tag = entry.tag, .value = 0, .is_depth = entry.is_depth, .depth = 0.0f};
        const auto pixels = entry.buffer->Read();
        if (pixels && pixels->size() >= sizeof(uint32_t))
        {
            if (entry.is_depth)
            {
                std::memcpy(&result.depth, pixels->data(), sizeof(float));
            }
            else
            {
                std::memcpy(&result.value, pixels->data(), sizeof(uint32_t));
            }
        }
        else
        {
            LogError("ID の読み戻しを読めない（何も無いとして扱う）");
        }
        this->free_buffers.push_back(std::move(entry.buffer));
        return result;
    }
}
