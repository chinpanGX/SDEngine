#pragma once

#include <cstdint>
#include <list>
#include <filesystem>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

#include "Asset/AssetGuid.h"
#include "Asset/AssetRegistry.h"
#include "Core/Math.h"
#include "Core/Reflection/ValueTypes.h"
#include "Core/Result.h"
#include "RenderPipeline/MaterialCache.h"
#include "RenderPipeline/ModelUploadJob.h"
#include "Runtime/ModelLibrary.h"
#include "Runtime/PhysicsMeshLibrary.h"
#include "Runtime/VolumeInputBuilder.h"
#include "Scene/SceneAssetPreloader.h"

namespace SDEngine::RenderPipeline
{
    class ParticleMaterialCache;
}

namespace SDEngine
{
    class UiContentLibrary;
    class VolumeProfileFiles;

    // 裏で読むシーンが使うモデル、材質、画像、Volume Profile を、エンティティを作る前に読む。
    // Mesh Collider の形も、ワーカースレッドで作っておく。
    // ファイルの読み込みと復号はワーカースレッド、GPU への転送は Update（メインスレッド）が、1
    // フレームの上限までずつ行う。 読んだ物と送った物は、Commit まで自分で持つ。今のシーンが引く表には、Commit で渡す。
    // 読めなかったことも Commit で渡し、警告は受け取った表が出す（メインスレッドで読み直さず、警告を 2
    // 回出さないため）。 コンストラクタと Set... の引数は、このオブジェクトより長く残す。メインスレッドだけで使う。
    class SceneAssetLoader final : public Scene::ISceneAssetPreloader
    {
      public:
        SceneAssetLoader(const Asset::AssetRegistry& registry, std::filesystem::path project_root, ModelLibrary& models,
                         RenderPipeline::TextureUploader& textures, RenderPipeline::ModelUploader& uploader);
        // Cancel と同じ。
        ~SceneAssetLoader() override;
        SceneAssetLoader(const SceneAssetLoader&) = delete;
        SceneAssetLoader& operator=(const SceneAssetLoader&) = delete;

        // 材質の表。呼ぶまでは、材質も画像も「どれも表に無い」とみなして読み、GetProgress は 1 にならない。
        void SetMaterials(RenderPipeline::MaterialCache* materials,
                          RenderPipeline::ParticleMaterialCache* particle_materials) noexcept;
        // null なら、画像の大きさを渡さない。
        void SetUiContent(UiContentLibrary* ui_content) noexcept;
        // files が null なら、Profile の中の画像だけを渡す。find_sent は、エディタから届いた Profile を引く。空でよい。
        void SetVolumeProfiles(VolumeProfileFiles* files, VolumeProfileResolver find_sent);

        // null なら、Mesh Collider の形を先に作らない。
        void SetPhysicsMeshes(PhysicsMeshLibrary* physics_meshes) noexcept;

        void Begin(std::span<const AssetRef> references, std::span<const Scene::MeshShapeRequest> shapes = {}) override;
        [[nodiscard]] float GetProgress() const override;
        void Commit() override;
        void Cancel() override;

        // Begin から、Commit か Cancel まで真。読む物が無ければ偽。
        [[nodiscard]] bool IsActive() const noexcept;
        // FrameResources::BeginFrame と EndFrame のあいだに、毎フレーム 1 回呼ぶ。このフレームに送った量と数を返す。
        RenderPipeline::UploadBudget Update(uint64_t limit_bytes = RenderPipeline::SCENE_UPLOAD_BYTES_PER_FRAME);

      private:
        struct Worker;
        struct TextureRequest;
        struct ReadModel;
        struct ReadTexture;
        struct ReadDocument;
        struct ReadProfile;
        struct ShapeWork;
        struct SentModel;
        struct SentTexture;

        void AddProfileTextures(const RenderPipeline::VolumeProfile& profile, std::vector<TextureRequest>& requests);
        // まだ表にも手元にも無い画像なら、requests に足して真。
        bool RequestTexture(TextureRequest request, std::vector<TextureRequest>& requests);
        // shapes のうち、まだ無い形を next に足す。next のモデルの並びを決めたあとに呼ぶ。
        void RequestShapes(std::span<const Scene::MeshShapeRequest> requests, Worker& next);
        void SendShapes();
        void StartWorker(std::shared_ptr<Worker> next);
        void ReceiveFromWorker();
        void UploadModels(RenderPipeline::UploadBudget& budget);
        void UploadTextures(RenderPipeline::UploadBudget& budget);
        // 保存していない編集が指す画像で、まだ無い物。
        [[nodiscard]] std::vector<TextureRequest> ListMissingEditTextures();
        // sprite_references の画像の大きさを、材質の表から引いて UI に渡す。ファイルは読まない。
        void SendImageSizes();
        void DropAll();

        const Asset::AssetRegistry& registry;
        std::filesystem::path project_root;
        ModelLibrary& models;
        RenderPipeline::TextureUploader& textures;
        RenderPipeline::ModelUploader& uploader;
        RenderPipeline::MaterialCache* materials = nullptr;
        RenderPipeline::ParticleMaterialCache* particle_materials = nullptr;
        UiContentLibrary* ui_content = nullptr;
        VolumeProfileFiles* profile_files = nullptr;
        VolumeProfileResolver find_sent;
        PhysicsMeshLibrary* physics_meshes = nullptr;

        std::shared_ptr<Worker> worker;
        // ワーカーから受け取り、まだ送っていない物。先頭から送る。
        std::list<ReadModel> waiting_models;
        std::list<ReadTexture> waiting_textures;
        // 先頭のモデルの、途中の転送。waiting_models の先頭の中身を指すので、先頭より先に壊す。
        std::unique_ptr<RenderPipeline::ModelUploadJob> job;
        // 送り終えた物と、読めなかった物。Commit で渡す。
        // list にするのは、並びを伸ばすときに中身を動かさないため（モデルは写せない物を持つ）。
        std::list<SentModel> sent_models;
        std::vector<SentTexture> sent_textures;
        std::vector<ReadDocument> documents;
        std::vector<ReadProfile> profiles;
        // 作った形と、もう表にある形。表にある形も持つのは、Commit までに捨てられないようにするため。
        std::vector<PhysicsMeshLibrary::PreparedShape> shapes;
        // 参照にある .mat の GUID の全部。編集が指す画像を調べるのに使う。
        std::vector<Asset::AssetGuid> material_guids;
        // シーンが画像として直接指す参照（UI の Image）。裏で読むかどうかと別に控え、Commit で大きさを渡す。
        std::vector<AssetRef> sprite_references;
        // 読むと決めた画像の鍵。読めなかった画像も入る（同じ画像を読み続けないため）。
        std::set<std::string> held_textures;
        // 読む物の数（ワーカーが見つけた分は Worker が数える）と、済んだ数。
        uint32_t found_count = 0;
        uint32_t decoded_count = 0;
        uint32_t uploaded_count = 0;
        float best_progress = 0.0f;
        bool is_active = false;
        bool is_complete = false;
    };
}
