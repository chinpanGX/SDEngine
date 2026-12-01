#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

#include "Core/Result.h"
#include "RenderHardwareInterface/DescriptorIndexAllocator.h"
#include "RenderHardwareInterface/MemoryAllocator.h"

struct ID3D12Resource;

namespace SDEngine::RenderHardwareInterface
{
    class Device;
    class DescriptorHeap;

    enum class BufferHeap : uint32_t
    {
        // GPU だけが使う。CPU からは書けない。
        Default,
        // CPU が書き、GPU が読む。Create のときから Map したままにする。
        Upload,
    };

    struct BufferDesc
    {
        uint64_t size_bytes = 0;
        BufferHeap heap = BufferHeap::Default;
        // 0 ならバイトアドレスバッファ。0 でなければ、その大きさの要素を持つ構造化バッファ。
        uint32_t stride = 0;
        // true なら UAV を作れる（Default のバッファだけ。コンピュートが書く）。
        bool allow_unordered_access = false;
        // true なら、DXR の BLAS と TLAS を置くバッファにする（Default で allow_unordered_access が要る。
        // 初めの状態は RAYTRACING_ACCELERATION_STRUCTURE で、この状態のまま使う）。
        bool acceleration_structure = false;
    };

    // MemoryAllocator で確保するバッファ。SRV を作ると、HLSL からは ResourceDescriptorHeap[番号] で読める。
    class Buffer
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<Buffer>> Create(Device& device, const BufferDesc& desc);

        ~Buffer();
        Buffer(const Buffer&) = delete;
        Buffer& operator=(const Buffer&) = delete;

        // SRV を作り、heap から番号を 1 つ割り当てる。番号を heap へ返すのは、GPU の完了を知っている持ち主。
        [[nodiscard]] Result<void> CreateSrv(DescriptorHeap& heap);
        // CreateSrv を呼んだあとだけ呼べる。
        [[nodiscard]] DescriptorIndex GetSrvIndex() const noexcept;

        // UAV を作り、heap から番号を 1 つ割り当てる。BufferDesc::allow_unordered_access が true のときだけ。
        // HLSL からは ResourceDescriptorHeap[番号] で RWStructuredBuffer や RWByteAddressBuffer として使える。
        [[nodiscard]] Result<void> CreateUav(DescriptorHeap& heap);
        // CreateUav を呼んだあとだけ呼べる。
        [[nodiscard]] DescriptorIndex GetUavIndex() const noexcept;

        // アップロード用のバッファだけ。CPU が書く先を返す。
        [[nodiscard]] std::span<std::byte> Map() const noexcept;

        [[nodiscard]] ID3D12Resource* GetResource() const noexcept;
        [[nodiscard]] uint64_t GetSize() const noexcept;
        // バッファの先頭の GPU の仮想アドレス。
        [[nodiscard]] uint64_t GetGpuAddress() const noexcept;
        [[nodiscard]] const BufferDesc& GetDesc() const noexcept;

      private:
        Buffer() = default;

        MemoryAllocation allocation;
        BufferDesc desc;
        std::byte* mapped = nullptr;
        DescriptorIndex srv_index = 0;
        DescriptorIndex uav_index = 0;
        bool has_srv = false;
        bool has_uav = false;
    };
}
