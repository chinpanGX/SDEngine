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
        // ピクセルシェーダとそれ以外（コンピュートなど）のシェーダから読む。バッファの SRV 用。
        AllShaderResource,
        // ピクセル以外のシェーダ（コンピュート）から読む。Compute のキューで読むテクスチャ用（Compute のキューは
        // PIXEL_SHADER_RESOURCE を受け付けない）。
        NonPixelShaderResource,
    };

    // D3D12_RESOURCE_STATES の値（Texture::GetState と同じ型）に変える。
    [[nodiscard]] uint32_t ToD3D12State(ResourceState state) noexcept;

    // Enhanced Barriersの Sync、Access、Layout の組。公開ヘッダに d3d12.h を出さないため、
    // D3D12_BARRIER_SYNC、D3D12_BARRIER_ACCESS、D3D12_BARRIER_LAYOUT の値を整数で持つ。
    struct EnhancedBarrierDesc
    {
        bool is_valid = false;
        // access に書き込み（描画先、深度の書き込み、UAV、コピー先）が入るか。
        bool has_write_access = false;
        uint32_t sync = 0;
        uint32_t access = 0;
        uint32_t layout = 0;

        [[nodiscard]] bool operator==(const EnhancedBarrierDesc&) const noexcept = default;
    };

    // ResourceState の 1 つの値を、Enhanced Barriers の組に変える表。ResourceState に値を足したら表にも足す。
    [[nodiscard]] EnhancedBarrierDesc ToEnhancedBarrier(ResourceState state) noexcept;
    // D3D12_RESOURCE_STATES の値（Texture::GetState）から引く。表にある ResourceState の値と、シェーダ全般から読む
    // 状態（PIXEL と NON_PIXEL の両方）を扱う。ほかの値は is_valid が false。
    [[nodiscard]] EnhancedBarrierDesc ToEnhancedBarrierFromD3D12State(uint32_t d3d12_state) noexcept;

    // Texture の Layout が、まだ Enhanced Barriers に入っていないことを表す値。従来の API で作ったテクスチャは、COMMON
    // 以外の 状態のままでは Enhanced の ID3D12GraphicsCommandList7::Barrier
    // に使えない（バリアの相互運用の決まり）。CommandList が、 Enhanced の最初のバリアの前に COMMON へ遷移させる。
    constexpr uint32_t LAYOUT_LEGACY = 0xFFFFFFFFu;

    // texture を after の状態へ遷移させる。今の状態は texture が持つ（CommandList::ResourceBarriers が読む）。
    struct ResourceTransition
    {
        Texture* texture = nullptr;
        ResourceState after = ResourceState::Common;
    };
}
