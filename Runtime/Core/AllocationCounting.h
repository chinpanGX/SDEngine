#pragma once

#include <cstddef>
#include <cstdint>
#include <stacktrace>
#include <vector>

// ヒープ確保の回数を数える区間（NFR-11）。Runtime.exe の operator new の置き換えと、ImGui の確保の関数から
// RecordAllocation を呼ぶ。区間の外では何もしないので、--count-allocations の無い実行は呼び出し履歴も取らない。
namespace SDEngine::AllocationCounting
{
    // 残す呼び出し履歴の上限。確保が多い場所でも、結果が読める量に抑えるため。
    constexpr std::size_t MAX_STACKTRACES = 16;

    // 回数と残した呼び出し履歴を空にしてから、数え始める。
    void BeginRegion();
    // 数えるのをやめる。区間の外で呼んでもよい。
    void EndRegion() noexcept;
    [[nodiscard]] bool IsCounting() noexcept;

    // 区間のあいだだけ、回数を 1 増やし、上限まで呼び出し履歴を残す。
    void RecordAllocation() noexcept;

    // 今のスレッドの確保の回数を 1 増やす。区間とは関係なく、いつでも数える。
    // operator new の置き換えは、モジュール（exe と DLL）ごとに別になる。どのモジュールの置き換えからもこれを呼び、
    // 数を 1 つにまとめる。そうしないと、テストの exe は、エンジンの DLL の中の確保を見落とす。
    void RecordThreadAllocation() noexcept;
    // 今のスレッドの確保の回数。ほかのスレッドの確保は入らない。
    [[nodiscard]] uint64_t GetThreadAllocationCount() noexcept;

    // 直近の区間で数えた回数。
    [[nodiscard]] uint64_t GetCount() noexcept;
    // 直近の区間で残した呼び出し履歴を取り出す（取り出したあとは空）。
    [[nodiscard]] std::vector<std::stacktrace> TakeStacktraces();
}
