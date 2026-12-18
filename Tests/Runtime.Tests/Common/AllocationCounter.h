#pragma once

#include <cstdint>

namespace SDEngine::Tests
{
    // 今のスレッドの確保の回数（Runtime.exe の --count-allocations と同じ考え方。定常状態で確保しないことを、
    // テストで確かめるため）。テストの exe の operator new と、エンジンの DLL の operator new の両方を数える。
    // ほかのスレッドの確保は数えない。
    [[nodiscard]] uint64_t GetThreadAllocationCount() noexcept;
}
