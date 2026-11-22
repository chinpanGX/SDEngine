#pragma once

#include <span>
#include <cstdint>
#include <memory>

#include <wrl/client.h>

#include "Core/Result.h"
#include "RenderHardwareInterface/Format.h"
#include "RenderHardwareInterface/MemoryAllocator.h"

struct ID3D12Resource;
struct ID3D12DescriptorHeap;
struct D3D12_CPU_DESCRIPTOR_HANDLE;

namespace SDEngine::RenderHardwareInterface
{
    class Device;

    // リソースの今の状態を持つのは、CommandList が自動で遷移させるため。
    // RTV は 1 枚ごとに小さなヒープを持つ。デスクリプタの共有はフレーム・イン・フライト（FR-RHI-03）で作る。
    class Texture
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<Texture>> CreateRenderTarget(Device& device, uint32_t width,
                                                                                 uint32_t height, Format format,
                                                                                 std::span<const float, 4> clear_color);

        // state は resource の今の状態（D3D12_RESOURCE_STATES）。
        [[nodiscard]] static Result<std::unique_ptr<Texture>> WrapRenderTarget(
            Device& device, Microsoft::WRL::ComPtr<ID3D12Resource> resource, Format format, uint32_t state);

        ~Texture();
        Texture(const Texture&) = delete;
        Texture& operator=(const Texture&) = delete;

        [[nodiscard]] uint32_t GetWidth() const noexcept;
        [[nodiscard]] uint32_t GetHeight() const noexcept;
        [[nodiscard]] Format GetFormat() const noexcept;
        [[nodiscard]] ID3D12Resource* GetResource() const noexcept;
        [[nodiscard]] D3D12_CPU_DESCRIPTOR_HANDLE GetRtv() const noexcept;

        // 今の状態（D3D12_RESOURCE_STATES）。公開ヘッダに d3d12.h を出さないため整数で持つ。
        [[nodiscard]] uint32_t GetState() const noexcept;
        void SetState(uint32_t new_state) noexcept;

      private:
        Texture() = default;

        [[nodiscard]] Result<void> CreateRtv(Device& device);

        // resource より後に壊す。スワップチェーンのバッファを包んだものは空。
        MemoryAllocation allocation;
        Microsoft::WRL::ComPtr<ID3D12Resource> resource;
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtv_heap;
        uint32_t width = 0;
        uint32_t height = 0;
        Format format = Format::Rgba8Unorm;
        uint32_t state = 0;
    };
}
