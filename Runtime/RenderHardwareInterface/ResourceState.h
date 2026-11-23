#pragma once

#include <cstdint>

namespace SDEngine::RenderHardwareInterface
{
    class Texture;

    // リソースの状態。公開ヘッダに d3d12.h を出さないため、自前の型にして .cpp で D3D12_RESOURCE_STATES に変える。
    // Common と Present は D3D12 では同じ値（0）だが、使い道が違うので分けて持つ。
    enum class ResourceState : uint32_t
    {
        Common,
        Present,
        RenderTarget,
        DepthWrite,
        DepthRead,
        // ピクセルシェーダから読む。ピクセル以外のシェーダから読む状態は、必要になったときに足す。
        PixelShaderResource,
        UnorderedAccess,
        CopySource,
        CopyDest,
        // ピクセルシェーダとそれ以外（コンピュートなど）のシェーダから読む。バッファの SRV 用（FR-RND-03）。
        AllShaderResource,
    };

    // D3D12_RESOURCE_STATES の値（Texture::GetState と同じ型）に変える。
    [[nodiscard]] uint32_t ToD3D12State(ResourceState state) noexcept;

    // texture を after の状態へ遷移させる。今の状態は texture が持つ（CommandList::ResourceBarriers が読む）。
    struct ResourceTransition
    {
        Texture* texture = nullptr;
        ResourceState after = ResourceState::Common;
    };
}
