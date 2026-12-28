#include "pch.h"

#include "Physics/JoltRuntime.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <format>
#include <new>
#include <string_view>

#include "Core/Assert.h"
#include "Core/Log.h"

#pragma warning(push, 0)
#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/IssueReporting.h>
#include <Jolt/Core/Memory.h>
#include <Jolt/RegisterTypes.h>
#pragma warning(pop)

namespace SDEngine::Physics
{
    namespace
    {
        // null でないあいだは、このスレッドが Step の中にいる。
        thread_local StepAllocationCache* active_step_cache = nullptr;

        void* AllocateBlock(size_t size)
        {
            if (active_step_cache != nullptr)
            {
                return active_step_cache->Allocate(size);
            }
            return ::operator new(size);
        }

        void FreeBlock(void* block)
        {
            if (block == nullptr)
            {
                return;
            }
            if (active_step_cache != nullptr && active_step_cache->Free(block))
            {
                return;
            }
            ::operator delete(block);
        }

        void* ReallocateBlock(void* block, size_t old_size, size_t new_size)
        {
            void* const new_block = AllocateBlock(new_size);
            if (block != nullptr)
            {
                std::memcpy(new_block, block, std::min(old_size, new_size));
                FreeBlock(block);
            }
            return new_block;
        }

        void* AlignedAllocateBlock(size_t size, size_t alignment)
        {
            return ::operator new(size, std::align_val_t{alignment});
        }

        void AlignedFreeBlock(void* block)
        {
            // 整列の無い operator delete に渡すと、整列して取った領域を std::free に渡すことになり、ヒープが壊れる。
            // Jolt は整列の値を渡してこないので、いつも 16 を渡す。置き換えた operator delete は、この値を使わない。
            ::operator delete(block, std::align_val_t{16});
        }

        void TraceMessage(const char* format, ...)
        {
            char buffer[1024];
            va_list arguments;
            va_start(arguments, format);
            std::vsnprintf(buffer, sizeof(buffer), format, arguments);
            va_end(arguments);
            LogInfo("Physics", buffer);
        }

#ifdef JPH_ENABLE_ASSERTS
        bool ReportAssertFailed(const char* expression, const char* message, const char* file, JPH::uint line)
        {
            // 接触の上限は、Step が戻り値で受けてログに出す。ここで止めると、上限を超えただけで落ちる。
            if (std::string_view(expression) == "errors == EPhysicsUpdateError::None")
            {
                return false;
            }
            LogError("Physics", std::format("Jolt assert: {} {} ({}:{})", expression, message != nullptr ? message : "",
                                            file, line));
            return true;
        }
#endif
    }

    void InitializeJolt()
    {
        static const bool is_initialized = [] {
            JPH::Allocate = AllocateBlock;
            JPH::Reallocate = ReallocateBlock;
            JPH::Free = FreeBlock;
            JPH::AlignedAllocate = AlignedAllocateBlock;
            JPH::AlignedFree = AlignedFreeBlock;
            // Jolt の既定の Trace は、Debug で止まる。
            JPH::Trace = TraceMessage;
            JPH_IF_ENABLE_ASSERTS(JPH::AssertFailed = ReportAssertFailed;)
            // プロセスの終わりまで使うので、解放しない。
            JPH::Factory::sInstance = new JPH::Factory();
            JPH::RegisterTypes();
            return true;
        }();
        static_cast<void>(is_initialized);
    }

    StepAllocationCache::~StepAllocationCache()
    {
        for (Slot& slot : this->slots)
        {
            ::operator delete(slot.block);
        }
    }

    void StepAllocationCache::Reserve(uint64_t size)
    {
        for (uint32_t index = 0; index < RESERVED_SLOT_COUNT; ++index)
        {
            Slot& slot = this->slots[index];
            Check(!slot.is_used, "the step allocation cache must be reserved outside a step");
            ::operator delete(slot.block);
            slot = Slot{::operator new(size), size, false};
        }
    }

    void* StepAllocationCache::Allocate(uint64_t size)
    {
        for (Slot& slot : this->slots)
        {
            if (!slot.is_used && slot.block != nullptr && slot.size >= size)
            {
                slot.is_used = true;
                return slot.block;
            }
        }
        void* const block = ::operator new(size);
        // いちばん小さい空きに入れる。先に取っておいた大きい塊を、小さい塊で追い出さないため。
        Slot* smallest = nullptr;
        for (Slot& slot : this->slots)
        {
            if (!slot.is_used && (smallest == nullptr || slot.size < smallest->size))
            {
                smallest = &slot;
            }
        }
        if (smallest != nullptr)
        {
            ::operator delete(smallest->block);
            *smallest = Slot{block, size, true};
        }
        return block;
    }

    bool StepAllocationCache::Free(void* block)
    {
        for (Slot& slot : this->slots)
        {
            if (slot.is_used && slot.block == block)
            {
                slot.is_used = false;
                return true;
            }
        }
        return false;
    }

    void StepAllocationCache::DetachUsed()
    {
        for (Slot& slot : this->slots)
        {
            if (slot.is_used)
            {
                slot = Slot{};
            }
        }
    }

    StepAllocationScope::StepAllocationScope(StepAllocationCache& cache) : cache(cache)
    {
        active_step_cache = &cache;
    }

    StepAllocationScope::~StepAllocationScope()
    {
        active_step_cache = nullptr;
        this->cache.DetachUsed();
    }
}
