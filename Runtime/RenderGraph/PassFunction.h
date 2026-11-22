#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <new>
#include <type_traits>
#include <utility>

namespace SDEngine::RenderGraph
{
    class RenderGraphContext;

    namespace Detail
    {
        // execute をしまう自前の関数の型（D-ENG-54）。標準の std::move_only_function は、キャプチャが大きいと
        // ヒープを確保しうる。毎フレーム通る処理では確保しない（D-ENG-37）ので、キャプチャを固定の領域に置き、
        // 上限を超えたら static_assert で止める（D-ENG-19 の、自前の型を作ってよい理由）。ムーブだけできる。
        // Argument は、呼ぶときに渡す型（既定は execute に渡す RenderGraphContext）。
        template <uint32_t Capacity, typename Argument = RenderGraphContext> class PassFunction
        {
          public:
            PassFunction() = default;

            template <typename Callable>
                requires(!std::is_same_v<std::remove_cvref_t<Callable>, PassFunction> &&
                         std::invocable<std::remove_cvref_t<Callable>&, Argument&>)
            PassFunction(Callable&& callable)
            {
                this->Assign(std::forward<Callable>(callable));
            }

            PassFunction(PassFunction&& other) noexcept
            {
                this->MoveFrom(other);
            }

            PassFunction& operator=(PassFunction&& other) noexcept
            {
                if (this != &other)
                {
                    this->Reset();
                    this->MoveFrom(other);
                }
                return *this;
            }

            PassFunction(const PassFunction&) = delete;
            PassFunction& operator=(const PassFunction&) = delete;

            ~PassFunction()
            {
                this->Reset();
            }

            // 前の中身を壊して、新しい callable を領域に置く。確保しない。
            template <typename Callable>
                requires std::invocable<std::remove_cvref_t<Callable>&, Argument&>
            void Assign(Callable&& callable)
            {
                using Stored = std::remove_cvref_t<Callable>;
                static_assert(sizeof(Stored) <= Capacity,
                              "PassFunction のキャプチャが上限を超えた。キャプチャを減らすか、Capacity を上げる");
                static_assert(alignof(Stored) <= alignof(std::max_align_t), "PassFunction の領域の揃えを超えた");
                static_assert(std::is_nothrow_move_constructible_v<Stored>,
                              "PassFunction にしまう callable は、例外なしでムーブできる必要がある");
                this->Reset();
                ::new (static_cast<void*>(this->storage)) Stored(std::forward<Callable>(callable));
                this->operations = GetOperations<Stored>();
            }

            void Reset() noexcept
            {
                if (this->operations != nullptr)
                {
                    this->operations->destroy(this->storage);
                    this->operations = nullptr;
                }
            }

            [[nodiscard]] explicit operator bool() const noexcept
            {
                return this->operations != nullptr;
            }

            void operator()(Argument& argument)
            {
                this->operations->invoke(this->storage, argument);
            }

          private:
            struct Operations
            {
                constexpr Operations(void (*invoke_in)(void*, Argument&), void (*relocate_in)(void*, void*) noexcept,
                                     void (*destroy_in)(void*) noexcept) noexcept
                    : invoke(invoke_in), relocate(relocate_in), destroy(destroy_in)
                {
                }

                void (*invoke)(void* storage, Argument& argument);
                void (*relocate)(void* destination, void* source) noexcept;
                void (*destroy)(void* storage) noexcept;
            };

            template <typename Stored> static void InvokeStored(void* storage, Argument& argument)
            {
                (*static_cast<Stored*>(storage))(argument);
            }

            template <typename Stored> static void RelocateStored(void* destination, void* source) noexcept
            {
                ::new (destination) Stored(std::move(*static_cast<Stored*>(source)));
                static_cast<Stored*>(source)->~Stored();
            }

            template <typename Stored> static void DestroyStored(void* storage) noexcept
            {
                static_cast<Stored*>(storage)->~Stored();
            }

            template <typename Stored> static const Operations* GetOperations() noexcept
            {
                static constexpr Operations operations(&InvokeStored<Stored>, &RelocateStored<Stored>,
                                                       &DestroyStored<Stored>);
                return &operations;
            }

            void MoveFrom(PassFunction& other) noexcept
            {
                if (other.operations != nullptr)
                {
                    other.operations->relocate(this->storage, other.storage);
                    this->operations = other.operations;
                    other.operations = nullptr;
                }
            }

            alignas(std::max_align_t) std::byte storage[Capacity] = {};
            const Operations* operations = nullptr;
        };
    }
}
