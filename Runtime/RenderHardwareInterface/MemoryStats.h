#pragma once

#include <cstdint>

namespace SDEngine::RenderHardwareInterface
{
    class Device;

    // メモリの区分 1 つの使用量と予算（バイト。D-ENG-47）。
    struct GpuMemorySegment
    {
        uint64_t usage_bytes = 0;
        uint64_t budget_bytes = 0;
    };

    // D3D12MA の GetBudget の 2 組。local は VRAM、non_local はシステムメモリ（D-DBG-06）。
    struct GpuMemoryStats
    {
        GpuMemorySegment local;
        GpuMemorySegment non_local;
    };

    // 今の使用量と予算。OS の予算の更新の間隔で値が変わる。呼ぶ間隔は送る間隔（5〜10 Hz）にする。
    [[nodiscard]] GpuMemoryStats GetGpuMemoryStats(Device& device);
}
