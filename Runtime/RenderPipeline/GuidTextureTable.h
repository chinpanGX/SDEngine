#pragma once

#include <cstdint>
#include <unordered_map>

#include "Asset/AssetGuid.h"
#include "Asset/TextureImage.h"
#include "Core/Result.h"
#include "RenderPipeline/TextureUploader.h"

namespace SDEngine::RenderPipeline
{
    // GUID で引く GPU のテクスチャの表。ファイル監視で読み直したテクスチャは、ここで差し替える（FR-PRJ-03、D-ENG-53）。
    // 差し替えのとき、古いテクスチャは TextureUploader::Release に渡す（GPU
    // が使い終えるフェンスを待ってから解放する）。 新しいテクスチャは別の SRV
    // の番号を持つので、番号をフレームをまたいで持たず、描くたびに Find で引くこと。 uploader
    // より先に壊す。呼ぶスレッドは uploader と同じ（コマンドを記録するスレッド 1 本）。
    class GuidTextureTable
    {
      public:
        explicit GuidTextureTable(TextureUploader& uploader);
        ~GuidTextureTable();
        GuidTextureTable(const GuidTextureTable&) = delete;
        GuidTextureTable& operator=(const GuidTextureTable&) = delete;

        // 画素を GPU に載せ、同じ GUID の古いテクスチャがあれば差し替える。FrameResources::BeginFrame と EndFrame
        // のあいだに 呼ぶ（TextureUploader::Upload と同じ）。載せられなかったときは、古いテクスチャを残す。
        [[nodiscard]] Result<void> Replace(const Asset::AssetGuid& guid, const Asset::TextureImage& image);

        // 無いときは nullptr。返したポインタは、次の Replace か Remove までだけ使える。
        [[nodiscard]] const GpuTexture* Find(const Asset::AssetGuid& guid) const;

        void Remove(const Asset::AssetGuid& guid);

        // すべて Release に渡して空にする。
        void Clear();

        [[nodiscard]] uint32_t GetCount() const noexcept
        {
            return static_cast<uint32_t>(this->textures.size());
        }

      private:
        TextureUploader& uploader;
        std::unordered_map<Asset::AssetGuid, GpuTexture, Asset::AssetGuidHash> textures;
    };
}
