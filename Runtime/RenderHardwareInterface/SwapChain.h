#pragma once

#include <array>
#include <cstdint>
#include <memory>

#include <wrl/client.h>

#include "Core/Result.h"
#include "RenderHardwareInterface/Format.h"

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
        static constexpr Format FORMAT = Format::Rgba8Unorm;

        [[nodiscard]] static Result<std::unique_ptr<SwapChain>> Create(Device& device, HWND__* window, uint32_t width,
                                                                       uint32_t height);

        ~SwapChain();
        SwapChain(const SwapChain&) = delete;
        SwapChain& operator=(const SwapChain&) = delete;

        // Present の前に、Present の状態へ遷移させておく。
        [[nodiscard]] Texture& GetCurrentBackBuffer() noexcept;
        // 垂直同期を待つ。
        [[nodiscard]] Result<void> Present();

        // GPU の完了を待ち、バックバッファを放してから ResizeBuffers し、作り直す（FR-SV-01）。
        // 呼ぶのは、描画のスレッド 1 本だけ。0 の大きさは受けない。
        [[nodiscard]] Result<void> Resize(uint32_t width, uint32_t height);
        [[nodiscard]] uint32_t GetWidth() const noexcept
        {
            return this->width;
        }
        [[nodiscard]] uint32_t GetHeight() const noexcept
        {
            return this->height;
        }

      private:
        SwapChain() = default;

        [[nodiscard]] Result<void> CreateBackBuffers();

        Device* device = nullptr;
        uint32_t width = 0;
        uint32_t height = 0;
        Microsoft::WRL::ComPtr<IDXGISwapChain3> swap_chain;
        std::array<std::unique_ptr<Texture>, BUFFER_COUNT> back_buffers;
    };
}
