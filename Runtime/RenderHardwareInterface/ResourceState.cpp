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
        case ResourceState::NonPixelShaderResource:
            return static_cast<uint32_t>(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        }
        Check(false, "知らないリソースの状態");
        return 0;
    }

    namespace
    {
        constexpr uint32_t WRITE_ACCESS_MASK =
            static_cast<uint32_t>(D3D12_BARRIER_ACCESS_RENDER_TARGET | D3D12_BARRIER_ACCESS_UNORDERED_ACCESS |
                                  D3D12_BARRIER_ACCESS_DEPTH_STENCIL_WRITE | D3D12_BARRIER_ACCESS_COPY_DEST);

        EnhancedBarrierDesc MakeDesc(D3D12_BARRIER_SYNC sync, D3D12_BARRIER_ACCESS access,
                                     D3D12_BARRIER_LAYOUT layout) noexcept
        {
            EnhancedBarrierDesc desc;
            desc.is_valid = true;
            desc.sync = static_cast<uint32_t>(sync);
            desc.access = static_cast<uint32_t>(access);
            desc.layout = static_cast<uint32_t>(layout);
            desc.has_write_access = (desc.access & WRITE_ACCESS_MASK) != 0;
            return desc;
        }
    }

    EnhancedBarrierDesc ToEnhancedBarrier(ResourceState state) noexcept
    {
        switch (state)
        {
        case ResourceState::Common:
            return MakeDesc(D3D12_BARRIER_SYNC_ALL, D3D12_BARRIER_ACCESS_COMMON, D3D12_BARRIER_LAYOUT_COMMON);
        case ResourceState::Present:
            // PRESENT と COMMON の Layout は同じ値（0）。Present は何も使わない（NO_ACCESS）。
            return MakeDesc(D3D12_BARRIER_SYNC_NONE, D3D12_BARRIER_ACCESS_NO_ACCESS, D3D12_BARRIER_LAYOUT_PRESENT);
        case ResourceState::RenderTarget:
            return MakeDesc(D3D12_BARRIER_SYNC_RENDER_TARGET, D3D12_BARRIER_ACCESS_RENDER_TARGET,
                            D3D12_BARRIER_LAYOUT_RENDER_TARGET);
        case ResourceState::DepthWrite:
            return MakeDesc(D3D12_BARRIER_SYNC_DEPTH_STENCIL, D3D12_BARRIER_ACCESS_DEPTH_STENCIL_WRITE,
                            D3D12_BARRIER_LAYOUT_DEPTH_STENCIL_WRITE);
        case ResourceState::DepthRead:
            return MakeDesc(D3D12_BARRIER_SYNC_DEPTH_STENCIL, D3D12_BARRIER_ACCESS_DEPTH_STENCIL_READ,
                            D3D12_BARRIER_LAYOUT_DEPTH_STENCIL_READ);
        case ResourceState::PixelShaderResource:
            return MakeDesc(D3D12_BARRIER_SYNC_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE,
                            D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_SHADER_RESOURCE);
        case ResourceState::UnorderedAccess:
            // Compute のキューのパス（FR-RG-08）も書くので、キューを限らない Layout にする。
            return MakeDesc(D3D12_BARRIER_SYNC_ALL_SHADING, D3D12_BARRIER_ACCESS_UNORDERED_ACCESS,
                            D3D12_BARRIER_LAYOUT_UNORDERED_ACCESS);
        case ResourceState::CopySource:
            return MakeDesc(D3D12_BARRIER_SYNC_COPY, D3D12_BARRIER_ACCESS_COPY_SOURCE,
                            D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COPY_SOURCE);
        case ResourceState::CopyDest:
            return MakeDesc(D3D12_BARRIER_SYNC_COPY, D3D12_BARRIER_ACCESS_COPY_DEST,
                            D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COPY_DEST);
        case ResourceState::AllShaderResource:
            // ピクセルとそれ以外のシェーダから読む（Render Graph のテクスチャをコンピュートで読むとき）。
            return MakeDesc(D3D12_BARRIER_SYNC_ALL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE,
                            D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_SHADER_RESOURCE);
        case ResourceState::NonPixelShaderResource:
            // Compute のキューでも使えるよう、キューを限らない Layout にする。
            return MakeDesc(D3D12_BARRIER_SYNC_NON_PIXEL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE,
                            D3D12_BARRIER_LAYOUT_SHADER_RESOURCE);
        }
        Check(false, "知らないリソースの状態");
        return {};
    }

    EnhancedBarrierDesc ToEnhancedBarrierFromD3D12State(uint32_t d3d12_state) noexcept
    {
        constexpr auto ALL_SHADER_RESOURCE = static_cast<uint32_t>(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE |
                                                                   D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        if (d3d12_state == ALL_SHADER_RESOURCE)
        {
            return MakeDesc(D3D12_BARRIER_SYNC_ALL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE,
                            D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_SHADER_RESOURCE);
        }
        for (const ResourceState state :
             {ResourceState::Common, ResourceState::Present, ResourceState::RenderTarget, ResourceState::DepthWrite,
              ResourceState::DepthRead, ResourceState::PixelShaderResource, ResourceState::UnorderedAccess,
              ResourceState::CopySource, ResourceState::CopyDest, ResourceState::NonPixelShaderResource})
        {
            if (ToD3D12State(state) == d3d12_state)
            {
                return ToEnhancedBarrier(state);
            }
        }
        return {};
    }
}
