#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "Asset/TextureImage.h"
#include "Core/Result.h"
#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/DescriptorIndexAllocator.h"
#include "RenderHardwareInterface/Texture.h"

namespace SDEngine::RenderHardwareInterface
{
    class DescriptorHeap;
    class Device;
    class FrameResources;
}

namespace SDEngine::RenderPipeline
{
    // GPU に載せたテクスチャ。SRV の番号は、HLSL の ResourceDescriptorHeap[番号] で使う。
    // 捨てるときは TextureUploader::Release に渡す（GPU が使い終えるまで待って解放するため）。
    class GpuTexture
    {
      public:
        GpuTexture() = default;
        GpuTexture(GpuTexture&&) noexcept = default;
        GpuTexture& operator=(GpuTexture&&) noexcept = default;
        GpuTexture(const GpuTexture&) = delete;
        GpuTexture& operator=(const GpuTexture&) = delete;

        [[nodiscard]] bool IsValid() const noexcept
        {
            return this->texture != nullptr;
        }
        [[nodiscard]] RenderHardwareInterface::DescriptorIndex GetSrvIndex() const noexcept
        {
            return this->texture->GetSrvIndex();
        }
        [[nodiscard]] RenderHardwareInterface::Texture& GetTexture() const noexcept
        {
            return *this->texture;
        }

      private:
        friend class TextureUploader;
        std::unique_ptr<RenderHardwareInterface::Texture> texture;
    };

    // 送り元の置き場の選び方。
    enum class UploadMethod : uint32_t
    {
        // 置き場の大きさがリングの半分までならリング、超えるなら一時的なバッファ。
        Auto,
        // いつも、その場で作る一時的なバッファ。1 フレームに多くのテクスチャを送る（モデルの読み込み）とき、
        // リングを使い切って止まらないようにする。
        Temporary,
    };

    // CPU の画素（Asset::TextureImage）を GPU のテクスチャに載せ、GPU が使い終えたものを解放する。
    // 呼ぶのは、コマンドを記録するスレッド 1 本だけ。Upload は FrameResources::BeginFrame と EndFrame のあいだに呼ぶ。
    // device、heap、frames より先に壊す。
    class TextureUploader
    {
      public:
        TextureUploader(RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
                        RenderHardwareInterface::FrameResources& frames);
        ~TextureUploader();
        TextureUploader(const TextureUploader&) = delete;
        TextureUploader& operator=(const TextureUploader&) = delete;

        // 画素を送り、シェーダから読む状態へ遷移させ、SRV を作る。GPU への送りは今のフレームのコマンドに記録する。
        // 置き場の大きさがアップロードのリングの半分までならリング、超えるならその場で作る一時的なバッファ。
        // 画像の形式やミップの段の数と大きさが、作るテクスチャと合わないときは E_INVALIDARG。
        [[nodiscard]] Result<GpuTexture> Upload(const Asset::TextureImage& image,
                                                UploadMethod method = UploadMethod::Auto);

        // Upload が使う置き場の大きさ（段ごとの行の幅と位置のそろえを含む）を、送る前に返す。
        // Upload が断る画像（大きさが 0、段が無い）は 0。
        [[nodiscard]] uint64_t GetStagingBytes(const Asset::TextureImage& image) const;

        // texture を、今のフレームの GPU の完了まで待つ列に入れる。解放は Collect。
        void Release(GpuTexture&& texture);

        // 毎フレームの BeginFrame のあとに呼ぶ。
        // GPU が過ぎたフレームの一時的なバッファ、解放待ちのテクスチャ、番号を解放する。
        void Collect();

        // 解放を待っている一時的なバッファの数。
        [[nodiscard]] uint32_t GetTemporaryBufferCount() const noexcept;
        // 解放を待っているテクスチャの数。
        [[nodiscard]] uint32_t GetPendingReleaseCount() const noexcept;
        // これまでの Upload のうち、リングを使ったものと、一時的なバッファを使ったものの数。
        [[nodiscard]] uint32_t GetRingUploadCount() const noexcept;
        [[nodiscard]] uint32_t GetTemporaryUploadCount() const noexcept;

      private:
        struct PendingBuffer
        {
            std::unique_ptr<RenderHardwareInterface::Buffer> buffer;
            uint64_t fence_value = 0;
        };
        struct PendingTexture
        {
            std::unique_ptr<RenderHardwareInterface::Texture> texture;
            RenderHardwareInterface::DescriptorIndex srv_index = 0;
            uint64_t fence_value = 0;
        };

        RenderHardwareInterface::Device& device;
        RenderHardwareInterface::DescriptorHeap& heap;
        RenderHardwareInterface::FrameResources& frames;
        std::vector<PendingBuffer> pending_buffers;
        std::vector<PendingTexture> pending_textures;
        uint32_t ring_upload_count = 0;
        uint32_t temporary_upload_count = 0;
    };
}
