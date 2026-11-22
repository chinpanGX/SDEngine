#pragma once

#include <array>
#include <cstdint>
#include <memory>

#include <wrl/client.h>

#include "Core/Result.h"

struct IDXGISwapChain3;
struct HWND__;

namespace SDEngine::RenderHardwareInterface
{
    class Device;
    class Texture;

    class SwapChain
    {
      public:
        static constexpr uint32_t BUFFER_COUNT = 2;

        [[nodiscard]] static Result<std::unique_ptr<SwapChain>> Create(Device& device, HWND__* window, uint32_t width,
                                                                       uint32_t height);

        ~SwapChain();
        SwapChain(const SwapChain&) = delete;
        SwapChain& operator=(const SwapChain&) = delete;

        // Present の前に、Present の状態へ遷移させておく。
        [[nodiscard]] Texture& GetCurrentBackBuffer() noexcept;
        // 垂直同期を待つ。
        [[nodiscard]] Result<void> Present();

      private:
        SwapChain() = default;

        Microsoft::WRL::ComPtr<IDXGISwapChain3> swap_chain;
        std::array<std::unique_ptr<Texture>, BUFFER_COUNT> back_buffers;
    };
}
