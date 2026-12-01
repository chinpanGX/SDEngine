#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "Core/Result.h"
#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/DescriptorIndexAllocator.h"

struct ID3D12GraphicsCommandList4;

namespace SDEngine::RenderHardwareInterface
{
    class Device;
    class DescriptorHeap;

    // BLAS の元になる三角形。頂点の先頭 12 バイトが float3 の位置で、インデックスは uint32_t。
    struct BlasDesc
    {
        const Buffer* vertices = nullptr;
        uint32_t vertex_count = 0;
        uint32_t vertex_stride = 0;
        // 頂点バッファの中の、最初の頂点までのバイト数。
        uint64_t vertex_offset = 0;
        const Buffer* indices = nullptr;
        uint32_t index_count = 0;
        uint64_t index_offset = 0;
        // true なら Any Hit を呼ばずに確定する（影と GI のレイは、すべて不透明として扱う）。
        bool opaque = true;
    };

    // 1 つのメッシュの BLAS。結果とスクラッチのバッファを持つ。作ったあと、CommandList::BuildBottomLevelAS で
    // 1 回構築する。構築を記録した GPU の完了までは、頂点とインデックスのバッファを残す。
    // allow_update で作った BLAS は、頂点の位置が変わったあと、CommandList::UpdateBottomLevelAS で refit できる
    // （FR-GI-06。ジオメトリの数、頂点の数、インデックスは変えない）。
    class BottomLevelAS
    {
      public:
        // 1 つの BLAS に入れるジオメトリの数の上限（構築の入力をスタックに置くため）。
        static constexpr uint32_t MAX_GEOMETRY_COUNT = 64;

        [[nodiscard]] static Result<std::unique_ptr<BottomLevelAS>> Create(Device& device, const BlasDesc& desc);
        // 複数のジオメトリを持つ BLAS（HLSL の GeometryIndex() は geometries の順）。allow_update なら
        // ALLOW_UPDATE | PREFER_FAST_BUILD、そうでなければ PREFER_FAST_TRACE で構築する。
        [[nodiscard]] static Result<std::unique_ptr<BottomLevelAS>> Create(Device& device,
                                                                           std::span<const BlasDesc> geometries,
                                                                           bool allow_update);

        ~BottomLevelAS();
        BottomLevelAS(const BottomLevelAS&) = delete;
        BottomLevelAS& operator=(const BottomLevelAS&) = delete;

        [[nodiscard]] uint64_t GetGpuAddress() const noexcept;
        [[nodiscard]] Buffer& GetResultBuffer() noexcept;
        [[nodiscard]] Buffer& GetScratchBuffer() noexcept;
        // geometry 番目のジオメトリの頂点バッファを差し替える（refit の前。頂点の数と並びは同じ）。
        void SetVertexBuffer(uint32_t geometry, Buffer& vertices);
        // コマンドリストへ構築を記録する（CommandList から呼ぶ）。
        void RecordBuild(ID3D12GraphicsCommandList4& list) const;
        // コマンドリストへ refit（PERFORM_UPDATE。結果のバッファをその場で更新）を記録する（CommandList から呼ぶ）。
        void RecordUpdate(ID3D12GraphicsCommandList4& list) const;

      private:
        BottomLevelAS() = default;

        std::vector<BlasDesc> geometries;
        bool allow_update = false;
        std::unique_ptr<Buffer> result;
        std::unique_ptr<Buffer> scratch;
    };

    // TLAS の 1 つのインスタンス（D3D12_RAYTRACING_INSTANCE_DESC と同じ中身を書く）。
    struct TlasInstance
    {
        // 行優先の 3x4 のワールド行列（列ベクトル。平行移動は右端の列）。
        float transform[3][4] = {};
        // HLSL の InstanceID() になる。24 ビットまで。
        uint32_t instance_id = 0;
        // レイのマスクと AND して 0 なら当たらない。
        uint32_t mask = 0xFF;
        const BottomLevelAS* blas = nullptr;
    };

    // シーン全体の TLAS。インスタンスの表は、フレームごとの slot_count 個の場所を持ち、書き込み中の場所と
    // GPU が読んでいる場所を分ける。結果のバッファは 1 つ（同じフレームの中で構築と使用を順に並べる）。
    class TopLevelAS
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<TopLevelAS>> Create(Device& device, uint32_t max_instances,
                                                                        uint32_t slot_count);

        ~TopLevelAS();
        TopLevelAS(const TopLevelAS&) = delete;
        TopLevelAS& operator=(const TopLevelAS&) = delete;

        // slot の表へ instances を書く（max_instances を超えたら切り捨てる。Check で止める）。
        void SetInstances(uint32_t slot, std::span<const TlasInstance> instances);
        [[nodiscard]] uint32_t GetInstanceCount(uint32_t slot) const noexcept;
        [[nodiscard]] uint32_t GetMaxInstances() const noexcept;

        // TLAS の SRV を作り、heap から番号を 1 つ割り当てる。HLSL からは
        // ResourceDescriptorHeap[番号] を RaytracingAccelerationStructure として読む。
        [[nodiscard]] Result<void> CreateSrv(DescriptorHeap& heap);
        [[nodiscard]] DescriptorIndex GetSrvIndex() const noexcept;

        [[nodiscard]] Buffer& GetResultBuffer() noexcept;
        [[nodiscard]] Buffer& GetScratchBuffer() noexcept;
        // slot の表からの構築を記録する（CommandList から呼ぶ）。
        void RecordBuild(ID3D12GraphicsCommandList4& list, uint32_t slot) const;

      private:
        TopLevelAS() = default;

        uint32_t max_instances = 0;
        uint32_t slot_count = 0;
        std::vector<uint32_t> instance_counts;
        std::unique_ptr<Buffer> instance_buffer;
        std::unique_ptr<Buffer> result;
        std::unique_ptr<Buffer> scratch;
        DescriptorIndex srv_index = 0;
        bool has_srv = false;
    };
}
