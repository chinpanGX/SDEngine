#pragma once

#include <cstdint>
#include <string_view>

namespace SDEngine::RenderGraph
{
    // パスを実行するキュー（FR-RG-06 のデバッガ連携で表示する）。今は Graphics だけで、すべてのパスが使う。
    // Compute は Async Compute（FR-RG-08）で足す。
    enum class QueueType : uint8_t
    {
        Graphics,
    };

    [[nodiscard]] constexpr std::string_view ToString(QueueType queue) noexcept
    {
        switch (queue)
        {
        case QueueType::Graphics:
            return "Graphics";
        }
        return "Graphics";
    }
}
