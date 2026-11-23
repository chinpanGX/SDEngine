#include <D3D12MemAlloc.h>
#include <doctest/doctest.h>

#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/MemoryAllocator.h"
#include "RenderHardwareInterface/MemoryStats.h"

// FR-DBG-05: GPU メモリの使用量と予算が、D3D12MA の統計と一致する。
// テストだけが D3D12MA を直接見る（FR-RHI-03）。パネルが使う GetGpuMemoryStats を通らない値と比べる。
TEST_CASE("GetGpuMemoryStats returns the same usage and budget as D3D12MA")
{
    namespace Rhi = SDEngine::RenderHardwareInterface;
    auto device = Rhi::Device::Create({.enable_debug_layer = true});
    REQUIRE(device.has_value());
    // 使用量を 0 でなくする。
    auto buffer = Rhi::Buffer::Create(**device, {.size_bytes = 4 * 1024 * 1024});
    REQUIRE(buffer.has_value());

    D3D12MA::Budget local = {};
    D3D12MA::Budget non_local = {};
    (*device)->GetMemoryAllocator().GetNativeAllocator().GetBudget(&local, &non_local);
    const Rhi::GpuMemoryStats stats = Rhi::GetGpuMemoryStats(**device);

    CHECK(stats.local.usage_bytes == local.UsageBytes);
    CHECK(stats.local.budget_bytes == local.BudgetBytes);
    CHECK(stats.non_local.usage_bytes == non_local.UsageBytes);
    CHECK(stats.non_local.budget_bytes == non_local.BudgetBytes);
    CHECK(stats.local.usage_bytes > 0);
    CHECK((*device)->GetDebugMessageCount() == 0);
}
