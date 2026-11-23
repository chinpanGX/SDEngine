#include "pch.h"

#include "RenderHardwareInterface/MemoryStats.h"

#include <D3D12MemAlloc.h>

#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/MemoryAllocator.h"

namespace SDEngine::RenderHardwareInterface
{
    GpuMemoryStats GetGpuMemoryStats(Device& device)
    {
        D3D12MA::Budget local = {};
        D3D12MA::Budget non_local = {};
        device.GetMemoryAllocator().GetNativeAllocator().GetBudget(&local, &non_local);
        return {.local = {.usage_bytes = local.UsageBytes, .budget_bytes = local.BudgetBytes},
                .non_local = {.usage_bytes = non_local.UsageBytes, .budget_bytes = non_local.BudgetBytes}};
    }
}
