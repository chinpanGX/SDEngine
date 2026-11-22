#include "pch.h"

#include "Core/ProcessMemory.h"

#include <psapi.h>

// GetProcessMemoryInfo は kernel32 の K32 版に置き換わるので、psapi.lib は要らないが、古い SDK でも通るように指定する。
#pragma comment(lib, "psapi.lib")

namespace SDEngine
{
    uint64_t GetPrivateBytes() noexcept
    {
        PROCESS_MEMORY_COUNTERS_EX counters = {};
        counters.cb = sizeof(counters);
        if (!GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
                                  sizeof(counters)))
        {
            return 0;
        }
        return static_cast<uint64_t>(counters.PrivateUsage);
    }
}
