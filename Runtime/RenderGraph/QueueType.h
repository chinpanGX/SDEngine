#pragma once

#include <cstdint>
#include <string_view>

namespace SDEngine::RenderGraph
{
    // パスを実行するキュー（デバッガに表示する）。既定は Graphics。Compute は Async Compute のパスが
    // RenderGraphBuilder::SetQueue で選ぶ。
    enum class QueueType : uint8_t
    {
        Graphics,
        Compute,
    };

    [[nodiscard]] constexpr std::string_view ToString(QueueType queue) noexcept
    {
        switch (queue)
        {
        case QueueType::Graphics:
            return "Graphics";
        case QueueType::Compute:
            return "Compute";
        }
        return "Graphics";
    }
}
