#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "RenderGraph/QueueType.h"
#include "RenderHardwareInterface/BarrierMode.h"

namespace SDEngine::RenderGraph
{
    // 表示用のアクセスの種類（Rendering Debugger の R / W / RW）。バリアのための使い方（Access）とは別の型。
    enum class AccessKind : uint8_t
    {
        Read,
        Write,
        ReadWrite,
    };

    // JSON に書く文字（"R"、"W"、"RW"）。
    [[nodiscard]] constexpr std::string_view ToString(AccessKind kind) noexcept
    {
        switch (kind)
        {
        case AccessKind::Read:
            return "R";
        case AccessKind::Write:
            return "W";
        case AccessKind::ReadWrite:
            return "RW";
        }
        return "R";
    }

    // パス 1 つ。order は実行する順（0 から）。カリングされたパスは -1。
    struct PassInfo
    {
        std::string name;
        int32_t order = -1;
        QueueType queue = QueueType::Graphics;
        bool culled = false;
    };

    // リソース 1 つ。first_pass と last_pass は、生存区間の最初と最後に使うパスの名前（実行するパスのうち。
    // 作る・読む・書く）。実行するパスが使わないリソースは空。
    struct ResourceInfo
    {
        std::string name;
        std::string first_pass;
        std::string last_pass;
    };

    // パスがリソースをどう使うか。同じパスと同じリソースの組は 1 件。
    struct AccessInfo
    {
        std::string pass;
        std::string resource;
        AccessKind kind = AccessKind::Read;
    };

    // Compile のあとのグラフの情報（11_RenderGraph FR-RG-06）。パスは登録の順、リソースはリソースの番号の順、
    // アクセスはパスの順（同じパスの中は、宣言に出てきた順）。
    struct RenderGraphSnapshot
    {
        std::vector<PassInfo> passes;
        std::vector<ResourceInfo> resources;
        std::vector<AccessInfo> accesses;
        // バリアの方式と、実際に出す遷移の本数（FR-RG-07。CompiledGraph と同じ値）。
        RenderHardwareInterface::BarrierMode barrier_mode = RenderHardwareInterface::BarrierMode::Legacy;
        uint32_t barrier_count = 0;
    };
}
