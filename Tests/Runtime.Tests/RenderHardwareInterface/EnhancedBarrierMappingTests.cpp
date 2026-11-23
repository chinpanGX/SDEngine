#include <cstdint>
#include <initializer_list>

#include <doctest/doctest.h>

#include "RenderHardwareInterface/ResourceState.h"

TEST_CASE("every resource state has an enhanced barrier mapping and read states never carry write access")
{
    using namespace SDEngine::RenderHardwareInterface;
    for (const ResourceState state :
         {ResourceState::Common, ResourceState::Present, ResourceState::RenderTarget, ResourceState::DepthWrite,
          ResourceState::DepthRead, ResourceState::PixelShaderResource, ResourceState::UnorderedAccess,
          ResourceState::CopySource, ResourceState::CopyDest})
    {
        const EnhancedBarrierDesc desc = ToEnhancedBarrier(state);
        CHECK(desc.is_valid);
        if (state == ResourceState::DepthRead || state == ResourceState::PixelShaderResource ||
            state == ResourceState::CopySource)
        {
            CHECK_FALSE(desc.has_write_access);
        }
    }
}

TEST_CASE("write states carry write access and the d3d12 state lookup agrees with the table")
{
    using namespace SDEngine::RenderHardwareInterface;
    for (const ResourceState state : {ResourceState::RenderTarget, ResourceState::DepthWrite,
                                      ResourceState::UnorderedAccess, ResourceState::CopyDest})
    {
        CHECK(ToEnhancedBarrier(state).has_write_access);
        CHECK(ToEnhancedBarrierFromD3D12State(ToD3D12State(state)) == ToEnhancedBarrier(state));
    }
    // Present は D3D12 の状態が Common と同じ（0）なので、状態から引くと Common の組になる。Layout は同じ。
    CHECK(ToEnhancedBarrierFromD3D12State(ToD3D12State(ResourceState::Present)).layout ==
          ToEnhancedBarrier(ResourceState::Present).layout);
    // 表に無い状態は無効。
    CHECK_FALSE(ToEnhancedBarrierFromD3D12State(0x7FFFFFFFu).is_valid);
}
