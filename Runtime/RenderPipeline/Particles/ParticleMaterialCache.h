#pragma once

#include <cstdint>
#include <filesystem>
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
#include "Core/Reflection/ValueTypes.h"
#include "Core/Result.h"
#include "RenderPipeline/MaterialCache.h"
#include "RenderPipeline/Particles/ParticleMaterial.h"

namespace SDEngine::RenderPipeline
{
    // 粒用の材質が使う画像の一覧。無参照は入れない。どのスレッドからも呼べる。
    [[nodiscard]] std::vector<MaterialTextureUse> ListTextures(const ParticleMaterialDesc& desc);

    // `{guid, fileID}` で引く、粒用の材質（Particles/Unlit の .mat と、既定の粒の材質）の表。
    // 粒用でない材質（Lit の .mat、Lit の既定の材質）、GUID の表に無いもの、読めないものは、警告を参照ごとに最初の
    // 1 回だけログに書き、nullptr を返す（描かない）。覚えたあとの引きはヒープを確保しない（毎フレーム呼ぶ）。
    // 呼ぶ所と時は MaterialCache::Find と同じ（FrameResources::BeginFrame と EndFrame のあいだ、コマンドを記録する
    // スレッド 1 本だけ）。画像は MaterialCache の控えを共有する。MaterialCache::Clear は画像も捨てるので、呼ぶ側は
    // この表の Clear も続けて呼ぶこと。
    class ParticleMaterialCache
    {
      public:
        // 画像は materials.LoadTexture で引く。registry と materials より先に壊す。
        ParticleMaterialCache(MaterialCache& materials, const Asset::AssetRegistry& registry,
                              std::filesystem::path project_root);
        ParticleMaterialCache(const ParticleMaterialCache&) = delete;
        ParticleMaterialCache& operator=(const ParticleMaterialCache&) = delete;

        // 描かないときは nullptr。返したポインタは、次の Clear、SetDocument、PatchDocument、SetOtherShader までだけ
        // 使える。
        [[nodiscard]] const ParticleMaterialGpu* Find(const AssetRef& reference);

        // 引いた結果と、保存していない編集をすべて捨てる。
        void Clear();

        // その GUID の材質が、編集を含めて、今 Particles/Unlit か。警告は書かない。
        [[nodiscard]] bool IsParticleMaterial(const Asset::AssetGuid& guid);

        // DocSet。Particles/Unlit の YAML でなければ false で、何も変えず、警告も書かない。
        [[nodiscard]] bool SetDocument(const Asset::AssetGuid& guid, std::string_view yaml);

        // DocPatch。経路と値の形は Asset::ApplyParticleMaterialPatch。書けなかったときは false で、何も変えない。
        [[nodiscard]] bool PatchDocument(const Asset::AssetGuid& guid, std::string_view path,
                                         const nlohmann::json& value);

        // 保存の前の編集で、ほかのシェーダになった。ファイルが Particles/Unlit でも引かない。
        // 同じ GUID の次の SetDocument か Clear で消える。
        void SetOtherShader(const Asset::AssetGuid& guid);

        // ここから下は、ほかのスレッドで読んだ材質を受け取る入口。意味は MaterialCache の同じ名前の関数と同じ。
        [[nodiscard]] bool HasDocument(const Asset::AssetGuid& guid) const;
        // 作った材質、編集、AddDocument で受け取った成功の控えのどれかがあるか。ファイルは読まない。
        // HasDocument と違い、読めなかった記録と失敗の控えでは偽。
        [[nodiscard]] bool Contains(const AssetRef& reference) const;
        // used に無い材質を捨て、残した材質の画像を kept_textures の後ろに足す。画像そのものは捨てない
        // （MaterialCache が持つので、kept_textures を MaterialCache::ReleaseUnused に渡す）。
        // 保存していない編集と、読めなかった記録は捨てない。そのフレームのどの描画よりも前に呼ぶ。
        void ReleaseUnused(std::span<const AssetRef> used, std::vector<MaterialTextureUse>& kept_textures);
        [[nodiscard]] const ParticleMaterialDesc* FindEditedDesc(const Asset::AssetGuid& guid) const;
        // 失敗の値は、警告に出す文。Find が引いたときにだけ出す（メッシュ用の .mat は、粒用としては読めないため）。
        void AddDocument(const Asset::AssetGuid& guid, Result<ParticleMaterialDesc, std::string> desc);
        [[nodiscard]] uint32_t GetFileReadCount() const noexcept;

      private:
        // 控えのキー。エンジンの資源は全部が同じ GUID なので、fileID でも分ける。ほかの GUID では、file_id は 0。
        struct Key
        {
            Asset::AssetGuid guid;
            int64_t file_id = 0;
            [[nodiscard]] bool operator==(const Key&) const = default;
        };
        struct KeyHash
        {
            [[nodiscard]] size_t operator()(const Key& key) const noexcept
            {
                return Asset::AssetGuidHash{}(key.guid) ^ (std::hash<int64_t>{}(key.file_id) * 0x9E3779B97F4A7C15ull);
            }
        };

        // 編集（DocSet、DocPatch）が入っていればそれ、無ければファイルから読んだ内容。引けなかったときは nullopt。
        [[nodiscard]] std::optional<ParticleMaterialDesc> ResolveDesc(const Asset::AssetGuid& guid, bool warn);
        [[nodiscard]] ParticleMaterialGpu BuildGpu(const ParticleMaterialDesc& desc);

        MaterialCache& textures;
        const Asset::AssetRegistry& registry;
        std::filesystem::path project_root;
        // 引けなかったことも控える（警告は最初の 1 回だけ）。
        [[nodiscard]] static Key MakeKey(const AssetRef& reference);
        // 材質 1 つ。gpu が空の行は、読めなかった記録。textures は、gpu が番号を持つ画像。
        struct Row
        {
            std::optional<ParticleMaterialGpu> gpu;
            std::vector<MaterialTextureUse> textures;
        };
        std::unordered_map<Key, Row, KeyHash> materials;
        // エディタから受けた、保存していない編集の内容。ファイルより先に使う。
        std::unordered_map<Asset::AssetGuid, ParticleMaterialDesc, Asset::AssetGuidHash> edits;
        // 保存していない編集で、Particles/Unlit でなくなった GUID。
        std::unordered_set<Asset::AssetGuid, Asset::AssetGuidHash> other_shaders;
        // AddDocument で受け取った内容。ファイルの代わりに使う。
        std::unordered_map<Asset::AssetGuid, Result<ParticleMaterialDesc, std::string>, Asset::AssetGuidHash>
            received_documents;
        uint32_t file_read_count = 0;
    };
}
