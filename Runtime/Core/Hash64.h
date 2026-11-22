#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace SDEngine
{
    // splitmix64 の終端。digest と型情報のハッシュに使う（21_通信と同期 3.4 節の digest、N-21-03、X-17）。
    [[nodiscard]] uint64_t Mix64(uint64_t value) noexcept;

    // FNV-1a 64 を 1 バイトずつ回し、最後に Mix64 を掛ける。C# 側も同じ定義で書き、
    // 共有のテスト用データ（Tests/Data/Protocol/hash64_vectors.json）で結果の一致を確かめる。
    [[nodiscard]] uint64_t Hash64(std::span<const std::byte> bytes) noexcept;
    [[nodiscard]] uint64_t Hash64(std::string_view text) noexcept;

    // 小文字の 16 進数 16 桁。schemaHash と protocolHash の書き方。
    [[nodiscard]] std::string FormatHash(uint64_t hash);
}
