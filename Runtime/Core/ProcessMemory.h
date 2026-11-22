#pragma once

#include <cstdint>

namespace SDEngine
{
    // プロセスのプライベートバイト数（コミット済みで、ほかのプロセスと共有しないメモリ）。取れなければ 0。
    [[nodiscard]] uint64_t GetPrivateBytes() noexcept;
}
