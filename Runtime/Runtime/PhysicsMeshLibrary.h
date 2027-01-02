#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "Asset/AssetRegistry.h"
#include "Asset/ModelData.h"
#include "Core/FileWatcher.h"
#include "Core/Guid.h"
#include "Core/Result.h"
#include "Scene/Physics/MeshShapeRequests.h"
#include "Scene/Physics/PhysicsMeshProvider.h"

namespace SDEngine
{
    class ModelLibrary;

    // IPhysicsMeshProvider の実体。GUID の表（AssetRegistry）でパスにし、モデルのファイルから頂点の位置と添字を読む。
    // メッシュ、Convex、符号を含めた拡大ごとに、形を 1 つ持つ。内蔵のメッシュは、ファイルを見ずに作る。
    // 引けない参照、読めないファイル、作れない形の警告は、直るまで 1 回だけ。メインスレッドだけで使う。
    class PhysicsMeshLibrary final : public Scene::IPhysicsMeshProvider
    {
      public:
        // メッシュ 1 つの、全部の MeshPrimitive を 1 つの並びにまとめたもの。
        struct Geometry
        {
            int64_t file_id = 0;
            std::vector<Float3> vertices;
            std::vector<uint32_t> indices;
        };

        // モデル 1 つの、全部のメッシュ。作ったあとは変えない。読み直すと、別の物に替わる。
        using Geometries = std::vector<Geometry>;

        // ほかのスレッドで先に作る形 1 つ。
        struct PreparedShape
        {
            Scene::MeshShapeRequest request;
            // 形の元。AddPrepared は、これが今のモデルの中身と同じときだけ受け取る。
            std::shared_ptr<const Geometries> geometries;
            // 作れなければ nullptr。
            std::shared_ptr<const Physics::MeshShape> shape;
        };

        // 作ると、SetPhysicsMeshProvider に自分を渡す。壊すと、今の入口が自分なら nullptr に戻す。
        // registry は、このクラスより長く生きていること。project_root は、registry の Scan に渡したフォルダ。
        PhysicsMeshLibrary(const Asset::AssetRegistry& registry, std::filesystem::path project_root);
        ~PhysicsMeshLibrary() override;
        PhysicsMeshLibrary(const PhysicsMeshLibrary&) = delete;
        PhysicsMeshLibrary& operator=(const PhysicsMeshLibrary&) = delete;

        // project_root/Assets の監視を始める。始められなければ、FileWatcher::Create のエラーを返す。
        // 呼ばないか、失敗しても、Find と Update は使える。
        [[nodiscard]] Result<void> StartWatching();
        // 描画のモデルの表。渡すと、まだ読んでいないモデルは、表が中身を持っていればそれを使い、ファイルを読まない
        // （裏で読んだシーンのモデルを、メインスレッドで読み直さないため）。表を使うのは、モデルを初めて読むときで、
        // 監視を始めてからそのファイルが変わっていないときだけ。表の中身は、変わる前のものかもしれないため。
        // 読み直しは、いつもファイルから読む。models は、nullptr を渡し直すまで残すこと。
        void SetModels(const ModelLibrary* models) noexcept;
        // フレームに 1 回呼ぶ。GUID の表とファイルの変更を見て、変わったメッシュを読み直す。
        // そのあと、前の Update から引かれず、ほかに持ち主のいない形を捨てる。形を捨てたか読み直したら true。
        // 表は読むだけで、作り直さない。変更の無いフレームでは、ヒープを確保しない。
        bool Update();

        // 覚えた形を返すときは、ヒープを確保しない。
        [[nodiscard]] std::shared_ptr<const Physics::MeshShape> Find(const AssetRef& mesh, bool is_convex,
                                                                     const Vector3& scale) override;
        // 作れた形の数。作れなかった結果は数えない。
        [[nodiscard]] size_t GetShapeCount() const noexcept;
        // このクラスが自分でモデルのファイルを読んだ回数。失敗も数える。描画のモデルの表から受け取った分は数えない。
        [[nodiscard]] uint32_t GetFileReadCount() const noexcept;

        // data の meshes と file_ids は同じ並び。どのスレッドからも呼べる。
        [[nodiscard]] static std::shared_ptr<const Geometries> MakeGeometries(const Asset::ModelData& data,
                                                                              const std::vector<int64_t>& file_ids);
        // prepared の geometries から形を作る。どのスレッドからも呼べる。
        static void CreateShape(PreparedShape& prepared);
        // 同じ形になる頼みか。
        [[nodiscard]] static bool IsSameShape(const Scene::MeshShapeRequest& a, const Scene::MeshShapeRequest& b);

        // mesh のモデルの中身。ファイルを読まずに分からなければ nullptr。
        [[nodiscard]] std::shared_ptr<const Geometries> FindGeometries(const AssetRef& mesh);
        // 覚えた形。無ければ nullptr。作らない。
        [[nodiscard]] std::shared_ptr<const Physics::MeshShape> FindCreated(const Scene::MeshShapeRequest& shape);
        // 先に作った形を受け取る。まだ読んでいないモデルなら、中身も受け取る。作っているあいだにモデルが変わっていれば、
        // 捨てる。受け取った形は、初めて引かれるか、次の刻みが済むまで、Update で捨てない
        // （シーンを作ってから最初の刻みまで、何フレームも空くことがあるため）。時間を止めているあいだは残る。
        void AddPrepared(PreparedShape&& prepared);
        // 受け取ってから引かれていない形を、ほかの形と同じ扱いに戻す。
        void EndStep() override;

      private:
        // 覚える、作れなかった拡大の数。拡大を動かし続けても、増え続けないようにする。
        static constexpr size_t MAX_FAILED_SCALE_COUNT = 16;

        struct Shape
        {
            Vector3 scale;
            std::shared_ptr<const Physics::MeshShape> shape;
            // 前の Update のあとに引かれた。
            bool is_used = true;
            // AddPrepared で受け取ってから、まだ引かれていない。
            bool is_unclaimed = false;
        };

        // 引かれた fileID ごとの形。添字は Convex のオフ（0）とオン（1）。
        struct Request
        {
            int64_t file_id = 0;
            std::array<std::vector<Shape>, 2> shapes;
            // 作れなかった拡大。新しい順ではなく、足した順。上限を超えたら先頭から消す。
            std::array<std::vector<Vector3>, 2> failed_scales;
            // 形を作れない警告を出した。拡大が違っても 1 回にするため、形ではなくここに持つ。
            std::array<bool, 2> is_shape_warned{};
            // ファイルに fileID が無い警告を出した。
            bool is_missing_warned = false;
        };

        struct Model
        {
            Asset::AssetGuid guid;
            // 表から引いたパス。表に無ければ空。
            std::string registry_path;
            // 監視の知らせと比べる鍵（NormalizePathKey でそろえた絶対パス）。
            std::string path_key;
            // .gltf のフォルダの鍵（終わりの区切りを含む）。.gltf でなければ空。同じフォルダの .bin の変更を見る。
            std::string bin_directory_key;
            // 読めていなければ nullptr。
            std::shared_ptr<const Geometries> geometries;
            std::vector<Request> requests;
            bool is_builtin = false;
            bool is_loaded = false;
            // 引けないか読めない警告を出した。読めたら戻す。
            bool is_warned = false;
            // 一度読もうとした。表から消えても戻さない。戻ったときの中身は、描画のモデルの表と違うかもしれないため。
            bool has_read = false;
        };

        // path（registry のパス）と、そこから決まる鍵を入れる。
        void SetPath(Model& model, std::string_view path) const;
        // keys のどれかが、model のファイル、その .meta、同じフォルダの .bin（.gltf のときだけ）なら true。
        [[nodiscard]] static bool IsFileChanged(const Model& model, const std::vector<std::string>& keys);
        // 覚えたモデル。無ければ作って読む。prepared は、Load と同じ。
        Model& GetModel(const Guid& guid, std::shared_ptr<const Geometries> prepared);
        static Request& GetRequest(Model& model, int64_t file_id);
        // 覚えた形。無ければ nullptr。
        [[nodiscard]] static Shape* FindShape(Request& request, bool is_convex, const Vector3& scale);
        // 作った結果を覚える。created が nullptr なら、作れなかったことを覚えて警告を出す。
        void StoreShape(const Model& model, Request& request, const Scene::MeshShapeRequest& shape,
                        std::shared_ptr<const Physics::MeshShape> created);
        // 表を引き直し、パスが変わったか force_load のときに読む。形を外したら true。
        bool Refresh(Model& model, bool force_load, std::shared_ptr<const Geometries> prepared = nullptr);
        // 初めて読むモデルで、ファイルが変わっていなければ、prepared か、描画のモデルの表の中身を使う。
        // ほかは、ファイルから読む。
        bool Load(Model& model, std::shared_ptr<const Geometries> prepared);
        [[nodiscard]] std::string Describe(const Model& model, int64_t file_id) const;

        const Asset::AssetRegistry& registry;
        std::filesystem::path project_root;
        const ModelLibrary* render_models = nullptr;
        uint32_t file_read_count = 0;
        std::unordered_map<Guid, Model, GuidHash> models;
        std::unique_ptr<FileWatcher> watcher;
        // 変更の知らせのパスを、比べる鍵にそろえたもの。使い回す。
        std::vector<std::string> changed_keys;
        // 監視を始めてから変わったパスの鍵（重ねない）。まだ引いていないモデルの変更も覚えて、
        // 初めて引いたときに、描画のモデルの表の古い中身を使わないようにする。
        std::vector<std::string> stale_keys;
    };
}
