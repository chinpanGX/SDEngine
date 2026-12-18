#include <cstdlib>
#include <new>

#include <malloc.h>

#include "Core/AllocationCounting.h"

// 毎フレームのヒープ確保を数えるため（NFR-11）、グローバルの operator new を置き換える。
// 置き換えは、モジュール（exe と DLL）ごとに効く。そのため、このファイルを Runtime.exe と SDEngine.dll の両方に入れる。
// 数は、どちらからも SDEngine.dll の中の 1 つのカウンタに入る。
// 静的ライブラリに置くと、テストの exe の置き換え（Tests/Runtime.Tests/Common/AllocationCounter.cpp）と重なる。
// 数える区間（--count-allocations）の外では、RecordAllocation は何もしない。
// スレッドごとの数（RecordThreadAllocation）は、テストが見る。テストの exe は、DLL の中の確保をこの数で知る。

namespace
{
    // 確保に失敗したら、標準の operator new と同じく new_handler を呼んでやり直す（D-ENG-49 のメモリ不足の処理）。
    template <typename AllocateFunction> void* AllocateOrThrow(AllocateFunction allocate)
    {
        SDEngine::AllocationCounting::RecordThreadAllocation();
        SDEngine::AllocationCounting::RecordAllocation();
        for (;;)
        {
            if (void* memory = allocate())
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

    template <typename AllocateFunction> void* AllocateOrNull(AllocateFunction allocate) noexcept
    {
        try
        {
            return AllocateOrThrow(allocate);
        }
        catch (...)
        {
            return nullptr;
        }
    }

    auto Plain(std::size_t size)
    {
        return [size] { return std::malloc(size == 0 ? 1 : size); };
    }

    auto Aligned(std::size_t size, std::align_val_t alignment)
    {
        return [size, alignment] { return _aligned_malloc(size == 0 ? 1 : size, static_cast<std::size_t>(alignment)); };
    }
}

void* operator new(std::size_t size)
{
    return AllocateOrThrow(Plain(size));
}

void* operator new[](std::size_t size)
{
    return AllocateOrThrow(Plain(size));
}

void* operator new(std::size_t size, std::align_val_t alignment)
{
    return AllocateOrThrow(Aligned(size, alignment));
}

void* operator new[](std::size_t size, std::align_val_t alignment)
{
    return AllocateOrThrow(Aligned(size, alignment));
}

void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    return AllocateOrNull(Plain(size));
}

void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
    return AllocateOrNull(Plain(size));
}

void* operator new(std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    return AllocateOrNull(Aligned(size, alignment));
}

void* operator new[](std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    return AllocateOrNull(Aligned(size, alignment));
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

void operator delete(void* memory, const std::nothrow_t&) noexcept
{
    std::free(memory);
}

void operator delete[](void* memory, const std::nothrow_t&) noexcept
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

void operator delete(void* memory, std::align_val_t, const std::nothrow_t&) noexcept
{
    _aligned_free(memory);
}

void operator delete[](void* memory, std::align_val_t, const std::nothrow_t&) noexcept
{
    _aligned_free(memory);
}
