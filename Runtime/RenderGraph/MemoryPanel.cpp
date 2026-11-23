#include "pch.h"

#include "RenderGraph/MemoryPanel.h"

#include <format>

#include "Core/DebugPanel.h"
#include "RenderGraph/TransientResourcePool.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/MemoryStats.h"

// 「Memory」パネル（FR-DBG-05）。Rendering Debugger の登録の仕組み（FR-DBG-01）に、このファイル 1 つで足す。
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

    std::string FormatMebibytes(uint64_t bytes)
    {
        return std::format("{:.1f} MiB", static_cast<double>(bytes) / (1024.0 * 1024.0));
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
            using SDEngine::RenderGraph::FormatMebibytes;
            if (SDEngine::RenderGraph::source_device != nullptr)
            {
                const auto stats =
                    SDEngine::RenderHardwareInterface::GetGpuMemoryStats(*SDEngine::RenderGraph::source_device);
                writer.Set("local_usage", FormatMebibytes(stats.local.usage_bytes));
                writer.Set("local_budget", FormatMebibytes(stats.local.budget_bytes));
                writer.Set("non_local_usage", FormatMebibytes(stats.non_local.usage_bytes));
                writer.Set("non_local_budget", FormatMebibytes(stats.non_local.budget_bytes));
            }
            if (SDEngine::RenderGraph::source_pool != nullptr)
            {
                writer.Set("aliasing_savings",
                           FormatMebibytes(SDEngine::RenderGraph::source_pool->GetAliasingSavingsBytes()));
            }
        }
    };

    SDENGINE_DEBUG_PANEL(MemoryPanel);
}
