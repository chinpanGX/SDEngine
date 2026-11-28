#pragma once

#include <cstdint>
#include <string_view>

namespace SDEngine::RenderGraph
{
    // パスを実行するキュー（デバッガに表示する）。今は Graphics だけで、すべてのパスが使う。
    // Compute は Async Compute で足す。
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
