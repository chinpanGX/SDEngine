#include "pch.h"

#include "RenderHardwareInterface/ResourceState.h"

#include "Core/Assert.h"

namespace SDEngine::RenderHardwareInterface
{
    uint32_t ToD3D12State(ResourceState state) noexcept
    {
        switch (state)
        {
        case ResourceState::Common:
            return static_cast<uint32_t>(D3D12_RESOURCE_STATE_COMMON);
        case ResourceState::Present:
            return static_cast<uint32_t>(D3D12_RESOURCE_STATE_PRESENT);
        case ResourceState::RenderTarget:
            return static_cast<uint32_t>(D3D12_RESOURCE_STATE_RENDER_TARGET);
        case ResourceState::DepthWrite:
            return static_cast<uint32_t>(D3D12_RESOURCE_STATE_DEPTH_WRITE);
        case ResourceState::DepthRead:
            return static_cast<uint32_t>(D3D12_RESOURCE_STATE_DEPTH_READ);
        case ResourceState::PixelShaderResource:
            return static_cast<uint32_t>(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        case ResourceState::UnorderedAccess:
            return static_cast<uint32_t>(D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        case ResourceState::CopySource:
            return static_cast<uint32_t>(D3D12_RESOURCE_STATE_COPY_SOURCE);
        case ResourceState::CopyDest:
            return static_cast<uint32_t>(D3D12_RESOURCE_STATE_COPY_DEST);
        case ResourceState::AllShaderResource:
            return static_cast<uint32_t>(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE |
                                         D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        }
        Check(false, "知らないリソースの状態");
        return 0;
    }
}
