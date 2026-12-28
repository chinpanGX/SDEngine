#pragma once

#include <array>
#include <atomic>
#include <cstdint>

namespace SDEngine::Audio
{
    // いちばん新しい値を、1 つの書き手から 1 つの読み手へ、どちらも待たずに渡す入れ物。
    // 3 つの入れ物を番号の入れ替えだけで回すので、書き手は読み手が読んでいる入れ物に書かない。
    // 読み手が取りこぼした値は捨てる。列ではないので、あふれない。
    // GetWriteBuffer と Publish は書き手のスレッド、Read は読み手のスレッドだけが呼ぶ。
    template <typename T> class TripleBuffer
    {
      public:
        // 中身は 2 回前に渡した値のまま。書き手は、全部を書き直す。
        [[nodiscard]] T& GetWriteBuffer() noexcept
        {
            return this->buffers[this->write_index];
        }

        void Publish() noexcept
        {
            const uint32_t previous =
                this->middle.exchange(this->write_index | NEW_VALUE_FLAG, std::memory_order_acq_rel);
            this->write_index = previous & INDEX_MASK;
        }

        // 新しい値があれば、それに替える。戻り値は、次に Read を呼ぶまで使える。
        [[nodiscard]] const T& Read() noexcept
        {
            if ((this->middle.load(std::memory_order_acquire) & NEW_VALUE_FLAG) != 0)
            {
                const uint32_t previous = this->middle.exchange(this->read_index, std::memory_order_acq_rel);
                this->read_index = previous & INDEX_MASK;
            }
            return this->buffers[this->read_index];
        }

      private:
        static constexpr uint32_t INDEX_MASK = 3;
        static constexpr uint32_t NEW_VALUE_FLAG = 4;

        std::array<T, 3> buffers{};
        uint32_t write_index = 0;
        uint32_t read_index = 1;
        // どちらも使っていない入れ物の番号と、読み手がまだ取っていない印。
        std::atomic<uint32_t> middle = 2;
    };
}
