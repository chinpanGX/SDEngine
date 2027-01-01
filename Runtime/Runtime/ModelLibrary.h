#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "Asset/AssetRegistry.h"
#include "Asset/ModelData.h"
#include "Asset/Vrm/MToonMaterialDesc.h"
#include "Core/Reflection/ValueTypes.h"
#include "Core/Result.h"
#include "RenderPipeline/ModelUploadJob.h"
#include "RenderPipeline/ModelUploader.h"

namespace SDEngine
{
    // モデルの中のメッシュ 1 つ（ModelLibrary のモデルの番号と、そのモデルの meshes の番号）。
    struct ResolvedMesh
    {
        uint32_t model = 0;
        uint32_t mesh = 0;
    };

    // モデルの中のマテリアル 1 つ（ModelLibrary のモデルの番号と、そのモデルの materials の番号）。
    struct ResolvedMaterial
    {
        uint32_t model = 0;
        uint32_t material = 0;
    };

    // ファイルから読んだモデル 1 つ。GPU に載せる前の物。
    struct LoadedModel
    {
        std::string path;
        Asset::ModelData data;
        // .meta の subAssets の、type が Mesh と Material の行の fileID。書いてある順。
        std::vector<int64_t> mesh_file_ids;
        std::vector<int64_t> material_file_ids;
        // .vrm の MToon マテリアル（materials と同じ並び）。.vrm 以外は空。
        std::vector<Asset::MToonMaterialDesc> mtoon_materials;
        // 読み込み直後の mtoon_materials の写し（上書きを外すときの、元のテクスチャの番号）。
        std::vector<Asset::MToonMaterialDesc> original_mtoon_materials;
        // テクスチャの上書きで足した画像の、GUID から ModelData::textures の番号。
        std::unordered_map<std::string, int32_t> override_textures;
        // 上書きの警告。受け取ったときに、メインスレッドがログに出す。
        std::vector<std::string> warnings;
    };

    // path（project_root からの相対）のモデルを読む。.meta と、VRM のテクスチャの上書きも読む。
    // どのスレッドからも呼べる。registry は、呼んでいるあいだ書き換えないこと。失敗の値は、警告の文。
    [[nodiscard]] Result<LoadedModel, std::string> ReadModelFile(const Asset::AssetRegistry& registry,
                                                                 const std::filesystem::path& project_root,
                                                                 const std::string& path);

    // `{guid, fileID}` のアセットの参照から、読み込んだモデルの中のメッシュとマテリアルを引く。
    // AssetCache ができるまでの、Runtime.exe の中の直接の読み込み（できたら AssetCache
    // に替える）。
    //
    // GUID は AssetRegistry でパスにし、そのモデルのファイル（.gltf、.glb、.fbx）を読む。fileID は、そのモデルの .meta
    // の subAssets（type が Mesh と Material の行を、書いてある順に数える。ModelData の meshes、materials
    // の順と同じ）で 番号にする。引けた結果も引けなかった結果も、参照ごとに覚える。引けなかった参照の警告は、最初の 1
    // 回だけログに書く。覚えたあとの引きはヒープを確保しない（毎フレーム呼ぶため）。
    //
    // GPU への転送は UploadPending（描画のスレッドで、フレームの BeginFrame と EndFrame のあいだに呼ぶ）が行う。
    // GetGpuModels の番号は、引いた結果のモデルの番号と同じ。まだ転送していないモデルは、中身が空。
    // 呼ぶのは、1 つのスレッド（メインスレッド）だけ。
    class ModelLibrary
    {
      public:
        // registry は、このクラスより長く生きていること。project_root は、registry の Scan に渡したフォルダ
        // （registry のパスはここからの相対）。
        ModelLibrary(const Asset::AssetRegistry& registry, std::filesystem::path project_root);

        // 無参照（guid が 0）と、引けなかった参照は std::nullopt。
        [[nodiscard]] std::optional<ResolvedMesh> FindMesh(const AssetRef& reference);
        // glTF などのモデルの中のマテリアル。.mat（Lit マテリアル）を指す参照は std::nullopt（IsLitMaterialFile
        // で見分ける）。
        [[nodiscard]] std::optional<ResolvedMaterial> FindMaterial(const AssetRef& reference);
        // GUID の表で .mat を指す参照か。描く側は MaterialCache で引く。内蔵アセットは、既定の粒の材質だけ true
        // （メッシュには使えないので、MaterialCache が描かずに警告を書く）。
        // 引いた結果は覚える（毎フレーム呼ぶため、2 回目からヒープを確保しない）。
        [[nodiscard]] bool IsLitMaterialFile(const AssetRef& reference);

        [[nodiscard]] uint32_t GetModelCount() const noexcept;
        [[nodiscard]] const Asset::ModelData& GetModel(uint32_t model) const;
        // .vrm の MToon マテリアル（ModelData::materials と同じ並び。.vrm 以外は空）。
        [[nodiscard]] std::span<const Asset::MToonMaterialDesc> GetMToonMaterials(uint32_t model) const;

        // DocPatch（path は vrmMaterialOverrides/<index>/<key>）を、.vrm の MToon マテリアルへ当てる。載せたモデルは
        // GPU 側の値も書き換える。モデルが無い、経路か値の形が違うときは false。
        // 値が参照 {fileID: 0, guid, type: 3} のときは、テクスチャの上書き。GUID からファイルを引いて
        // モデルのテクスチャに足し、載せたモデルは次の UploadPending で載せ直す。
        // 配線: App/SceneSource.cpp の DocPatch の受け口で、GUID から .vrm のパスを引き、この関数へ渡す。
        [[nodiscard]] bool ApplyVrmMaterialPatch(const std::string& path, std::string_view doc_path,
                                                 const nlohmann::json& value);

        // まだ GPU に載せていないモデルを載せる。失敗したモデルは、それ以降も載せない（そのモデルを指す描画項目は
        // 描かない）。1 つでも失敗したら、最初の失敗の HRESULT を返す（ほかのモデルは載せ続ける）。
        [[nodiscard]] Result<void> UploadPending(RenderPipeline::ModelUploader& uploader);

        // 載せたモデルを uploader に渡して捨てる。
        void ReleaseAll(RenderPipeline::ModelUploader& uploader);

        // used（使っているモデルの番号）に無いモデルの中身を捨てる。返す値は、捨てたモデルの数。
        // GPU の物は uploader に渡す（GPU が使い終わってから解放される）。内蔵のモデルは捨てない。
        // 番号とパスは残り、ほかのモデルに使い回さない。捨てたモデルは、次に FindMesh か FindMaterial で
        // 引いたときに読み直し、同じ番号に入る。ApplyVrmMaterialPatch で当てた値も、読み直しのあとに当て直す。
        uint32_t ReleaseUnused(std::span<const uint32_t> used, RenderPipeline::ModelUploader& uploader);
        // 中身のあるモデルか。ReleaseUnused で捨てた番号は偽。
        [[nodiscard]] bool IsLoaded(uint32_t model) const;
        // 参照が指すモデルの番号。モデルの中のメッシュと材質のどちらを指す参照でもよい。まだ読んでいない、
        // 捨てた、読めなかったモデルは std::nullopt。読み込みはせず、警告も出さない。
        [[nodiscard]] std::optional<uint32_t> FindLoadedModel(const AssetRef& reference) const;

        // path（project_root からの相対）の、中身のあるモデル。まだ読んでいない、捨てた、読めなかったパスは nullptr。
        // 読み込みはせず、警告も出さない。返した物は、次にモデルを読むか捨てるまで使える。
        [[nodiscard]] const LoadedModel* FindLoadedByPath(const std::string& path) const;

        // 番号はモデルの番号。載せていないモデルは meshes が空。
        [[nodiscard]] std::span<const RenderPipeline::GpuModel> GetGpuModels() const noexcept;

        // 載せたモデルか。
        [[nodiscard]] bool IsUploaded(uint32_t model) const;

        // 中身を持っているか、読もうとして読めなかったパスか。ReleaseUnused で捨てたパスは偽。
        [[nodiscard]] bool IsKnown(std::string_view path) const;
        // ほかのスレッドで読んで載せたモデルを受け取る。知っているパスなら何も受け取らず、引数を動かさずに偽
        // （呼ぶ側が gpu を ModelUploader::Release に渡す）。
        // loaded が失敗なら、その文を警告に出し、gpu は見ない。
        // gpu が失敗なら、そのモデルを載せないままにする。message が空でなければエラーに出し、続けて
        // 「<パス> を GPU に載せられない: 0x<code>」を出す。
        [[nodiscard]] bool AddLoaded(const std::string& path, Result<LoadedModel, std::string>&& loaded,
                                     Result<RenderPipeline::GpuModel, RenderPipeline::TextureDecodeError>&& gpu);
        // このクラスが自分でモデルのファイルを読んだ回数。失敗も数える。AddLoaded で受け取った分は数えない。
        [[nodiscard]] uint32_t GetFileReadCount() const noexcept;

      private:
        struct Model : LoadedModel
        {
            // 中身が入っている。ReleaseUnused で捨てると偽になり、path と vrm_edits だけが残る。
            bool is_loaded = false;
            // ApplyVrmMaterialPatch で当てた値（経路と、JSON の文字列）。同じ経路は、新しい値で置き換える。
            // 保存していない編集なので、中身を捨てても残し、読み直したときに当て直す。
            std::vector<std::pair<std::string, std::string>> vrm_edits;
            bool uploaded = false;
            bool upload_failed = false;
            // テクスチャの上書きで中身が変わった。載せていれば、次の UploadPending で載せ直す。
            bool reupload = false;
        };

        enum class SubAssetType : uint8_t
        {
            Mesh,
            Material,
        };

        struct Resolved
        {
            bool found = false;
            SubAssetType type = SubAssetType::Mesh;
            uint32_t model = 0;
            uint32_t index = 0;
            // 種類が違う使い方への警告を書いたか（最初の 1 回だけ）。
            bool type_warned = false;
        };

        struct Key
        {
            Guid guid;
            int64_t file_id = 0;
            [[nodiscard]] bool operator==(const Key&) const = default;
        };

        struct KeyHash
        {
            [[nodiscard]] size_t operator()(const Key& key) const noexcept;
        };

        [[nodiscard]] Resolved& Resolve(const AssetRef& reference);
        [[nodiscard]] Resolved ResolveUncached(const AssetRef& reference);
        // path のモデルを読んで、モデルの番号を返す。読めなかったときは警告を書いて
        // std::nullopt（読めなかったことも覚える）。
        [[nodiscard]] std::optional<uint32_t> LoadModel(const std::string& path);
        // 読んだ結果を表に入れ、警告を出す。失敗なら、読めなかったことを覚えて std::nullopt。
        [[nodiscard]] std::optional<uint32_t> Store(const std::string& path, Result<LoadedModel, std::string>&& loaded);
        // 内蔵アセット（BuiltinAssets）を 1 つのモデルとして持つ。最初に引いたときに作る。
        [[nodiscard]] uint32_t LoadBuiltinModel();
        // マテリアルのテクスチャの項目（key）を、guid のテクスチャのファイルに差し替える。guid
        // が空なら、上書きを外して元の テクスチャへ戻す。引けない、画像（.png、.dds）でないときは警告を書いて false。
        [[nodiscard]] bool ApplyTextureOverride(Model& model, size_t material, std::string_view key,
                                                const std::string& guid);
        // ApplyVrmMaterialPatch の本体。中身のあるモデルに当てる。
        [[nodiscard]] bool ApplyVrmEdit(uint32_t index, std::string_view doc_path, const nlohmann::json& value);

        const Asset::AssetRegistry& registry;
        std::filesystem::path project_root;
        std::vector<Model> models;
        std::vector<RenderPipeline::GpuModel> gpu_models;
        // パスから、モデルの番号。読めなかったパスは std::nullopt。
        std::unordered_map<std::string, std::optional<uint32_t>> model_by_path;
        std::optional<uint32_t> builtin_model;
        std::unordered_map<Key, Resolved, KeyHash> resolved;
        std::unordered_map<Key, bool, KeyHash> material_files;
        uint32_t file_read_count = 0;
    };
}
