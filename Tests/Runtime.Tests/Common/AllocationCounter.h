#pragma once

#include <cstdint>

namespace SDEngine::Tests
{
    // テストの exe が差し替えた operator new が数える、今のスレッドの確保の回数（Runtime.exe の --count-allocations と
    // 同じ考え方。定常状態で確保しないことを、テストで確かめるため）。ほかのスレッドの確保は数えない。
    [[nodiscard]] uint64_t GetThreadAllocationCount() noexcept;
}
