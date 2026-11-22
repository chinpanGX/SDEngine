#pragma once

#include <cstdint>
#include <memory>

#include <wrl/client.h>

#include "Core/Result.h"

struct ID3D12Device;
struct ID3D12CommandQueue;
struct ID3D12Fence;

namespace SDEngine::RenderHardwareInterface
{
    // 信号の値は 1 から増える。1 つのキューに対して 1 つ作り、同じ時間軸を Device とフレームで共有する。
    // 呼ぶのは、コマンドを記録するスレッド 1 本だけ（D-ENG-09）。
    class Fence
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<Fence>> Create(ID3D12Device& device);

        ~Fence();
        Fence(const Fence&) = delete;
        Fence& operator=(const Fence&) = delete;

        // キューに信号を出し、その値を返す。
        [[nodiscard]] Result<uint64_t> Signal(ID3D12CommandQueue& queue);
        // GPU が value を過ぎるまで待つ。過ぎていれば待たない。
        [[nodiscard]] Result<void> Wait(uint64_t value);
        [[nodiscard]] uint64_t GetCompletedValue() const;

      private:
        Fence() = default;

        Microsoft::WRL::ComPtr<ID3D12Fence> fence;
        uint64_t last_signaled_value = 0;
        // 待つためのイベントは Win32 にしかないので使う（D-ENG-27）。
        void* event = nullptr;
    };
}
