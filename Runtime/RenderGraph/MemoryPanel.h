#pragma once

#include <cstdint>
#include <string>

namespace SDEngine::RenderHardwareInterface
{
    class Device;
}

namespace SDEngine::RenderGraph
{
    class TransientResourcePool;

    // 「Memory」パネル（FR-DBG-05）が値を読む元を渡す。フレームを持つ側（Runtime.exe の組み立て）が、デバイスと
    // トランジェントのプールを作ったあとに呼ぶ。nullptr は、その値を出さない（両方 nullptr なら何も書かない）。
    // 渡したものは、解除するまで生かしておく。メインスレッドだけで呼ぶ。
    void SetMemoryPanelSources(RenderHardwareInterface::Device* device, const TransientResourcePool* pool);

    // バイト数を MiB で小数 1 桁の文字にする（例: "1.5 MiB"）。
    [[nodiscard]] std::string FormatMebibytes(uint64_t bytes);
}
