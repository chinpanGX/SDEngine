#pragma once

#include <cstdint>

namespace SDEngine::RenderHardwareInterface
{
    // リソースバリアの出し方（FR-RG-07）。切り替えは CommandList の中だけで行い、RenderGraph と各パスは方式を知らない。
    // 値は保存や JSON と対応するので、明示する。
    enum class BarrierMode : uint32_t
    {
        // 従来の D3D12_RESOURCE_BARRIER（リソースの状態）。
        Legacy = 0,
        // Enhanced Barriers（D3D12_TEXTURE_BARRIER。Sync、Access、Layout）。
        Enhanced = 1,
    };
}
