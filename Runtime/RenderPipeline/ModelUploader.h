#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "Asset/ModelData.h"
#include "Core/Math.h"
#include "Core/Result.h"
#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/DescriptorIndexAllocator.h"
#include "RenderPipeline/TextureUploader.h"
#include "RenderPipeline/Toon/MToonMaterialGpu.h"

namespace SDEngine::RenderHardwareInterface
{
    class DescriptorHeap;
    class Device;
    class FrameResources;
}

namespace SDEngine::RenderPipeline
{
    // GPU に載せた 1 つのプリミティブ。頂点（Asset::Vertex の並び、32 バイト）とインデックス（uint32）は、
    // bindless のバイトアドレスバッファ（SRV の番号をシェーダへ渡す）。
    struct GpuPrimitive
    {
        std::unique_ptr<RenderHardwareInterface::Buffer> vertices;
        std::unique_ptr<RenderHardwareInterface::Buffer> indices;
        // スキニング用の JOINTS / WEIGHTS（Asset::SkinVertex の並び、24
        // バイト。頂点と同じ順）。スキンの無いプリミティブは null。
        std::unique_ptr<RenderHardwareInterface::Buffer> skin;
        uint32_t vertex_count = 0;
        uint32_t index_count = 0;
        // GpuModel::materials の番号。マテリアルの無いプリミティブは、最後の既定のマテリアル。
        uint32_t material = 0;
        // GPU に載せるたびに変わる番号。0 は、アップローダを通さずに作った物。モデルを解放して載せ直すと、
        // バッファのアドレスが同じになることがある。BLAS と変形後の頂点を持つ側は、この番号も比べる。
        uint64_t upload_id = 0;
    };

    struct GpuMesh
    {
        std::vector<GpuPrimitive> primitives;
    };

    struct GpuMaterial
    {
        Float4 base_color_factor = {1, 1, 1, 1};
        // GpuModel::textures の番号（0 は 1 x 1 の白）。
        uint32_t texture = 0;
        bool double_sided = false;
    };

    // メッシュを指すノードの 1 つ分の描画。
    struct GpuDraw
    {
        Matrix4x4 world;
        uint32_t mesh = 0;
    };

    // GPU に載せたモデル。捨てるときは ModelUploader::Release に渡す（GPU が使い終えるまで待って解放するため）。
    struct GpuModel
    {
        std::vector<GpuMesh> meshes;
        // 最後の 1 つは、マテリアルの無いプリミティブ用の既定（白）。
        std::vector<GpuMaterial> materials;
        // 0 番は 1 x 1 の白。
        std::vector<GpuTexture> textures;
        std::vector<GpuDraw> draws;
        // MToon のマテリアル（.vrm のとき。ModelData::materials と同じ並び）。
        std::vector<MToonMaterialGpu> mtoon_materials;
        Bounds bounds;
    };

    // Asset::ModelData（CPU のデータ）を GPU に載せ、使い終えたものを解放する。
    // 呼ぶのは、コマンドを記録するスレッド 1 本だけ。Upload は FrameResources::BeginFrame と EndFrame のあいだに呼ぶ。
    // 頂点とインデックスは DEFAULT ヒープのバッファ（Buffer::Create）に作り、アップロードのリングか、
    // その場で作る一時的なバッファから写す。リングは、このフレームでこの Upload が使った量が
    // リングの 1/4 を超えない間だけ使い、超えたら一時的なバッファにする（モデル 1 つを 1 フレームで送ってもリングを
    // 使い切らない）。一時的なバッファは、そのフレームの GPU の完了のあとに Collect が解放する。
    // テクスチャは Asset::ImportTexture（sRGB）で読み、TextureUploader で、いつも一時的なバッファから送る。
    // device、heap、frames、textures より先に壊す。
    class ModelUploader
    {
      public:
        ModelUploader(RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
                      RenderHardwareInterface::FrameResources& frames, TextureUploader& textures);
        ~ModelUploader();
        ModelUploader(const ModelUploader&) = delete;
        ModelUploader& operator=(const ModelUploader&) = delete;

        // テクスチャのパスが読めないときは、そのときの HRESULT で失敗する（途中まで載せたものは解放の列に入れる）。
        // mtoon が空でなければ、MToon のマテリアル（ModelData::materials と同じ並び）のテクスチャも載せ、
        // GpuModel::mtoon_materials を作る。
        [[nodiscard]] Result<GpuModel> Upload(const Asset::ModelData& model,
                                              std::span<const Asset::MToonMaterialDesc> mtoon = {});

        // model を、今のフレームの GPU の完了まで待つ列に入れる。解放は Collect。
        void Release(GpuModel&& model);

        // 毎フレームの BeginFrame のあとに呼ぶ（TextureUploader::Collect と同じ時機）。
        void Collect();

        // 解放を待っているバッファの数。
        [[nodiscard]] uint32_t GetPendingReleaseCount() const noexcept;
        // 写し終えるまで残している、一時的な送り元のバッファの数。
        [[nodiscard]] uint32_t GetTemporaryBufferCount() const noexcept;
        // これまでに送ったバッファのうち、リングを使ったものと、一時的なバッファを使ったものの数。
        [[nodiscard]] uint32_t GetRingUploadCount() const noexcept;
        [[nodiscard]] uint32_t GetTemporaryUploadCount() const noexcept;

      private:
        // 資源を 1 つずつ送るために、CreateBuffer と ReleaseBuffer を使う。
        friend class ModelUploadJob;

        struct PendingBuffer
        {
            std::unique_ptr<RenderHardwareInterface::Buffer> buffer;
            RenderHardwareInterface::DescriptorIndex srv_index = 0;
            uint64_t fence_value = 0;
        };

        struct TemporarySource
        {
            std::unique_ptr<RenderHardwareInterface::Buffer> buffer;
            uint64_t fence_value = 0;
        };

        void ReleaseBuffer(std::unique_ptr<RenderHardwareInterface::Buffer> buffer);
        [[nodiscard]] Result<std::unique_ptr<RenderHardwareInterface::Buffer>> CreateBuffer(const void* data,
                                                                                            uint64_t size_bytes);

        RenderHardwareInterface::Device& device;
        RenderHardwareInterface::DescriptorHeap& heap;
        RenderHardwareInterface::FrameResources& frames;
        TextureUploader& texture_uploader;
        std::vector<PendingBuffer> pending_buffers;
        std::vector<TemporarySource> temporary_sources;
        // 今のフレームで、リングから取った量（フレームが変わったら 0 に戻す）。
        uint64_t ring_bytes_in_frame = 0;
        uint64_t ring_budget_fence_value = 0;
        uint32_t ring_upload_count = 0;
        uint32_t temporary_upload_count = 0;
    };
}
