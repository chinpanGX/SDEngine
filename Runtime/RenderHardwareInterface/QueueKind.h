#pragma once

#include <cstdint>

namespace SDEngine::RenderHardwareInterface
{
    // RHI の中のコマンドキューの種類。RenderGraph の QueueType とは別で、RenderGraph が写す。
    enum class QueueKind : uint8_t
    {
        Direct = 0,
        Compute = 1,
    };

    // 1 フレームのキューの切り替え（直接キューとコンピュートのキューの間の待ち合わせ）の回数の、上限の見積もり。
    // フレームの途中で確保しないよう、先に取っておく容量を決めるために使う。超えても動く（そのとき 1 回だけ確保する）。
    inline constexpr uint32_t ESTIMATED_QUEUE_SWITCHES_PER_FRAME = 8;

    // キューの GPU の時計と CPU の時計（QPC）を同じ瞬間に読んだ値と、それぞれの 1 秒あたりの tick の数。
    struct QueueClockSample
    {
        uint64_t gpu_ticks = 0;
        uint64_t cpu_ticks = 0;
        uint64_t gpu_frequency = 1;
        uint64_t cpu_frequency = 1;
    };
}
