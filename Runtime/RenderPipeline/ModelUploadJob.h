#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "Asset/ModelData.h"
#include "Asset/TextureImporter.h"
#include "Core/Result.h"
#include "RenderPipeline/ModelUploader.h"

namespace SDEngine::RenderPipeline
{
    // 1 フレームに GPU へ送る量の上限を数える。量は、送り元の置き場のバイト数。
    class UploadBudget
    {
      public:
        explicit UploadBudget(uint64_t limit_bytes) noexcept;
        // まだ何も送っていないか、足しても上限を超えなければ、量を足して真。
        // 最初の 1 つをいつも通すのは、上限より大きい資源で止まらないようにするため。
        [[nodiscard]] bool TryTake(uint64_t bytes) noexcept;
        [[nodiscard]] uint64_t GetUsedBytes() const noexcept;
        // TryTake が真だった回数。送った資源の数。
        [[nodiscard]] uint32_t GetTakenCount() const noexcept;

      private:
        uint64_t limit_bytes = 0;
        uint64_t used_bytes = 0;
        uint32_t taken_count = 0;
    };

    // ModelUploader が 1 フレームに使うリングの量（32 MiB の 1/4）と同じ。
    inline constexpr uint64_t SCENE_UPLOAD_BYTES_PER_FRAME = 8ull * 1024 * 1024;

    // 番号は、どれも GpuModel::textures の番号。0 は白。images[i] は i + 1 になる。
    struct DecodedModelTextures
    {
        // 送る順。白は入れない。
        std::vector<Asset::TextureImage> images;
        // ModelData::materials と同じ並び。
        std::vector<uint32_t> material_textures;
        // ModelData::textures と同じ並び。MToon の sRGB の欄。MToon が無ければ空。
        std::vector<uint32_t> srgb_textures;
        // 同じ並び。MToon の線形の欄。
        std::vector<uint32_t> linear_textures;
    };

    struct TextureDecodeError
    {
        HRESULT code = E_FAIL;
        // どの画像が読めなかったかの文。転送の失敗では空。
        std::string message;
    };

    // どのスレッドからも呼べる。1 枚でも読めなければ失敗。
    [[nodiscard]] Result<DecodedModelTextures, TextureDecodeError> DecodeModelTextures(
        const Asset::ModelData& model, std::span<const Asset::MToonMaterialDesc> mtoon);

    // 復号の済んだモデルを、資源（バッファ 1 つかテクスチャ 1 つ）ずつ GPU に送る。
    // メインスレッドだけで使う。uploader、model、mtoon は、このオブジェクトより長く残す。
    class ModelUploadJob
    {
      public:
        ModelUploadJob(ModelUploader& uploader, const Asset::ModelData& model,
                       std::span<const Asset::MToonMaterialDesc> mtoon, DecodedModelTextures textures);
        // Take していなければ、送った分を ModelUploader::Release に渡す。
        ~ModelUploadJob();
        ModelUploadJob(const ModelUploadJob&) = delete;
        ModelUploadJob& operator=(const ModelUploadJob&) = delete;

        // FrameResources::BeginFrame と EndFrame のあいだに呼ぶ。次の資源が budget に断られるまで送る。
        // 全部送ったら真。失敗したら、送った分を Release に渡してからエラーを返す。そのあとは呼ばない。
        [[nodiscard]] Result<bool> Advance(UploadBudget& budget);
        // Advance が真を返したあとに 1 回だけ呼ぶ。
        [[nodiscard]] GpuModel Take();

      private:
        enum class BufferStage : uint32_t
        {
            Vertices,
            Indices,
            Skin,
        };

        [[nodiscard]] Result<bool> Fail(HRESULT error);
        void ReleaseSent();
        void Finish();

        ModelUploader& uploader;
        const Asset::ModelData& source;
        std::span<const Asset::MToonMaterialDesc> mtoon;
        DecodedModelTextures decoded;
        GpuModel model;
        // 送っている途中のプリミティブ。全部のバッファがそろってから model に入れる。
        GpuPrimitive primitive;
        // 次に送るテクスチャの、GpuModel::textures の番号。
        size_t texture_cursor = 0;
        size_t mesh_cursor = 0;
        size_t primitive_cursor = 0;
        BufferStage stage = BufferStage::Vertices;
        bool is_finished = false;
        bool is_taken = false;
    };
}
