#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "Asset/AssetGuid.h"
#include "Asset/AssetRegistry.h"
#include "Asset/LitMaterialDesc.h"
#include "Core/Reflection/ValueTypes.h"
#include "Core/Result.h"
#include "RenderPipeline/LitMaterial.h"
#include "RenderPipeline/PostProcess/LookupTextures.h"
#include "RenderPipeline/TextureUploader.h"

namespace SDEngine::RenderPipeline
{
    // 材質が使う画像 1 枚と、その読み方。
    struct MaterialTextureUse
    {
        AssetRef reference;
        bool is_srgb = false;
    };

    // GPU に載せ終えた画像と、Color Lookup の検査に使う情報。
    struct UploadedTexture
    {
        GpuTexture texture;
        LookupTextureInfo info;
    };

    // 材質が使う画像の一覧。無参照は入れない。どのスレッドからも呼べる。
    [[nodiscard]] std::vector<MaterialTextureUse> ListTextures(const Asset::LitMaterialDesc& desc);

    // `{guid, fileID}` で引く Lit マテリアル（.mat）の表。初めて引いたときに、AssetRegistryで
    // パスを引き、Asset::LoadMaterialFile で読み、テクスチャを GPU に載せて作る。引けなかった参照は、警告を最初の 1
    // 回だけ ログに書き、nullptr を返す（描かない）。覚えたあとの引きはヒープを確保しない（毎フレーム呼ぶ）。
    // Find は FrameResources::BeginFrame と EndFrame のあいだに呼ぶ（テクスチャを送るため）。呼ぶのは、コマンドを
    // 記録するスレッド 1 本だけ。破棄は、使っていたフレームの GPU の完了のあと（TextureUploader::Release）。
    // registry と uploader より先に壊す。
    class MaterialCache
    {
      public:
        // 白の 1 x 1 テクスチャは、最初に GetWhiteTextureIndex を呼んだときに送る（フレームの中で送るため）。
        [[nodiscard]] static Result<std::unique_ptr<MaterialCache>> Create(TextureUploader& uploader,
                                                                           const Asset::AssetRegistry& registry,
                                                                           std::filesystem::path project_root);
        ~MaterialCache();
        MaterialCache(const MaterialCache&) = delete;
        MaterialCache& operator=(const MaterialCache&) = delete;

        // 無参照、引けなかった参照は nullptr。返したポインタは、次の Clear までだけ使える。
        [[nodiscard]] const LitMaterialGpu* Find(const AssetRef& reference);

        // テクスチャの欄が空のときに指す、白の 1 x 1 の SRV の番号。FrameResources::BeginFrame と EndFrame のあいだに
        // 呼ぶ（最初の 1 回は送る）。送れなければ Check で止める。
        [[nodiscard]] uint32_t GetWhiteTextureIndex();

        // 引いた結果とテクスチャをすべて捨てる（テクスチャは Release に渡す）。ファイルを読み直したいとき。
        // DocSet、DocPatch で受けた、保存していない編集も捨てる。
        void Clear();

        // DocSet: ファイルと同じ YAML で、その GUID の Material の内容を置き換え、GPU 側を作り直す
        // （次の Find で作る）。読めなかったときは false で、何も変えない。
        [[nodiscard]] bool SetDocument(const Asset::AssetGuid& guid, std::string_view yaml);

        // DocPatch: その GUID の Material の値 1 つを書き換え、GPU 側を作り直す。まだ読んでいなければ、ファイルを読んで
        // から書く。経路と値の形は Asset::ApplyMaterialPatch。書けなかったときは false で、何も変えない。
        [[nodiscard]] bool PatchDocument(const Asset::AssetGuid& guid, std::string_view path,
                                         const nlohmann::json& value);

        // 保存の前の編集で、Lit でなくなった。ファイルが Lit でも引かない（Find は nullptr で、警告を 1 回書く）。
        // 同じ GUID の次の SetDocument か Clear で消える。
        void SetOtherShader(const Asset::AssetGuid& guid);

        // 欄のテクスチャを引く。空の参照は白。読めなかったときも白（警告は 1 回）。Bloom の Dirt など、Material の外
        // から使うときも、これで SRV の番号を得る。
        [[nodiscard]] uint32_t LoadTexture(const AssetRef& reference, bool srgb);
        // LoadTexture で読んだテクスチャの情報（Color Lookup の検査に使う）。srgb は LoadTexture に渡した値で、
        // その読み方で読めていなければ空。
        [[nodiscard]] std::optional<LookupTextureInfo> GetTextureInfo(const AssetRef& reference, bool srgb) const;
        // exe に同梱したファイル（Film Grain のノイズなど）を、パスで引く。読めなければ 0（掛けない印。警告は 1 回）。
        [[nodiscard]] uint32_t LoadResourceTexture(const std::filesystem::path& path);

        // ここから下は、ほかのスレッドで読んだ物を受け取る入口。受け取った物は、ファイルを読まずに使う。
        // 失敗の値は、警告に出す文。
        // LoadTexture が読んだか、AddTexture で受け取った画像か。読めなかった画像と、無参照も真。
        [[nodiscard]] bool HasTexture(const AssetRef& reference, bool srgb) const;
        // 読もうとした材質か、編集があるか、AddDocument で受け取った材質か。
        [[nodiscard]] bool HasDocument(const Asset::AssetGuid& guid) const;
        // 作った材質、編集、AddDocument で受け取った成功の控えのどれかがあるか。ファイルは読まない。
        // HasDocument と違い、読めなかった記録と失敗の控えでは偽（AddDocument は、メッシュ用と粒用の両方の表に
        // 渡され、使わない方の表には失敗が入るため）。
        [[nodiscard]] bool Contains(const AssetRef& reference) const;
        // used_materials に無い材質と、残した材質にも used_textures にも無い画像を捨てる。返す値は、捨てた画像の数。
        // 画像は TextureUploader::Release に渡す（GPU が使い終わってから解放される）。捨てた物は、次に引いたときに
        // 読み直す。保存していない編集、読めなかった記録、白のテクスチャ、エンジンの画像は捨てない。
        // Find が返したポインタは、捨てた材質の分だけ使えなくなる。そのフレームのどの描画よりも前に呼ぶ。
        uint32_t ReleaseUnused(std::span<const AssetRef> used_materials,
                               std::span<const MaterialTextureUse> used_textures);
        // 保存していない編集があれば、編集後の内容。無ければ nullptr。次の編集か Clear までだけ使える。
        // ファイルを読まない。
        [[nodiscard]] const Asset::LitMaterialDesc* FindEditedDesc(const Asset::AssetGuid& guid) const;
        // すでにある画像なら、受け取った物を Release に渡す。失敗なら、読めなかったことを覚えて警告を 1 回出す。
        void AddTexture(const AssetRef& reference, bool srgb, Result<UploadedTexture, std::string> texture);
        void AddResourceTexture(const std::filesystem::path& path, Result<UploadedTexture, std::string> texture);
        // 控えるだけで、GPU 側は次の Find が作る（フレームの記録の外から呼べるようにするため）。
        // 編集があれば、Find は編集を先に使う。失敗の控えは、Find が引いたときに警告に出す。
        void AddDocument(const Asset::AssetGuid& guid, Result<Asset::LitMaterialDesc, std::string> desc);
        // この表が自分でファイル（.mat と画像）を読んだ回数。失敗も数える。受け取った物は数えない。
        [[nodiscard]] uint32_t GetFileReadCount() const noexcept;

      private:
        MaterialCache(TextureUploader& uploader, const Asset::AssetRegistry& registry,
                      std::filesystem::path project_root);

        // 編集（DocSet、DocPatch）が入っていればそれ、無ければファイルから読んだ内容。引けなかったときは nullopt。
        [[nodiscard]] std::optional<Asset::LitMaterialDesc> ResolveDesc(const Asset::AssetGuid& guid);
        // 内容から、描画で使う形を作る（テクスチャは引いて載せる）。
        [[nodiscard]] LitMaterialGpu BuildGpu(const Asset::LitMaterialDesc& desc);

        // テクスチャの控えのキー。内蔵アセットは全部が同じ GUID なので、fileID でも分ける。
        // ほかの GUID では、file_id は 0（1 つのファイルが 1 つの画像）。
        struct TextureKey
        {
            Asset::AssetGuid guid;
            int64_t file_id = 0;
            [[nodiscard]] bool operator==(const TextureKey&) const = default;
        };
        struct TextureKeyHash
        {
            [[nodiscard]] size_t operator()(const TextureKey& key) const noexcept
            {
                return Asset::AssetGuidHash{}(key.guid) ^ (std::hash<int64_t>{}(key.file_id) * 0x9E3779B97F4A7C15ull);
            }
        };
        [[nodiscard]] static TextureKey MakeTextureKey(const AssetRef& reference);

        // 材質 1 つ。gpu が空の行は、読めなかった記録。
        struct MaterialRow
        {
            std::optional<LitMaterialGpu> gpu;
            // gpu が番号を持つ画像。捨てる画像を決めるときに、ファイルを読み直さずに済ませる。
            std::vector<MaterialTextureUse> textures;
        };

        TextureUploader& uploader;
        const Asset::AssetRegistry& registry;
        std::filesystem::path project_root;
        GpuTexture white;
        std::unordered_map<Asset::AssetGuid, MaterialRow, Asset::AssetGuidHash> materials;
        // 同じ画像でも、線形で読んだものと sRGB で読んだものは色が違うので、別に控える。添え字は srgb（0 が線形）。
        std::array<std::unordered_map<TextureKey, GpuTexture, TextureKeyHash>, 2> textures;
        std::array<std::unordered_map<TextureKey, LookupTextureInfo, TextureKeyHash>, 2> texture_infos;
        std::unordered_map<std::string, GpuTexture> resource_textures;
        // エディタから受けた、保存していない編集の内容（DocSet、DocPatch）。ファイルより先に使う。
        std::unordered_map<Asset::AssetGuid, Asset::LitMaterialDesc, Asset::AssetGuidHash> edits;
        // 保存していない編集で、Lit でなくなった GUID。
        std::unordered_set<Asset::AssetGuid, Asset::AssetGuidHash> other_shaders;
        // AddDocument で受け取った内容。ファイルの代わりに使う。
        std::unordered_map<Asset::AssetGuid, Result<Asset::LitMaterialDesc, std::string>, Asset::AssetGuidHash>
            received_documents;
        uint32_t file_read_count = 0;
    };
}
