#pragma once

#include <span>
#include <cstdint>
#include <memory>
#include <vector>

#include <wrl/client.h>

#include "Core/Result.h"
#include "RenderHardwareInterface/DescriptorIndexAllocator.h"
#include "RenderHardwareInterface/Format.h"
#include "RenderHardwareInterface/MemoryAllocator.h"

struct ID3D12Resource;
struct ID3D12DescriptorHeap;
struct D3D12_CPU_DESCRIPTOR_HANDLE;

namespace SDEngine::RenderHardwareInterface
{
    class Device;
    class DescriptorHeap;

    struct TextureDesc
    {
        uint32_t width = 0;
        uint32_t height = 0;
        // ミップの段の数（最も大きい段を含む）。
        uint32_t mip_levels = 1;
        Format format = Format::Rgba8Unorm;
    };

    // 1 つのサブリソース（ミップの 1 段）を、アップロードの場所へ置く並び方。
    struct SubresourceFootprint
    {
        // CopyableFootprints の置き場の先頭からのオフセット。
        uint64_t offset = 0;
        uint32_t width = 0;
        uint32_t height = 0;
        // 行の間隔（256 バイトの境目にそろう）。
        uint32_t row_pitch = 0;
        uint32_t row_count = 0;
        // 1 行の中の、画素の入るバイト数。
        uint64_t row_bytes = 0;
    };

    // サブリソースは、ミップの段の順（添字がサブリソースの番号）。
    struct CopyableFootprints
    {
        std::vector<SubresourceFootprint> subresources;
        // 置き場の大きさ。置き場の先頭は、テクスチャの置き場の揃え（512 バイト）にそろえる。
        uint64_t total_bytes = 0;
    };

    // リソースの今の状態を持つのは、CommandList が自動で遷移させるため。
    // RTV は 1 枚ごとに小さなヒープを持つ。デスクリプタの共有はフレーム・イン・フライトで作る。
    class Texture
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<Texture>> CreateRenderTarget(Device& device, uint32_t width,
                                                                                 uint32_t height, Format format,
                                                                                 std::span<const float, 4> clear_color);

        // state は resource の今の状態（D3D12_RESOURCE_STATES）。
        [[nodiscard]] static Result<std::unique_ptr<Texture>> WrapRenderTarget(
            Device& device, Microsoft::WRL::ComPtr<ID3D12Resource> resource, Format format, uint32_t state);

        // CreatePlacedRenderTarget で置くときの、メモリの大きさと揃え。
        [[nodiscard]] static ResourceAllocationInfo GetRenderTargetAllocationInfo(Device& device, uint32_t width,
                                                                                  uint32_t height, Format format);

        // heap（MemoryAllocator::AllocateHeapMemory の RenderTargetAndDepthTextures）の offset バイトの所に、
        // CreateRenderTarget と同じ描画先を置く。中身は未定義なので、最初に使う前にクリアか破棄で決める。
        // heap は、返した Texture より長く生きる。
        [[nodiscard]] static Result<std::unique_ptr<Texture>> CreatePlacedRenderTarget(
            Device& device, const MemoryAllocation& heap, uint64_t offset, uint32_t width, uint32_t height,
            Format format, std::span<const float, 4> clear_color);

        // 深度とステンシルのテクスチャ（D32_FLOAT_S8X24_UINT）と DSV。Reverse-Zなので、
        // クリアは深度 0、ステンシル 0。比較は GREATER（PSO 側）。シェーダからは読めない（SRV は作れない）。
        [[nodiscard]] static Result<std::unique_ptr<Texture>> CreateDepthStencil(Device& device, uint32_t width,
                                                                                 uint32_t height);

        // 影の深度のテクスチャ（D32_FLOAT の 2D 配列）。array_size 枚のスライスごとに DSV を持ち、SRV は
        // CreateSrv が配列全体（array_size が 1 のときは普通の 2D）を R32_FLOAT で作る。Reverse-Z なので、クリアは深度
        // 0、比較は GREATER。
        [[nodiscard]] static Result<std::unique_ptr<Texture>> CreateShadowMap(Device& device, uint32_t width,
                                                                              uint32_t height, uint32_t array_size);

        // シェーダから読むテクスチャの GPU のリソースを、コピー先の状態で作るだけ（中身は送らない）。
        // 送るのは RenderPipeline の TextureUploader。
        [[nodiscard]] static Result<std::unique_ptr<Texture>> Create(Device& device, const TextureDesc& desc);

        // 3D テクスチャ（Color Grading LUT 用）。ミップは 1 段。allow_unordered_access のときだけ CreateUav
        // を呼べる。
        [[nodiscard]] static Result<std::unique_ptr<Texture>> Create3D(Device& device, uint32_t width, uint32_t height,
                                                                       uint32_t depth, Format format,
                                                                       bool allow_unordered_access);
        // compute が UAV で書き、ほかのパスが SRV で読む 2D テクスチャ（ミップ 1 段）。CreateUav と CreateSrv
        // を呼べる。
        [[nodiscard]] static Result<std::unique_ptr<Texture>> CreateStorage2D(Device& device, uint32_t width,
                                                                              uint32_t height, Format format);

        ~Texture();
        Texture(const Texture&) = delete;
        Texture& operator=(const Texture&) = delete;

        [[nodiscard]] uint32_t GetWidth() const noexcept;
        [[nodiscard]] uint32_t GetHeight() const noexcept;
        // 3D テクスチャの奥行き。2D は 1。
        [[nodiscard]] uint32_t GetDepth() const noexcept;
        [[nodiscard]] Format GetFormat() const noexcept;
        [[nodiscard]] uint32_t GetMipLevels() const noexcept;
        [[nodiscard]] ID3D12Resource* GetResource() const noexcept;
        [[nodiscard]] D3D12_CPU_DESCRIPTOR_HANDLE GetRtv() const noexcept;
        // CreateDepthStencil で作ったものだけ。
        [[nodiscard]] D3D12_CPU_DESCRIPTOR_HANDLE GetDsv() const noexcept;
        // CreateShadowMap で作ったものの、slice 枚目の DSV。
        [[nodiscard]] D3D12_CPU_DESCRIPTOR_HANDLE GetDsv(uint32_t slice) const noexcept;
        [[nodiscard]] uint32_t GetArraySize() const noexcept;

        // 今の状態（D3D12_RESOURCE_STATES）。公開ヘッダに d3d12.h を出さないため整数で持つ。
        [[nodiscard]] uint32_t GetState() const noexcept;
        void SetState(uint32_t new_state) noexcept;
        // Enhanced Barriers のときの今の Layout（D3D12_BARRIER_LAYOUT の値）。状態と並べて持つ。
        [[nodiscard]] uint32_t GetLayout() const noexcept;
        void SetLayout(uint32_t new_layout) noexcept;

        // SRV を作り、heap から番号を 1 つ割り当てる。番号を heap へ返すのは、GPU の完了を知っている持ち主。
        [[nodiscard]] Result<void> CreateSrv(DescriptorHeap& heap);
        // CreateSrv を呼んだあとだけ呼べる。深度のテクスチャでは、CreateDepthSrv の深度の番号。
        [[nodiscard]] DescriptorIndex GetSrvIndex() const noexcept;
        // CreateDepthStencil で作ったものだけ。深度の面（R32_FLOAT）と、ステンシルの面（R8_UINT。G チャンネル）の
        // SRV を 1 組作る。Deferred Lighting が、世界座標の復元と、トゥーンの画素の判定に使う。
        // 番号を heap へ返すのは、GPU の完了を知っている持ち主（CreateSrv と同じ）。
        [[nodiscard]] Result<void> CreateDepthSrv(DescriptorHeap& heap);
        [[nodiscard]] bool HasSrv() const noexcept;
        // Create3D で allow_unordered_access にしたものと、CreateStorage2D のものだけ。UAV の番号を heap から 1
        // つ割り当てる（Buffer::CreateUav と同じ）。
        [[nodiscard]] Result<void> CreateUav(DescriptorHeap& heap);
        // CreateUav を呼んだあとだけ呼べる。
        [[nodiscard]] DescriptorIndex GetUavIndex() const noexcept;
        // CreateDepthSrv を呼んだあとだけ呼べる。
        [[nodiscard]] DescriptorIndex GetStencilSrvIndex() const noexcept;

        // 全ミップのコピーの並びと、置き場の大きさ。
        [[nodiscard]] CopyableFootprints GetCopyableFootprints() const;

      private:
        Texture() = default;

        [[nodiscard]] Result<void> CreateRtv(Device& device);

        // resource より後に壊す。スワップチェーンのバッファを包んだものは空。
        MemoryAllocation allocation;
        Microsoft::WRL::ComPtr<ID3D12Resource> resource;
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtv_heap;
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> dsv_heap;
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t mip_levels = 1;
        uint32_t array_size = 1;
        uint32_t depth = 1;
        uint32_t dsv_increment = 0;
        // CreateShadowMap で作ったか（SRV の形式が R32_FLOAT になる）。
        bool is_shadow_map = false;
        Format format = Format::Rgba8Unorm;
        uint32_t state = 0;
        uint32_t layout = 0;
        DescriptorIndex srv_index = 0;
        DescriptorIndex stencil_srv_index = 0;
        bool has_srv = false;
        DescriptorIndex uav_index = 0;
        bool has_uav = false;
        bool allow_unordered_access = false;
    };
}
