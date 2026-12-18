#include "Common/AllocationCounter.h"

#include <cstdlib>
#include <new>

#include <malloc.h>

#include "Core/AllocationCounting.h"

namespace
{
    // 数は、エンジンの DLL の中の 1 つのカウンタに入れる。DLL の operator new も同じカウンタを進めるので、
    // エンジンの中の確保も、テストの exe の中の確保も、同じ数に入る。
    void CountAllocation() noexcept
    {
        SDEngine::AllocationCounting::RecordThreadAllocation();
    }

    void* AllocateOrThrow(std::size_t size)
    {
        CountAllocation();
        for (;;)
        {
            if (void* memory = std::malloc(size == 0 ? 1 : size))
            {
                return memory;
            }
            const std::new_handler handler = std::get_new_handler();
            if (handler == nullptr)
            {
                throw std::bad_alloc();
            }
            handler();
        }
    }

    void* AllocateAlignedOrThrow(std::size_t size, std::align_val_t alignment)
    {
        CountAllocation();
        for (;;)
        {
            if (void* memory = _aligned_malloc(size == 0 ? 1 : size, static_cast<std::size_t>(alignment)))
            {
                return memory;
            }
            const std::new_handler handler = std::get_new_handler();
            if (handler == nullptr)
            {
                throw std::bad_alloc();
            }
            handler();
        }
    }
}

namespace SDEngine::Tests
{
    uint64_t GetThreadAllocationCount() noexcept
    {
        return AllocationCounting::GetThreadAllocationCount();
    }
}

// 確保に失敗したときの呼び出し履歴に operator new の枠が残ることを、CoreThreadTests が確かめる。
// Release の最適化で、枠が消えないようにする。
#pragma optimize("", off)

// 確保の回数を数えるため、グローバルの operator new を差し替える。Windows の CRT は、メモリの出どころを
// 区別しないので、削除側も同じファイルで揃える。
void* operator new(std::size_t size)
{
    return AllocateOrThrow(size);
}

void* operator new[](std::size_t size)
{
    return AllocateOrThrow(size);
}

void* operator new(std::size_t size, std::align_val_t alignment)
{
    return AllocateAlignedOrThrow(size, alignment);
}

void* operator new[](std::size_t size, std::align_val_t alignment)
{
    return AllocateAlignedOrThrow(size, alignment);
}

void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    CountAllocation();
    return std::malloc(size == 0 ? 1 : size);
}

void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
    CountAllocation();
    return std::malloc(size == 0 ? 1 : size);
}

void operator delete(void* memory) noexcept
{
    std::free(memory);
}

void operator delete[](void* memory) noexcept
{
    std::free(memory);
}

void operator delete(void* memory, std::size_t) noexcept
{
    std::free(memory);
}

void operator delete[](void* memory, std::size_t) noexcept
{
    std::free(memory);
}

void operator delete(void* memory, std::align_val_t) noexcept
{
    _aligned_free(memory);
}

void operator delete[](void* memory, std::align_val_t) noexcept
{
    _aligned_free(memory);
}

void operator delete(void* memory, std::size_t, std::align_val_t) noexcept
{
    _aligned_free(memory);
}

void operator delete[](void* memory, std::size_t, std::align_val_t) noexcept
{
    _aligned_free(memory);
}

void operator delete(void* memory, const std::nothrow_t&) noexcept
{
    std::free(memory);
}

void operator delete[](void* memory, const std::nothrow_t&) noexcept
{
    std::free(memory);
}

#pragma optimize("", on)
