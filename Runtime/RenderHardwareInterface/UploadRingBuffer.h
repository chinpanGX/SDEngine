#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

#include "Core/Result.h"
#include "RenderHardwareInterface/DescriptorIndexAllocator.h"
#include "RenderHardwareInterface/MemoryAllocator.h"
#include "RenderHardwareInterface/RingAllocator.h"

struct ID3D12Resource;

namespace SDEngine::RenderHardwareInterface
{
    class DescriptorHeap;
    class Device;
    class Fence;

    struct UploadAllocation
    {
        // CPU が書く先。GPU がこのフレームを終えるまで、リングは同じ範囲を渡さない。
        std::span<std::byte> data;
        // D3D12_GPU_VIRTUAL_ADDRESS。
        uint64_t gpu_address = 0;
        // バッファの先頭からのオフセット。
        uint64_t offset = 0;
    };

    // 起動時に 1 回作り、ずっと Map したままにするアップロード用のバッファ。フレームで共有する 1 本で、
    // フレームごとの範囲をフェンスで返す（D-ENG-68）。Device より先に壊す。
    class UploadRingBuffer
    {
      public:
        static constexpr uint64_t DEFAULT_SIZE = 32ull * 1024 * 1024;

        // size は、テストが小さなリングで確かめるために変えられる。
        [[nodiscard]] static Result<std::unique_ptr<UploadRingBuffer>> Create(Device& device,
                                                                              uint64_t size = DEFAULT_SIZE);

        ~UploadRingBuffer();
        UploadRingBuffer(const UploadRingBuffer&) = delete;
        UploadRingBuffer& operator=(const UploadRingBuffer&) = delete;

        // 前のフレームが使っている範囲のせいで空きが足りないときは、いちばん古いフレームのフェンスを待ち、その範囲を返して
        // から取り直す（Fence-Based Resource Management と同じ）。待ったあとも足りないとき、つまり今のフレームだけで
        // 使う量がリングの大きさを超えたときは、プログラムのバグとして Check で止める（D-ENG-68）。
        [[nodiscard]] Result<UploadAllocation> Allocate(uint64_t size, uint64_t alignment = 256);

        // 今のフレームの範囲を締める。fence_value は、そのフレームのあとに出した信号の値。
        void Retire(uint64_t fence_value);
        // GPU が過ぎた信号の値までの範囲を返す。
        void Reclaim(uint64_t completed_fence_value);

        // リング全体を指すバイトアドレスバッファの SRV を、1 回だけ作る（2 回目からは同じ番号を返す）。シェーダは
        // ResourceDescriptorHeap[番号] を、Allocate が返した offset から読む（フレームごとの定数。D-ENG-09）。
        // 番号はリングと同じ寿命で、返さない（リングは起動から終了まで 1 本）。heap
        // は、リングより長く生きるものを渡す。
        [[nodiscard]] Result<DescriptorIndex> GetOrCreateSrv(DescriptorHeap& heap);

        [[nodiscard]] ID3D12Resource* GetResource() const noexcept;
        [[nodiscard]] uint64_t GetSize() const noexcept;

      private:
        UploadRingBuffer(Fence& frame_fence, uint64_t size);

        Fence& fence;
        MemoryAllocation allocation;
        std::byte* mapped = nullptr;
        RingAllocator ring;
        DescriptorIndex srv_index = 0;
        bool has_srv = false;
    };
}
