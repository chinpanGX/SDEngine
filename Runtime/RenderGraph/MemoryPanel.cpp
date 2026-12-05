#include "pch.h"

#include "RenderGraph/MemoryPanel.h"

#include <format>

#include "Core/DebugPanel.h"
#include "RenderGraph/TransientResourcePool.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/MemoryStats.h"

// 「Memory」パネル。Rendering Debugger の登録の仕組みに、このファイル 1 つで足す。
// GPU メモリの使用量と予算（ローカル = VRAM、ローカルでない = システムメモリ）と、エイリアスで減った量を、
// ReadOnlyValue で出す。値は MiB で小数 1 桁の文字にして送る。
namespace SDEngine::RenderGraph
{
    namespace
    {
        // メインスレッドだけで読み書きする。
        RenderHardwareInterface::Device* source_device = nullptr;
        const TransientResourcePool* source_pool = nullptr;
    }

    void SetMemoryPanelSources(RenderHardwareInterface::Device* device, const TransientResourcePool* pool)
    {
        source_device = device;
        source_pool = pool;
    }

    namespace
    {
        constexpr std::string_view MEBIBYTES_FORMAT = "{} MiB";

        DebugFixed ToMebibytes(uint64_t bytes)
        {
            return {.value = static_cast<double>(bytes) / (1024.0 * 1024.0), .digits = 1};
        }

        // FormatMebibytes と同じ文字を、文字列を作らずに書く。
        void SetMebibytes(DebugValueWriter& writer, std::string_view widget_id, uint64_t bytes)
        {
            writer.SetFormat(widget_id, MEBIBYTES_FORMAT, ToMebibytes(bytes));
        }
    }

    std::string FormatMebibytes(uint64_t bytes)
    {
        return std::format(MEBIBYTES_FORMAT, ToMebibytes(bytes));
    }
}

namespace
{
    class MemoryPanel final : public SDEngine::IDebugPanel
    {
      public:
        void Describe(SDEngine::DebugPanelBuilder& builder) override
        {
            builder.SetName("Memory");
            builder.AddReadOnlyValue("local_usage", "string", {.tooltip = "ローカル（VRAM）の使用量"});
            builder.AddReadOnlyValue("local_budget", "string", {.tooltip = "ローカル（VRAM）の予算"});
            builder.AddReadOnlyValue("non_local_usage", "string",
                                     {.tooltip = "ローカルでない（システムメモリ）の使用量"});
            builder.AddReadOnlyValue("non_local_budget", "string",
                                     {.tooltip = "ローカルでない（システムメモリ）の予算"});
            builder.AddReadOnlyValue("aliasing_savings", "string",
                                     {.tooltip = "エイリアスで減ったトランジェントリソースのメモリ"});
        }

        void WriteValues(SDEngine::DebugValueWriter& writer) override
        {
            using SDEngine::RenderGraph::SetMebibytes;
            if (SDEngine::RenderGraph::source_device != nullptr)
            {
                const auto stats =
                    SDEngine::RenderHardwareInterface::GetGpuMemoryStats(*SDEngine::RenderGraph::source_device);
                SetMebibytes(writer, "local_usage", stats.local.usage_bytes);
                SetMebibytes(writer, "local_budget", stats.local.budget_bytes);
                SetMebibytes(writer, "non_local_usage", stats.non_local.usage_bytes);
                SetMebibytes(writer, "non_local_budget", stats.non_local.budget_bytes);
            }
            if (SDEngine::RenderGraph::source_pool != nullptr)
            {
                SetMebibytes(writer, "aliasing_savings", SDEngine::RenderGraph::source_pool->GetAliasingSavingsBytes());
            }
        }
    };

    SDENGINE_DEBUG_PANEL(MemoryPanel);
}
